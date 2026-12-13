#pragma once
// One playing slice. Direct (resampled) playback when pitch and time move together,
// two-grain overlap-add when they don't (timestretch on and tempo or pitch changed).
#include "Sample.h"

namespace ss {

struct TriggerInfo {
    const Sample* sample = nullptr;
    int sliceStart = 0, sliceEnd = 0;
    bool reverse = false;
    double posSpeed = 1.0;   // source frames per output frame (time)
    double readSpeed = 1.0;  // source frames per output frame (pitch)
    long long durFrames = 0; // output frames before release (gate)
    float gain = 1.0f;
    int declick = 64;        // fade length in output frames
    int delay = 0;           // start offset inside the block
    int bus = 0;
    int key = -1;            // MIDI note for keyboard voices, -1 for sequencer
    double hostSr = 44100.0;
};

class Voice {
public:
    bool active() const { return on; }
    int bus() const { return info.bus; }
    int key() const { return info.key; }
    long long age() const { return played; }

    void start (const TriggerInfo& t) {
        info = t; on = true; played = 0; fadeOut = -1; fadeLen = std::max (1, t.declick);
        const int len = t.sliceEnd - t.sliceStart;
        // output frames until the slice runs out (time pointer reaches the end)
        sliceOutFrames = (long long) ((double) len / std::max (1e-6, t.posSpeed));
        grains = std::abs (t.readSpeed - t.posSpeed) > 1e-4 * t.posSpeed;
        grainLen = std::max (64, (int) (0.045 * t.hostSr));
        g[0] = { 0.0, 0 }; g[1] = { 0.0, grainLen / 2 };
        g[0].src = srcAt (0); g[1].src = srcAt (0);
        delayLeft = t.delay;
    }

    // fade out now (choke / note off)
    void release (int frames) {
        if (! on) return;
        if (fadeOut < 0) { fadeOut = 0; fadeLen = std::max (1, frames); }
    }

    void render (float* L, float* R, int n) {
        if (! on) return;
        const Sample& s = *info.sample;
        const int total = s.numFrames();
        for (int i = 0; i < n; ++i) {
            if (delayLeft > 0) { --delayLeft; continue; }
            if (fadeOut < 0) {
                const long long endAt = std::min (info.durFrames, sliceOutFrames);
                if (played >= endAt - info.declick) { fadeOut = 0; fadeLen = (int) std::max<long long> (1, endAt - played); }
            }
            float env = 1.0f;
            if (played < info.declick) env = (float) played / (float) info.declick;
            if (fadeOut >= 0) {
                env *= 1.0f - (float) fadeOut / (float) fadeLen;
                if (++fadeOut >= fadeLen) { on = false; return; }
            }
            float l = 0, r = 0;
            if (! grains) {
                const double p = srcAt (played);
                read (s, total, p, l, r);
            } else {
                for (auto& gr : g) {
                    if (gr.age >= grainLen) { gr.age = 0; gr.src = srcAt (played); }
                    const float w = 0.5f - 0.5f * std::cos (2.0f * (float) M_PI * (float) gr.age / (float) grainLen);
                    const double p = gr.src + (info.reverse ? -1.0 : 1.0) * info.readSpeed * gr.age;
                    float gl, gR; read (s, total, p, gl, gR);
                    l += w * gl; r += w * gR;
                    ++gr.age;
                }
            }
            const float k = env * info.gain;
            L[i] += l * k; R[i] += r * k;
            ++played;
        }
    }

private:
    struct Grain { double src; int age; };
    TriggerInfo info;
    bool on = false, grains = false;
    long long played = 0, sliceOutFrames = 0;
    int fadeOut = -1, fadeLen = 1, grainLen = 2048, delayLeft = 0;
    Grain g[2];

    double srcAt (long long outFrame) const {
        const double d = info.posSpeed * (double) outFrame;
        return info.reverse ? (double) info.sliceEnd - 1.0 - d : (double) info.sliceStart + d;
    }

    static void read (const Sample& s, int total, double p, float& l, float& r) {
        if (! (p >= 0.0)) p = 0.0;                    // NaN guard
        if (p > (double) (total - 1)) p = (double) (total - 1);
        const int i1 = (int) p;
        const float f = (float) (p - (double) i1);
        const int i0 = std::max (0, i1 - 1), i2 = std::min (total - 1, i1 + 1), i3 = std::min (total - 1, i1 + 2);
        l = hermite (s.L[(size_t) i0], s.L[(size_t) i1], s.L[(size_t) i2], s.L[(size_t) i3], f);
        r = hermite (s.R[(size_t) i0], s.R[(size_t) i1], s.R[(size_t) i2], s.R[(size_t) i3], f);
    }
    static float hermite (float y0, float y1, float y2, float y3, float t) {
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + y1;
    }
};

} // namespace ss
