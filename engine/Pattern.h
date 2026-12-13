#pragma once
// Sequence data and the pattern generators (rhythms + slice patterns + randomize).
// Generators run on the message thread; the audio thread only reads a finished Pattern.
#include "Sample.h"
#include <random>
#include <array>

namespace ss {

constexpr int kTicksPerBeat = 96;     // 1/16 = 24 ticks, 1/16T = 16, dotted 1/8 = 72
constexpr int kMaxEvents = 256;

struct Event {
    int startTick = 0;
    int lengthTicks = 24;
    int slice = 0;          // index into the global slice list (all samples)
    int bus = 0;            // 0 = straight to master, 1 = Bus 1, 2 = Bus 2
    float pitch = 0.0f;     // semitones
    int repeat = 1;         // ratchets inside the event: 1,2,3,4,6,8
    float gate = 1.0f;      // 0.05..1 of the (part) length
    float gainDb = 0.0f;
    bool reverse = false;
    bool locked = false;    // locked events survive randomize
};

struct Pattern {
    int bars = 1;                       // 1, 2 or 4 bars of 4/4
    std::vector<Event> events;          // sorted by startTick
    int lengthTicks() const { return bars * 4 * kTicksPerBeat; }
    void sort() { std::sort (events.begin(), events.end(), [] (const Event& a, const Event& b) { return a.startTick < b.startTick; }); }
    // each event lasts until the next one starts (the way a slicer sequence reads)
    void fillLengths() {
        sort();
        const int L = lengthTicks();
        for (size_t i = 0; i < events.size(); ++i) {
            const int next = (i + 1 < events.size()) ? events[i + 1].startTick : L + (events.empty() ? 0 : events[0].startTick);
            events[i].lengthTicks = std::max (4, next - events[i].startTick);
        }
    }
};

// ---------------------------------------------------------------- rhythms
enum class Feel { Straight = 0, Dotted, Triplet };

struct RhythmDef { const char* name; Feel feel; const char* grid; };
// Straight / dotted grids are 16 sixteenths; triplet grids are 12 eighth-triplets (one bar).
inline const std::vector<RhythmDef>& rhythmLibrary() {
    static const std::vector<RhythmDef> lib = {
        { "Four on the Floor", Feel::Straight, "x...x...x...x..." },
        { "Straight Eighths",  Feel::Straight, "x.x.x.x.x.x.x.x." },
        { "Sixteenths",        Feel::Straight, "xxxxxxxxxxxxxxxx" },
        { "Boom Bap",          Feel::Straight, "x..x..x.x.x..x.." },
        { "Backbeat",          Feel::Straight, "x...x.x.x...x.x." },
        { "Amen Roll",         Feel::Straight, "x.x...x..xx...x." },
        { "Sixteenth Drive",   Feel::Straight, "x.xxx.xxx.xxx.xx" },
        { "Half Time",         Feel::Straight, "x.......x...x..." },
        { "Offbeat Push",      Feel::Straight, "..x...x...x...xx" },
        { "Breakbeat",         Feel::Straight, "x.x..x..x.xx..x." },
        { "Riddim Hold",       Feel::Straight, "x.....x.....x..." },
        { "Stutter Fill",      Feel::Straight, "x...x...x.x.xxxx" },
        { "Dotted Eighths",    Feel::Dotted,   "x..x..x..x..x..x" },
        { "Dotted Quarters",   Feel::Dotted,   "x.....x.....x..." },
        { "Dotted Bounce",     Feel::Dotted,   "x..x..x.x..x..x." },
        { "Dotted Rush",       Feel::Dotted,   "x..x..x..x..xxxx" },
        { "Triplet Eighths",   Feel::Triplet,  "xxxxxxxxxxxx" },
        { "Shuffle",           Feel::Triplet,  "x.xx.xx.xx.x" },
        { "Triplet Gallop",    Feel::Triplet,  "xx.xx.xx.xx." },
        { "Triplet Halves",    Feel::Triplet,  "x..x..x..x.." },
        { "Triplet Roll",      Feel::Triplet,  "x..x..x.xxxx" },
    };
    return lib;
}

// ---------------------------------------------------------------- slice patterns
enum class SliceStyle { Free = 0, Spacious, Dotted, Quarters, Eighths, Groovy, Syncopated, Tresillo, Broken, NumStyles };

inline const char* sliceStyleName (SliceStyle s) {
    static const char* n[] = { "Free", "Spacious", "Dotted", "Quarters", "Eighths", "Groovy", "Syncopated", "Tresillo", "Broken" };
    return n[(int) s];
}
constexpr int kSliceStyleVariants = 6;

struct GenContext {
    int numSlices = 0;
    std::vector<int> drumClass;        // per slice, -1 when unknown
    std::vector<int> sampleOfSlice;    // per slice
    int numSamples = 1;
};

// density 0..1 thins (towards ~1/3 of the hits) or thickens (towards all grid points) a rhythm
inline std::vector<int> rhythmTicks (const RhythmDef& r, float density, int bars, std::mt19937& rng) {
    const int n = (int) std::string (r.grid).size();
    const int step = r.feel == Feel::Triplet ? kTicksPerBeat / 3 : kTicksPerBeat / 4;
    std::vector<int> hits, free;
    for (int i = 0; i < n; ++i) (r.grid[i] == 'x' ? hits : free).push_back (i);
    const int base = (int) hits.size();
    int target = base;
    if (density < 0.5f) target = std::max (1, (int) std::lround (base * (0.34f + 1.32f * density)));
    else target = base + (int) std::lround ((density - 0.5f) * 2.0f * (float) free.size());
    std::vector<int> out;
    for (int b = 0; b < bars; ++b) {
        auto h = hits; auto f = free;
        std::shuffle (f.begin(), f.end(), rng);
        while ((int) h.size() < target && ! f.empty()) { h.push_back (f.back()); f.pop_back(); }
        if ((int) h.size() > target) {
            // keep the first hit; drop off-beat hits first
            std::stable_sort (h.begin() + 1, h.end(), [&] (int a, int c) { return (a % 4 == 0) > (c % 4 == 0); });
            std::shuffle (h.begin() + 1 + std::min ((int) h.size() - 1, target / 2), h.end(), rng);
            h.resize ((size_t) target);
        }
        for (int i : h) out.push_back (b * 4 * kTicksPerBeat + i * step);
    }
    std::sort (out.begin(), out.end());
    out.erase (std::unique (out.begin(), out.end()), out.end());
    return out;
}

inline int pickSlice (const GenContext& c, std::mt19937& rng, int wantClass = -1) {
    if (c.numSlices <= 0) return 0;
    if (wantClass >= 0) {
        std::vector<int> m;
        for (int i = 0; i < c.numSlices; ++i) if (i < (int) c.drumClass.size() && c.drumClass[(size_t) i] == wantClass) m.push_back (i);
        if (! m.empty()) return m[std::uniform_int_distribution<size_t> (0, m.size() - 1) (rng)];
    }
    return std::uniform_int_distribution<int> (0, c.numSlices - 1) (rng);
}

// Assign slices to hit times in a given style. Variant (0..5) changes the seed and character.
inline void applySliceStyle (Pattern& p, SliceStyle style, int variant, const GenContext& c, uint32_t seed) {
    std::mt19937 rng (seed * 7919u + (uint32_t) variant * 104729u + (uint32_t) style * 31u);
    if (c.numSlices <= 0) return;
    const bool drums = std::any_of (c.drumClass.begin(), c.drumClass.end(), [] (int k) { return k >= 0; });
    // a small palette: fewer distinct slices = more coherent (Spacious), more = busier (Broken)
    const int paletteSize = std::clamp (2 + variant + (style == SliceStyle::Broken ? 4 : 0), 1, std::max (1, c.numSlices));
    std::vector<int> palette;
    for (int i = 0; i < paletteSize; ++i) palette.push_back (pickSlice (c, rng));
    int last = palette[0];
    const int beat = kTicksPerBeat;
    for (size_t i = 0; i < p.events.size(); ++i) {
        auto& e = p.events[i];
        if (e.locked) { last = e.slice; continue; }
        const int t = e.startTick;
        const int inBar = t % (4 * beat);
        int s = last;
        switch (style) {
            case SliceStyle::Free: s = pickSlice (c, rng); break;
            case SliceStyle::Spacious:
                s = palette[(size_t) ((inBar / (2 * beat) + (t / (4 * beat))) % std::min (paletteSize, 3))]; break;
            case SliceStyle::Dotted:
                s = palette[(size_t) ((t / (beat * 3 / 4)) % paletteSize)]; break;
            case SliceStyle::Quarters:
                s = palette[(size_t) ((t / beat) % paletteSize)]; break;
            case SliceStyle::Eighths:
                s = palette[(size_t) ((t / (beat / 2)) % paletteSize)]; break;
            case SliceStyle::Groovy: {
                const bool down = inBar % beat == 0;
                const bool two4 = inBar == beat || inBar == 3 * beat;
                if (drums) s = pickSlice (c, rng, two4 ? 1 : (down ? 0 : 2));
                else s = down ? palette[0] : (two4 ? palette[(size_t) std::min (1, paletteSize - 1)] : palette[(size_t) (i % (size_t) paletteSize)]);
                break;
            }
            case SliceStyle::Syncopated: {
                const bool on = inBar % (beat / 2) == 0;
                s = on ? palette[(size_t) ((t / beat) % std::max (1, paletteSize / 2))]
                       : palette[(size_t) (paletteSize / 2 + (int) (i % (size_t) std::max (1, paletteSize - paletteSize / 2))) % (size_t) paletteSize];
                break;
            }
            case SliceStyle::Tresillo: {
                // 3+3+2 sixteenths grouping across each half bar
                const int six = (inBar % (2 * beat)) / (beat / 4);
                const int grp = six < 3 ? 0 : (six < 6 ? 1 : 2);
                s = palette[(size_t) ((grp + (inBar / (2 * beat))) % paletteSize)];
                break;
            }
            case SliceStyle::Broken: {
                const float r = std::uniform_real_distribution<float> (0, 1) (rng);
                s = r < 0.35f ? last : palette[std::uniform_int_distribution<size_t> (0, palette.size() - 1) (rng)];
                break;
            }
            case SliceStyle::NumStyles: break;
        }
        e.slice = s; last = s;
    }
}

inline Pattern makeRhythm (int rhythmIndex, float density, int bars, uint32_t seed, const Pattern* keepFrom = nullptr) {
    Pattern p; p.bars = bars;
    std::mt19937 rng (seed);
    const auto& lib = rhythmLibrary();
    const auto& r = lib[(size_t) std::clamp (rhythmIndex, 0, (int) lib.size() - 1)];
    for (int t : rhythmTicks (r, density, bars, rng)) {
        Event e; e.startTick = t;
        if (keepFrom) // carry over slice choice from the event playing at that time
            for (auto& o : keepFrom->events) if (o.startTick <= t) e.slice = o.slice;
        p.events.push_back (e);
    }
    p.fillLengths();
    return p;
}

// "Randomize" button: new rhythm + slices + a few per-event tweaks, keeping locked events.
inline Pattern randomizePattern (const Pattern& old, const GenContext& c, uint32_t seed, float density, int bars) {
    std::mt19937 rng (seed);
    std::uniform_real_distribution<float> u (0, 1);
    const int ri = std::uniform_int_distribution<int> (0, (int) rhythmLibrary().size() - 1) (rng);
    Pattern p = makeRhythm (ri, density, bars, seed);
    // keep locked events (and drop new ones that collide with them)
    std::vector<Event> locked;
    for (auto& e : old.events) if (e.locked && e.startTick < p.lengthTicks()) locked.push_back (e);
    if (! locked.empty()) {
        std::vector<Event> ev;
        for (auto& e : p.events) {
            bool hit = false;
            for (auto& l : locked) hit |= std::abs (l.startTick - e.startTick) < 6;
            if (! hit) ev.push_back (e);
        }
        for (auto& l : locked) ev.push_back (l);
        p.events = ev;
        p.fillLengths();
    }
    const auto style = (SliceStyle) std::uniform_int_distribution<int> (1, (int) SliceStyle::NumStyles - 1) (rng);
    applySliceStyle (p, style, std::uniform_int_distribution<int> (0, kSliceStyleVariants - 1) (rng), c, seed);
    static const int reps[] = { 2, 3, 4 };
    for (auto& e : p.events) {
        if (e.locked) continue;
        if (u (rng) < 0.12f && e.lengthTicks >= 24) e.repeat = reps[std::uniform_int_distribution<int> (0, 2) (rng)];
        if (u (rng) < 0.10f) e.reverse = true;
        if (u (rng) < 0.18f) e.gate = 0.35f + 0.5f * u (rng);
        if (u (rng) < 0.08f) e.pitch = (u (rng) < 0.5f ? -12.0f : 12.0f);
        else if (u (rng) < 0.08f) e.pitch = (float) (std::uniform_int_distribution<int> (-5, 7) (rng));
    }
    return p;
}

// "Samples" shuffle: move each event to a slice from another sample at a similar position.
inline void shuffleSamples (Pattern& p, const GenContext& c, uint32_t seed) {
    if (c.numSamples < 2) return;
    std::mt19937 rng (seed);
    for (auto& e : p.events) {
        if (e.locked) continue;
        const int cur = (e.slice < (int) c.sampleOfSlice.size()) ? c.sampleOfSlice[(size_t) e.slice] : 0;
        std::vector<int> other;
        for (int i = 0; i < c.numSlices; ++i) if (c.sampleOfSlice[(size_t) i] != cur) other.push_back (i);
        if (! other.empty()) e.slice = other[std::uniform_int_distribution<size_t> (0, other.size() - 1) (rng)];
    }
}

// "Slices" shuffle: same rhythm and per-event settings, new slice choices.
inline void shuffleSlices (Pattern& p, const GenContext& c, uint32_t seed) {
    std::mt19937 rng (seed);
    for (auto& e : p.events) if (! e.locked) e.slice = pickSlice (c, rng);
}

} // namespace ss
