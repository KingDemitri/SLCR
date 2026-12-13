#pragma once
// The whole instrument without JUCE: samples + slices, sequencer, keyboard slices, three FX buses.
#include "Slicer.h"
#include "Pattern.h"
#include "Voice.h"
#include "Effects.h"
#include <mutex>
#include <atomic>

namespace ss {

constexpr int kMaxSamples = 8;
constexpr int kNumKeys = 48;        // MIDI 36..83 (FL Studio names these C3..B6)
constexpr int kFirstKey = 36;
constexpr int kKeyVoices = 16;

// Loaded audio + flattened slice list. Replaced as a whole when samples or slicing change.
struct Content {
    std::vector<std::shared_ptr<Sample>> samples;
    struct FlatSlice { const Sample* sample; Slice slice; };
    std::vector<FlatSlice> slices;
    void rebuild() {
        slices.clear();
        for (auto& s : samples) for (auto& sl : s->slices) slices.push_back ({ s.get(), sl });
    }
    GenContext genContext() const {
        GenContext g; g.numSlices = (int) slices.size(); g.numSamples = (int) samples.size();
        for (auto& f : slices) { g.drumClass.push_back (f.slice.drumClass); g.sampleOfSlice.push_back (f.slice.sampleIndex); }
        return g;
    }
};

// Sequence state the audio thread copies in (pattern + key map). Fixed capacity, no allocation.
struct SeqState {
    Pattern pattern;
    std::array<int, kNumKeys> keyMap {};
    SeqState() { for (int i = 0; i < kNumKeys; ++i) keyMap[(size_t) i] = i; pattern.events.reserve (kMaxEvents); }
};

struct GlobalParams {
    float pitch = 0.0f;       // semitones, all slices
    float outDb = 0.0f;
    float presetDb = 0.0f;    // per-preset level trim
    float swing = 0.0f;       // 0..1
    int swingGrid = 4;        // index into syncDivisions(): 1/16 default
    float declickMs = 3.0f;
    bool seqOn = true;        // sequencer plays with the transport
    std::array<BusParams, 3> bus; // 0 master, 1 Bus 1, 2 Bus 2
};

struct Transport { bool playing = false; double ppq = 0.0; double bpm = 120.0; };

// Per-loop settings that change while playing (knob drags) without rebuilding Content.
struct SampleLive {
    std::atomic<float> pitch { 0.0f }, gainDb { 0.0f }, bpm { 120.0f };
    std::atomic<bool> stretch { true }, mute { false }, solo { false };
    void setFrom (const Sample& s) {
        pitch = s.pitchSemis; gainDb = s.gainDb; bpm = (float) s.bpm;
        stretch = s.timestretch; mute = s.muted; solo = s.solo;
    }
};
struct MidiNote { int offset; int note; float velocity; bool on; };

class Engine {
public:
    Engine() { seqA.pattern.events.reserve (kMaxEvents); pending.pattern.events.reserve (kMaxEvents); }

    void prepare (double sr_, int maxBlock_) {
        sr = sr_; maxBlock = std::max (1, maxBlock_);
        for (auto& b : busBuf) { b[0].assign ((size_t) maxBlock, 0.0f); b[1].assign ((size_t) maxBlock, 0.0f); }
        for (auto& c : chains) c.prepare (sr);
        for (auto& v : seqVoices) v = Voice();
        for (auto& v : keyVoices) v = Voice();
        wasPlaying = false;
    }

