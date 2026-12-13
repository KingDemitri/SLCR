// Offline renderer: slices the test loops and plays sequences/keys/effects through the engine.
#include "../engine/Engine.h"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>

using namespace ss;

static std::shared_ptr<Sample> loadWav (const std::string& path, double bpm) {
    std::ifstream f (path, std::ios::binary);
    std::vector<char> d ((std::istreambuf_iterator<char> (f)), {});
    auto s = std::make_shared<Sample>();
    s->name = path; s->bpm = bpm;
    size_t p = 12; int ch = 2, bits = 16, fmt = 1; uint32_t sr = 44100;
    while (p + 8 <= d.size()) {
        uint32_t len; std::memcpy (&len, &d[p + 4], 4);
        if (! std::memcmp (&d[p], "fmt ", 4)) {
            uint16_t v; std::memcpy (&v, &d[p + 8], 2); fmt = v;
            std::memcpy (&v, &d[p + 10], 2); ch = v;
            std::memcpy (&sr, &d[p + 12], 4);
            std::memcpy (&v, &d[p + 22], 2); bits = v;
        } else if (! std::memcmp (&d[p], "data", 4)) {
            const int bpsm = bits / 8, frames = (int) (len / (uint32_t) (bpsm * ch));
            for (int i = 0; i < frames; ++i) {
                float v[2];
                for (int c = 0; c < std::min (ch, 2); ++c) {
                    const char* q = &d[p + 8 + (size_t) ((i * ch + c) * bpsm)];
                    if (fmt == 3) std::memcpy (&v[c], q, 4);
                    else if (bits == 16) { int16_t x; std::memcpy (&x, q, 2); v[c] = x / 32768.0f; }
                    else { int32_t x = (uint8_t) q[0] | ((uint8_t) q[1] << 8) | ((int8_t) q[2] << 16); v[c] = x / 8388608.0f; }
                }
                if (ch == 1) v[1] = v[0];
                s->L.push_back (v[0]); s->R.push_back (v[1]);
            }
        }
        p += 8 + len + (len & 1);
    }
    s->sampleRate = sr;
    return s;
}

static void writeWav (const std::string& path, const std::vector<float>& L, const std::vector<float>& R, int sr) {
    std::ofstream f (path, std::ios::binary);
    const uint32_t n = (uint32_t) L.size(), data = n * 2 * 3;
    auto u32 = [&] (uint32_t v) { f.write ((const char*) &v, 4); };
    auto u16 = [&] (uint16_t v) { f.write ((const char*) &v, 2); };
    f.write ("RIFF", 4); u32 (36 + data); f.write ("WAVEfmt ", 8); u32 (16); u16 (1); u16 (2); u32 ((uint32_t) sr); u32 ((uint32_t) sr * 6); u16 (6); u16 (24);
    f.write ("data", 4); u32 (data);
    for (uint32_t i = 0; i < n; ++i)
        for (float v : { L[i], R[i] }) {
            const int32_t x = (int32_t) std::lround (std::clamp (v, -1.0f, 1.0f) * 8388607.0f);
            f.put ((char) (x & 255)); f.put ((char) ((x >> 8) & 255)); f.put ((char) ((x >> 16) & 255));
        }
}

struct Job {
    std::string name;
    std::vector<std::shared_ptr<Sample>> samples;
    SeqState seq;
    GlobalParams gp;
    double bpm = 150; double bars = 4;
    std::vector<MidiNote> notes; // offsets in frames from start of render
};

