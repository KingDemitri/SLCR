#pragma once
// Slice detection. Runs off the audio thread (on load or when settings change).
#include "Sample.h"
#include <complex>

namespace ss {

namespace detail {

inline void fft (std::vector<std::complex<float>>& a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap (a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const float ang = (float) (-2.0 * M_PI / (double) len);
        const std::complex<float> wl (std::cos (ang), std::sin (ang));
        for (size_t i = 0; i < n; i += len) {
            std::complex<float> w (1.0f, 0.0f);
            for (size_t k = 0; k < len / 2; ++k) {
                auto u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}

inline std::vector<float> mono (const Sample& s) {
    std::vector<float> m (s.L.size());
    for (size_t i = 0; i < m.size(); ++i) m[i] = 0.5f * (s.L[i] + s.R[i]);
    return m;
}

// Spectral flux per hop, plus per-band flux (low <150 Hz, mid 150-2k, high >5k) for drum mode.
struct Onsets {
    int hop = 256;
    std::vector<float> flux, low, mid, high;
};

inline Onsets spectralFlux (const std::vector<float>& x, double sr, int a, int b) {
    Onsets o;
    const int N = 1024;
    o.hop = std::max (64, (int) std::lround (256.0 * sr / 44100.0));
    std::vector<float> win (N);
    for (int i = 0; i < N; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * (float) M_PI * i / (N - 1));
    std::vector<float> prev (N / 2 + 1, 0.0f);
    std::vector<std::complex<float>> buf (N);
    const int binLow = std::max (1, (int) (150.0 * N / sr));
    const int binMid = (int) (2000.0 * N / sr);
    const int binHigh = (int) (5000.0 * N / sr);
    bool first = true;
    for (int pos = a; pos < b; pos += o.hop) {
        for (int i = 0; i < N; ++i) {
            const int idx = pos + i - N / 2;
            const float v = (idx >= a && idx < b) ? x[(size_t) idx] : 0.0f;
            buf[(size_t) i] = { v * win[(size_t) i], 0.0f };
        }
        fft (buf);
        float f = 0, fl = 0, fm = 0, fh = 0;
        for (int k = 1; k <= N / 2; ++k) {
            const float mag = std::log1p (100.0f * std::abs (buf[(size_t) k]));
            const float d = first ? 0.0f : std::max (0.0f, mag - prev[(size_t) k]);
            prev[(size_t) k] = mag;
            f += d;
            if (k < binLow) fl += d;
            else if (k < binMid) fm += d;
            else if (k >= binHigh) fh += d;
        }
        first = false;
        o.flux.push_back (f); o.low.push_back (fl); o.mid.push_back (fm); o.high.push_back (fh);
    }
    return o;
}

// Adaptive-threshold peak picking. sensitivity 0..1 (1 = most slices).
inline std::vector<int> pickPeaks (const std::vector<float>& f, float sensitivity) {
    std::vector<int> peaks;
    const int n = (int) f.size();
    if (n < 3) return peaks;
    float mx = 1e-9f;
    for (float v : f) mx = std::max (mx, v);
    // delta above local mean: high sensitivity → small delta
    const float s = std::clamp (sensitivity, 0.0f, 1.0f);
    const float delta = mx * (0.02f + 0.45f * (1.0f - s) * (1.0f - s));
    const int W = 8;
    std::vector<float> tmp;
    for (int i = 1; i < n - 1; ++i) {
        if (! (f[(size_t) i] >= f[(size_t) i - 1] && f[(size_t) i] > f[(size_t) i + 1])) continue;
        tmp.clear();
        for (int j = std::max (0, i - W); j <= std::min (n - 1, i + W); ++j) tmp.push_back (f[(size_t) j]);
        std::nth_element (tmp.begin(), tmp.begin() + (long) tmp.size() / 2, tmp.end());
        const float med = tmp[tmp.size() / 2];
        if (f[(size_t) i] > med + delta) peaks.push_back (i);
    }
    return peaks;
}

// The flux frame only says "an attack is somewhere in this 23 ms window". Find the sharpest
// energy rise inside it (0.5 ms steps), back up to the quiet point just before that rise,
// then onto the nearest zero crossing so the slice starts clean.
inline int refineOnset (const std::vector<float>& x, int pos, int lo, double sr) {
    const int n = (int) x.size();
    const int w = std::max (8, (int) (0.0005 * sr));
    const int a = std::max (lo, pos - (int) (0.014 * sr)), b = std::min (n - w, pos + (int) (0.014 * sr));
    if (b <= a + 2 * w) return std::clamp (pos, lo, n - 1);
    std::vector<float> e;
    for (int p = a; p < b; p += w) {
        float s = 0; // first difference: attacks stand out over low ringing (kick tails, sub)
        for (int i = 0; i < w; ++i) { const float d = x[(size_t) (p + i)] - (p + i > 0 ? x[(size_t) (p + i - 1)] : 0.0f); s += d * d; }
        e.push_back (std::log (s + 1e-9f));
    }
    // rise over 2 ms, compared with the 2 ms before
    const int k = 4;
    int bestI = 0; float bestRise = -1e9f;
    for (int i = k; i + k < (int) e.size(); ++i) {
        float before = 0, after = 0;
        for (int j = 0; j < k; ++j) { before += e[(size_t) (i - 1 - j)]; after += e[(size_t) (i + j)]; }
        if (after - before > bestRise) { bestRise = after - before; bestI = i; }
    }
    int i = bestI;
    while (i > 0 && bestI - i < 8 && e[(size_t) i - 1] < e[(size_t) i]) --i; // walk down to the quiet point
    int best = a + i * w;
    const int zc = (int) (0.002 * sr);
    for (int d = 0; d < zc; ++d) {
        for (int sgn = -1; sgn <= 1; sgn += 2) {
            const int p = best + sgn * d;
            if (p <= lo || p >= (int) x.size()) continue;
            if ((x[(size_t) p - 1] <= 0.0f && x[(size_t) p] > 0.0f) || (x[(size_t) p - 1] >= 0.0f && x[(size_t) p] < 0.0f))
                return p;
        }
    }
    return best;
}

// Level rise at an onset: RMS dB of the 12 ms after minus the 12 ms before.
inline float levelRiseDb (const std::vector<float>& x, int p, double sr) {
    const int w = (int) (0.012 * sr), n = (int) x.size();
    double a = 0, b = 0;
    for (int i = 0; i < w; ++i) {
        if (p - 1 - i >= 0) b += (double) x[(size_t) (p - 1 - i)] * x[(size_t) (p - 1 - i)];
        if (p + i < n) a += (double) x[(size_t) (p + i)] * x[(size_t) (p + i)];
    }
    return (float) (10.0 * std::log10 ((a + 1e-10) / (b + 1e-10)));
}

// Score every flux peak by (flux height) x (how much the level rises there), then keep the
// ones above a threshold set by sensitivity, relative to the strongest. Ranking this way
// keeps the real note and drum starts first; buzz inside held notes and note endings score low.
inline std::vector<int> scoredOnsets (const std::vector<float>& x, double sr, int a, const Onsets& o, float sensitivity) {
    std::vector<std::pair<float, int>> cand;
    for (int i : pickPeaks (o.flux, 1.0f)) {
        const int p = refineOnset (x, a + i * o.hop, a, sr);
        const float rise = std::clamp (levelRiseDb (x, p, sr), 0.0f, 30.0f);
        cand.push_back ({ o.flux[(size_t) i] * (0.2f + rise), p });
    }
    float mx = 1e-9f;
    for (auto& c : cand) mx = std::max (mx, c.first);
    const float s = std::clamp (sensitivity, 0.0f, 1.0f);
    const float thr = mx * 0.6f * (1.0f - s) * (1.0f - s) + mx * 0.004f;
    std::vector<int> out;
    for (auto& c : cand) if (c.first >= thr) out.push_back (c.second);
    return out;
}

inline std::vector<int> rmsOnsets (const std::vector<float>& x, double sr, int a, int b, float sensitivity) {
    std::vector<int> out;
    const int hop = std::max (16, (int) (0.005 * sr));
    std::vector<float> db;
    for (int p = a; p < b; p += hop) {
        double e = 0; int c = 0;
        for (int i = 0; i < hop * 2 && p + i < b; ++i, ++c) e += (double) x[(size_t) (p + i)] * x[(size_t) (p + i)];
        db.push_back ((float) (10.0 * std::log10 (e / std::max (1, c) + 1e-12)));
    }
    const float riseDb = 1.5f + 12.0f * (1.0f - std::clamp (sensitivity, 0.0f, 1.0f));
    float slow = db.empty() ? -120.0f : db[0];
    bool armed = true;
    for (size_t i = 1; i < db.size(); ++i) {
        const float rise = db[i] - slow;
        if (armed && rise > riseDb && db[i] > -50.0f) { out.push_back (a + (int) i * hop); armed = false; }
        if (rise < riseDb * 0.4f) armed = true;
        slow += 0.15f * (db[i] - slow);
    }
    return out;
}

// Kick / snare / hat from what the hit adds: band energy (below 150 Hz, 150 Hz-5 kHz,
// above 5 kHz) in the 40 ms after the onset minus the 40 ms before it, so a kick still
// ringing underneath a hat doesn't make the hat read as a kick.
inline void bandEnergy (const std::vector<float>& x, int start, int len, double sr, double& lo, double& mi, double& hi) {
    const int N = 2048;
    std::vector<std::complex<float>> buf ((size_t) N);
    for (int i = 0; i < N; ++i) {
        const int idx = start + i;
        const bool in = i < len && idx >= 0 && idx < (int) x.size();
        const float w = in ? 0.5f - 0.5f * std::cos (2.0f * (float) M_PI * i / (float) std::max (1, len - 1)) : 0.0f;
        buf[(size_t) i] = { in ? x[(size_t) idx] * w : 0.0f, 0.0f };
    }
    fft (buf);
    lo = mi = hi = 0;
    for (int k = 1; k <= N / 2; ++k) {
        const double f = k * sr / N, e = std::norm (buf[(size_t) k]);
        if (f < 150) lo += e; else if (f < 5000) mi += e; else hi += e;
    }
}

inline int classifyDrum (const std::vector<float>& x, int start, int end, double sr) {
    const int len = std::min ({ end - start, (int) (0.04 * sr), 2048 });
    double lo, mi, hi, lo0, mi0, hi0;
    bandEnergy (x, start, len, sr, lo, mi, hi);
    bandEnergy (x, start - len, len, sr, lo0, mi0, hi0);
    lo = std::max (0.0, lo - lo0); mi = std::max (0.0, mi - mi0); hi = std::max (0.0, hi - hi0);
    const double tot = lo + mi + hi + 1e-12;
    if (lo / tot > 0.45) return 0;
    if (hi / tot > 0.5) return 2;
    return 1;
}

} // namespace detail

// How many slices a setting gives, approximately, for the UI readout ("51 Slices").
inline void computeSlices (Sample& s, int sampleIndex) {
    using namespace detail;
    s.slices.clear();
    const auto& st = s.sliceSettings;
    const int total = s.numFrames();
    if (total <= 0) return;
    int a = std::clamp ((int) (st.rangeStartSec * s.sampleRate), 0, total - 1);
    int b = st.rangeEndSec < 0 ? total : std::clamp ((int) (st.rangeEndSec * s.sampleRate), a + 1, total);
    const double sr = s.sampleRate;
    std::vector<int> starts { a };
    std::vector<int> drumCls { -1 };
    const auto x = mono (s);

    auto addOnsets = [&] (const std::vector<int>& pos) {
        for (int p : pos) if (p > a && p < b) starts.push_back (p);
    };

    switch (st.mode) {
        case SliceMode::Transient: {
            auto o = spectralFlux (x, sr, a, b);
            addOnsets (scoredOnsets (x, sr, a, o, st.sensitivity));
            break;
        }
        case SliceMode::RMS: {
            std::vector<int> pos;
            for (int p : rmsOnsets (x, sr, a, b, st.sensitivity)) pos.push_back (refineOnset (x, p, a, sr));
            addOnsets (pos);
            break;
        }
        case SliceMode::Fixed: {
            const int n = 1 + (int) std::lround (std::clamp (st.sensitivity, 0.0f, 1.0f) * 63.0f);
            for (int i = 1; i < n; ++i) starts.push_back (a + (int) ((long long) (b - a) * i / n));
            break;
        }
        case SliceMode::Grid: {
            static const double beats[] = { 4.0, 2.0, 1.0, 0.5, 0.25, 0.125 };
            const int idx = std::clamp ((int) (st.sensitivity * 6.0f), 0, 5);
            const double step = beats[idx] * 60.0 / std::max (20.0, s.bpm) * sr;
            for (double p = a + step; p < b - 1; p += step) starts.push_back ((int) std::lround (p));
            break;
        }
        case SliceMode::OneShot: break;
        case SliceMode::Drum: {
            auto o = spectralFlux (x, sr, a, b);
            for (int p : scoredOnsets (x, sr, a, o, st.sensitivity)) { starts.push_back (p); drumCls.push_back (-1); }
            break;
        }
        case SliceMode::NumModes: break;
    }

    // sort (keeping drum classes aligned), drop duplicates and enforce min gap
    std::vector<std::pair<int, int>> sc;
    for (size_t i = 0; i < starts.size(); ++i) sc.push_back ({ starts[i], i < drumCls.size() ? drumCls[i] : -1 });
    std::sort (sc.begin(), sc.end());
    const int minGap = std::max ((int) (0.010 * sr), (int) (st.minGapMs * 0.001 * sr));
    std::vector<std::pair<int, int>> kept;
    for (auto& p : sc) {
        if (! kept.empty() && p.first - kept.back().first < minGap) continue;
        kept.push_back (p);
    }
    // first slice of a drum loop: classify it too
    for (size_t i = 0; i < kept.size(); ++i) {
        Slice sl;
        sl.start = kept[i].first;
        sl.end = (i + 1 < kept.size()) ? kept[i + 1].first : b;
        sl.sampleIndex = sampleIndex;
        sl.drumClass = st.mode == SliceMode::Drum ? classifyDrum (x, sl.start, sl.end, sr) : -1;
        if (sl.length() > 16) s.slices.push_back (sl);
    }
}

} // namespace ss