    // ---------------- message thread
    void setContent (std::shared_ptr<const Content> c) {
        std::lock_guard<std::mutex> g (contentLock);
        pendingContent = std::move (c);
        hasPendingContent = true;
    }
    void setSeq (const SeqState& s) {
        std::lock_guard<std::mutex> g (seqLock);
        pending.pattern.bars = s.pattern.bars;
        pending.pattern.events.clear();
        for (size_t i = 0; i < s.pattern.events.size() && i < (size_t) kMaxEvents; ++i) pending.pattern.events.push_back (s.pattern.events[i]);
        pending.keyMap = s.keyMap;
        seqDirty = true;
    }
    // free content the audio thread has finished with
    void collectGarbage() {
        std::lock_guard<std::mutex> g (contentLock);
        if (retired && blocksDone.load() > retiredAt + 4) retired.reset();
    }
    GlobalParams params; // plugin writes these between blocks (plain values, copied per block)
    std::array<SampleLive, kMaxSamples> live; // per-loop pitch/gain/tempo/stretch/mute/solo
    void setLiveFrom (const Content& c) { for (size_t i = 0; i < c.samples.size() && i < (size_t) kMaxSamples; ++i) live[i].setFrom (*c.samples[i]); }

    // ---------------- audio thread
    void process (float* outL, float* outR, int n, const Transport& t, const MidiNote* midi, int numMidi) {
        if (n > maxBlock) { // split oversized blocks
            int done = 0;
            while (done < n) {
                const int m = std::min (maxBlock, n - done);
                Transport tt = t; tt.ppq = t.ppq + done * t.bpm / 60.0 / sr;
                // pass only MIDI that falls in this piece
                processBlock (outL + done, outR + done, m, tt, midi, numMidi, done);
                done += m;
            }
            return;
        }
        processBlock (outL, outR, n, t, midi, numMidi, 0);
    }

    double tailSeconds (double bpm) const {
        // longest slice ring-out + the longer bus tail feeding the master chain's tail
        const double busTail = std::max (chains[1].tailSec (params.bus[1], bpm), chains[2].tailSec (params.bus[2], bpm));
        return 0.5 + busTail + chains[0].tailSec (params.bus[0], bpm);
    }
    const Content* content() const { return cur.get(); }
    // play a whole loop once (>= 0: sample index), or stop that preview (-2)
    void requestAudition (int sampleIndex) { auditionReq.store (sampleIndex); }
    int playingEvent() const { return lastEvent.load(); }

private:
    void swapIn() {
        if (contentLock.try_lock()) {
            if (hasPendingContent) {
                for (auto& v : seqVoices) v.release (32);
                for (auto& v : keyVoices) v.release (32);
                // voices still reference the old samples for a few ms: keep it alive
                for (int i = 0; i < 64; ++i) renderVoicesSilently();
                retired = std::move (cur); retiredAt = blocksDone.load();
                cur = std::move (pendingContent); hasPendingContent = false;
            }
            contentLock.unlock();
        }
        if (seqLock.try_lock()) {
            if (seqDirty) {
                seqA.pattern.bars = pending.pattern.bars;
                seqA.pattern.events.clear();
                for (auto& e : pending.pattern.events) seqA.pattern.events.push_back (e); // capacity reserved
                seqA.keyMap = pending.keyMap;
                seqDirty = false;
            }
            seqLock.unlock();
        }
    }
    void renderVoicesSilently() {
        // finish fades of voices that point at content about to be retired (into a scratch buffer)
        float tmpL[32], tmpR[32];
        for (auto& v : seqVoices) if (v.active()) v.render (tmpL, tmpR, 32);
        for (auto& v : keyVoices) if (v.active()) v.render (tmpL, tmpR, 32);
    }

    const SampleLive& liveOf (const Content::FlatSlice& fs) const { return live[(size_t) std::clamp (fs.slice.sampleIndex, 0, kMaxSamples - 1)]; }