static void run (const Job& j, const std::string& dir) {
    const int sr = 44100, block = 512;
    Engine e; e.prepare (sr, block);
    auto c = std::make_shared<Content>();
    c->samples = j.samples; c->rebuild();
    e.setContent (c); e.setLiveFrom (*c); e.setSeq (j.seq); e.params = j.gp;
    const long long total = (long long) (j.bars * 4 * 60.0 / j.bpm * sr) + (long long) (1.0 * sr);
    const long long playFrames = (long long) (j.bars * 4 * 60.0 / j.bpm * sr);
    std::vector<float> L ((size_t) total), R ((size_t) total);
    double peak = 0; int nonFinite = 0;
    for (long long pos = 0; pos < total; pos += block) {
        const int n = (int) std::min<long long> (block, total - pos);
        Transport t; t.bpm = j.bpm; t.playing = pos < playFrames; t.ppq = pos * j.bpm / 60.0 / sr;
        std::vector<MidiNote> m;
        for (auto x : j.notes) if (x.offset >= pos && x.offset < pos + n) { x.offset -= (int) pos; m.push_back (x); }
        e.process (&L[(size_t) pos], &R[(size_t) pos], n, t, m.data(), (int) m.size());
    }
    for (size_t i = 0; i < L.size(); ++i) { if (! std::isfinite (L[i]) || ! std::isfinite (R[i])) ++nonFinite; peak = std::max (peak, (double) std::max (std::abs (L[i]), std::abs (R[i]))); }
    // normalise previews to -2 dBFS peak so they compare fairly
    const float g = peak > 1e-6 ? (float) (0.794 / peak) : 1.0f;
    for (size_t i = 0; i < L.size(); ++i) { L[i] *= g; R[i] *= g; }
    writeWav (dir + "/" + j.name + ".wav", L, R, sr);
    std::printf ("%-34s slices=%3zu events=%3zu peak=%.2f nonfinite=%d\n", j.name.c_str(), c->slices.size(), j.seq.pattern.events.size(), peak, nonFinite);
}