    TriggerInfo makeTrigger (const Content::FlatSlice& fs, float pitch, bool reverse, double bpm, long long dur, float gain, int bus, int delay, int key) const {
        TriggerInfo t;
        const Sample& s = *fs.sample;
        const SampleLive& lv = liveOf (fs);
        t.sample = &s; t.sliceStart = fs.slice.start; t.sliceEnd = fs.slice.end; t.reverse = reverse;
        const double srRatio = s.sampleRate / sr;
        const double pr = std::pow (2.0, (pitch + lv.pitch.load() + params.pitch) / 12.0);
        const double tr = bpm / std::max (20.0, (double) lv.bpm.load());
        if (lv.stretch.load()) { t.posSpeed = srRatio * tr; t.readSpeed = srRatio * pr; }
        else { t.posSpeed = srRatio * tr * pr; t.readSpeed = t.posSpeed; }
        t.durFrames = dur; t.gain = gain * dbToGain (lv.gainDb.load()); t.bus = bus; t.delay = delay; t.key = key;
        t.declick = std::max (1, (int) (params.declickMs * 0.001 * sr)); t.hostSr = sr;
        return t;
    }

    bool audible (const Content::FlatSlice& fs) const {
        bool anySolo = false;
        if (cur) for (size_t i = 0; i < cur->samples.size() && i < (size_t) kMaxSamples; ++i) anySolo |= live[i].solo.load();
        const auto& lv = liveOf (fs);
        return ! lv.mute.load() && (! anySolo || lv.solo.load());
    }