int main (int argc, char** argv) {
    const std::string in = argc > 1 ? argv[1] : "testaudio", out = argc > 2 ? argv[2] : "renders";
    auto bass = loadWav (in + "/test_bass_150.wav", 150);
    auto brk = loadWav (in + "/test_break_150.wav", 150);
    bass->name = "Test Bass"; brk->name = "Test Break";

    auto sliced = [] (std::shared_ptr<Sample> s, SliceMode m, float sens, int idx) {
        auto c = std::make_shared<Sample> (*s);
        c->sliceSettings.mode = m; c->sliceSettings.sensitivity = sens;
        computeSlices (*c, idx);
        return c;
    };
    auto ctxOf = [] (const std::vector<std::shared_ptr<Sample>>& v) { Content c; c.samples = v; c.rebuild(); return c.genContext(); };

    std::vector<Job> jobs;
    { // 0: reference: the loops played straight (one slice, whole loop, every 2 bars)
        Job j; j.name = "00_reference_bass_then_break";
        auto b = sliced (bass, SliceMode::OneShot, 0.5f, 0), d = sliced (brk, SliceMode::OneShot, 0.5f, 1);
        j.samples = { b, d };
        Event e0; e0.startTick = 0; e0.slice = 0; e0.lengthTicks = 8 * kTicksPerBeat;
        Event e1 = e0; e1.startTick = 8 * kTicksPerBeat; e1.slice = 1;
        j.seq.pattern.bars = 4; j.seq.pattern.events = { e0, e1 };
        jobs.push_back (j);
    }
    { // 1: bass, transient slices, Boom Bap rhythm, Groovy slices
        Job j; j.name = "01_bass_boombap_groovy";
        j.samples = { sliced (bass, SliceMode::Transient, 0.75f, 0) };
        j.seq.pattern = makeRhythm (3, 0.5f, 2, 11);
        applySliceStyle (j.seq.pattern, SliceStyle::Groovy, 1, ctxOf (j.samples), 11);
        jobs.push_back (j);
    }
    { // 2: bass, Sixteenth Drive, Broken slices, randomized tweaks (ratchets, reverse, pitch)
        Job j; j.name = "02_bass_randomized_broken";
        j.samples = { sliced (bass, SliceMode::Transient, 0.8f, 0) };
        j.seq.pattern = randomizePattern ({}, ctxOf (j.samples), 2024, 0.6f, 2);
        jobs.push_back (j);
    }
    { // 3: break, drum mode, Amen Roll, drum-aware Groovy, a little swing
        Job j; j.name = "03_break_drummode_amen_swing";
        j.samples = { sliced (brk, SliceMode::Drum, 0.7f, 0) };
        j.seq.pattern = makeRhythm (5, 0.6f, 2, 5);
        applySliceStyle (j.seq.pattern, SliceStyle::Groovy, 2, ctxOf (j.samples), 5);
        j.gp.swing = 0.45f;
        jobs.push_back (j);
    }
    { // 4: both loops, triplet shuffle + tresillo slices, Bus 1 glitch+filter, master OTT
        Job j; j.name = "04_both_triplet_glitchbus_ott";
        j.samples = { sliced (bass, SliceMode::Transient, 0.75f, 0), sliced (brk, SliceMode::Drum, 0.7f, 1) };
        j.seq.pattern = makeRhythm (17, 0.6f, 2, 9);
        applySliceStyle (j.seq.pattern, SliceStyle::Tresillo, 3, ctxOf (j.samples), 9);
        shuffleSamples (j.seq.pattern, ctxOf (j.samples), 3); // half to the other loop
        for (size_t i = 0; i < j.seq.pattern.events.size(); i += 2) j.seq.pattern.events[i].bus = 1;
        j.gp.bus[1].on[(size_t) FxType::Glitch] = true; j.gp.bus[1].glitch.chance = 0.5f;
        j.gp.bus[1].on[(size_t) FxType::Filter] = true; j.gp.bus[1].filt.cutoff = 0.6f; j.gp.bus[1].filt.lfoDepth = 0.4f; j.gp.bus[1].filt.reso = 0.5f;
        j.gp.bus[0].on[(size_t) FxType::Dynamics] = true; j.gp.bus[0].dyn.amount = 0.6f;
        jobs.push_back (j);
    }
    { // 5: timestretch: the 150 BPM loops in a 174 BPM project, same pattern as 01
        Job j = jobs[1]; j.name = "05_bass_boombap_at_174bpm_stretched"; j.bpm = 174;
        jobs.push_back (j);
    }
    { // 6: same at 174 with timestretch off (classic resample: faster and higher)
        Job j = jobs[1]; j.name = "06_bass_boombap_at_174bpm_resampled"; j.bpm = 174;
        auto s = std::make_shared<Sample> (*j.samples[0]); s->timestretch = false; j.samples = { s };
        jobs.push_back (j);
    }
    { // 7: keyboard mode: play slices from MIDI, no sequence
        Job j; j.name = "07_keyboard_mode"; j.gp.seqOn = false; j.bars = 2;
        j.samples = { sliced (bass, SliceMode::Transient, 0.75f, 0) };
        const int keys[] = { 36, 38, 36, 41, 43, 36, 44, 48 };
        const double s16 = 60.0 / 150 / 4 * 44100;
        for (int i = 0; i < 8; ++i) {
            j.notes.push_back ({ (int) (i * 3 * s16), keys[i], 0.9f, true });
            j.notes.push_back ({ (int) ((i * 3 + 2) * s16), keys[i], 0.0f, false });
        }
        jobs.push_back (j);
    }
    // 8..15: one effect each on the master, over pattern 01
    const char* fxn[] = { "delay", "reverb", "dynamics_ott", "distortion", "filter_lfo", "glitch", "grains", "shaper_gate" };
    for (int f = 0; f < kNumFx; ++f) {
        Job j = jobs[3]; j.name = "fx" + std::to_string (f + 1) + "_" + fxn[f] + "_on_break";
        j.gp.bus[0].on[(size_t) f] = true;
        if (f == 4) { j.gp.bus[0].filt.lfoDepth = 0.5f; j.gp.bus[0].filt.reso = 0.6f; j.gp.bus[0].filt.lfoDiv = 12; }
        if (f == 5) j.gp.bus[0].glitch.chance = 0.6f;
        if (f == 6) { j.gp.bus[0].grains.mix = 0.6f; j.gp.bus[0].grains.pitchRand = 0.3f; }
        jobs.push_back (j);
    }
    for (auto& j : jobs) run (j, out);
}