    void processBlock (float* outL, float* outR, int n, const Transport& t, const MidiNote* midi, int numMidi, int midiOffset) {
        swapIn();
        for (auto& b : busBuf) { std::fill_n (b[0].data(), n, 0.0f); std::fill_n (b[1].data(), n, 0.0f); }
        const double bpm = std::clamp (t.bpm, 20.0, 999.0);
        const double ticksPerFrame = bpm / 60.0 / sr * kTicksPerBeat;

        // ---- whole-loop audition
        if (const int a = auditionReq.exchange (-1); a != -1) {
            for (auto& v : keyVoices) if (v.active() && v.key() == -2) v.release (std::max (8, (int) (0.004 * sr)));
            if (a >= 0 && cur && a < (int) cur->samples.size()) {
                Content::FlatSlice fs { cur->samples[(size_t) a].get(), {} };
                fs.slice.start = 0; fs.slice.end = fs.sample->numFrames(); fs.slice.sampleIndex = a;
                Voice* v = freeVoice (keyVoices.data(), kKeyVoices);
                v->start (makeTrigger (fs, 0.0f, false, bpm, (long long) 1e12, 0.9f, 0, 0, -2));
            }
        }

        // ---- keyboard
        for (int i = 0; i < numMidi; ++i) {
            const auto& m = midi[i];
            if (m.offset < midiOffset || m.offset >= midiOffset + n) continue;
            const int k = m.note - kFirstKey;
            if (k < 0 || k >= kNumKeys) continue;
            for (auto& v : keyVoices) if (v.active() && v.key() == m.note) v.release (std::max (8, (int) (0.004 * sr)));
            if (! m.on || ! cur || cur->slices.empty()) continue;
            const auto& fs = cur->slices[(size_t) (seqA.keyMap[(size_t) k] % (int) cur->slices.size())];
            if (! audible (fs)) continue;
            Voice* v = freeVoice (keyVoices.data(), kKeyVoices);
            v->start (makeTrigger (fs, 0.0f, false, bpm, (long long) 1e12, m.velocity, 0, m.offset - midiOffset, m.note));
        }

        // ---- sequencer
        const bool run = t.playing && params.seqOn && cur && ! cur->slices.empty() && ! seqA.pattern.events.empty();
        if (! run && wasPlaying) for (auto& v : seqVoices) v.release ((int) (0.005 * sr));
        if (run) {
            const double L = seqA.pattern.lengthTicks();
            const double t0 = t.ppq * kTicksPerBeat;
            const double t1 = t0 + n * ticksPerFrame;
            const double swingTicks = divBeats (params.swingGrid) * kTicksPerBeat;
            for (size_t ei = 0; ei < seqA.pattern.events.size(); ++ei) {
                const auto& e = seqA.pattern.events[ei];
                const int reps = std::max (1, e.repeat);
                const double part = (double) e.lengthTicks / reps;
                for (int r = 0; r < reps; ++r) {
                    double st = e.startTick + r * part;
                    // swing: delay hits that sit on the off-step of the swing grid
                    const double gp = std::fmod (st, 2.0 * swingTicks);
                    if (std::abs (gp - swingTicks) < 0.5) st += params.swing * 0.5 * swingTicks;
                    // first loop repeat at or after t0
                    double k = std::ceil ((t0 - st) / L);
                    double at = st + k * L;
                    if (at < t0) at += L;
                    if (at >= t1) continue;
                    const int off = std::clamp ((int) ((at - t0) / ticksPerFrame), 0, n - 1);
                    if (e.slice < 0 || e.slice >= (int) cur->slices.size()) continue;
                    const auto& fs = cur->slices[(size_t) e.slice];
                    for (auto& v : seqVoices) v.release (std::max (8, (int) (0.003 * sr))); // choke
                    lastEvent.store ((int) ei);
                    if (! audible (fs)) continue;
                    const long long dur = (long long) (part * std::clamp (e.gate, 0.02f, 1.0f) / ticksPerFrame);
                    Voice* v = freeVoice (seqVoices.data(), (int) seqVoices.size());
                    v->start (makeTrigger (fs, e.pitch, e.reverse, bpm, dur, dbToGain (e.gainDb), std::clamp (e.bus, 0, 2), off, -1));
                }
            }
        }
        wasPlaying = run;

        for (auto& v : seqVoices) if (v.active()) { auto& b = busBuf[(size_t) v.bus()]; v.render (b[0].data(), b[1].data(), n); }
        for (auto& v : keyVoices) if (v.active()) { auto& b = busBuf[(size_t) v.bus()]; v.render (b[0].data(), b[1].data(), n); }

        // ---- buses → master
        FxContext c; c.sr = sr; c.bpm = bpm; c.playing = t.playing; c.ppq = t.ppq;
        for (int b = 1; b < 3; ++b) {
            chains[(size_t) b].process (busBuf[(size_t) b][0].data(), busBuf[(size_t) b][1].data(), n, params.bus[(size_t) b], c);
            for (int i = 0; i < n; ++i) { busBuf[0][0][(size_t) i] += busBuf[(size_t) b][0][(size_t) i]; busBuf[0][1][(size_t) i] += busBuf[(size_t) b][1][(size_t) i]; }
        }
        chains[0].process (busBuf[0][0].data(), busBuf[0][1].data(), n, params.bus[0], c);
        const float g = dbToGain (params.outDb + params.presetDb);
        bool bad = false;
        for (int i = 0; i < n; ++i) {
            outL[i] = busBuf[0][0][(size_t) i] * g; outR[i] = busBuf[0][1][(size_t) i] * g;
            bad |= ! finite (outL[i]) || ! finite (outR[i]);
        }
        if (bad) { std::fill_n (outL, n, 0.0f); std::fill_n (outR, n, 0.0f); for (auto& ch : chains) ch.reset(); }
        blocksDone.fetch_add (1);
    }

    Voice* freeVoice (Voice* v, int count) {
        Voice* oldest = v;
        for (int i = 0; i < count; ++i) {
            if (! v[i].active()) return &v[i];
            if (v[i].age() > oldest->age()) oldest = &v[i];
        }
        return oldest;
    }

    double sr = 44100.0; int maxBlock = 512;
    std::shared_ptr<const Content> cur, pendingContent, retired;
    long long retiredAt = 0; std::atomic<long long> blocksDone { 0 };
    bool hasPendingContent = false;
    std::mutex contentLock, seqLock;
    SeqState seqA, pending; bool seqDirty = false;
    std::array<Voice, 4> seqVoices;   // choked: a new hit fades the last one out
    std::array<Voice, kKeyVoices> keyVoices;
    std::array<std::array<std::vector<float>, 2>, 3> busBuf;
    std::array<FxChain, 3> chains;
    bool wasPlaying = false;
    std::atomic<int> lastEvent { -1 };
    std::atomic<int> auditionReq { -1 };
};

} // namespace ss
