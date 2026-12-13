#pragma once
// The eight effects (Delay, Reverb, Dynamics, Distortion, Filter, Glitch, Grains, Shaper)
// and the per-bus chain. Every buffer is sized in prepare(); process() never allocates.
#include <vector>
#include <array>
#include <cmath>
#include <algorithm>
#include <cstdint>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace ss {

struct FxContext {
    double sr = 44100.0;
    double bpm = 120.0;
    double ppq = 0.0;     // beat position at block start (keeps running when the host is stopped)
    bool playing = false;
};

// tempo-synced lengths, in beats
inline const std::vector<std::pair<const char*, double>>& syncDivisions() {
    static const std::vector<std::pair<const char*, double>> d = {
        { "1/64", 1.0 / 16 }, { "1/32T", 1.0 / 12 }, { "1/32", 1.0 / 8 }, { "1/16T", 1.0 / 6 },
        { "1/16", 0.25 }, { "1/16D", 0.375 }, { "1/8T", 1.0 / 3 }, { "1/8", 0.5 }, { "1/8D", 0.75 },
        { "1/4T", 2.0 / 3 }, { "1/4", 1.0 }, { "1/4D", 1.5 }, { "1/2", 2.0 }, { "1 Bar", 4.0 }, { "2 Bars", 8.0 },
    };
    return d;
}
inline double divBeats (int i) { const auto& d = syncDivisions(); return d[(size_t) std::clamp (i, 0, (int) d.size() - 1)].second; }

inline float dbToGain (float db) { return std::pow (10.0f, db / 20.0f); }
inline float gainToDb (float g) { return 20.0f * std::log10 (std::max (1e-9f, g)); }
inline bool finite (float x) { return std::isfinite (x); }

// Topology-preserving state variable filter (Simper). Gives LP/BP/HP at once.
struct SVF {
    float ic1 = 0, ic2 = 0, g = 0, k = 1, a1 = 0, a2 = 0, a3 = 0;
    void set (float cutoff, float q, double sr) {
        cutoff = std::clamp (cutoff, 10.0f, (float) (sr * 0.49));
        g = std::tan ((float) M_PI * cutoff / (float) sr);
        k = 1.0f / std::max (0.05f, q);
        a1 = 1.0f / (1.0f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    void reset() { ic1 = ic2 = 0; }
    void tick (float x, float& lp, float& bp, float& hp) {
        const float v3 = x - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2 * v1 - ic1; ic2 = 2 * v2 - ic2;
        lp = v2; bp = v1; hp = x - k * v1 - v2;
    }
    float lp (float x) { float l, b, h; tick (x, l, b, h); return l; }
    float hp (float x) { float l, b, h; tick (x, l, b, h); return h; }
};

// fractional read from a ring buffer, guarded against NaN and the float-rounds-to-n case
inline float ringRead (const std::vector<float>& buf, double pos) {
    const int n = (int) buf.size();
    if (! (pos >= 0.0)) pos = 0.0;
    pos = std::fmod (pos, (double) n);
    int i0 = (int) pos;
    if (i0 >= n) i0 -= n;
    int i1 = i0 + 1; if (i1 >= n) i1 -= n;
    const float f = (float) (pos - (double) (int) pos);
    return buf[(size_t) i0] + f * (buf[(size_t) i1] - buf[(size_t) i0]);
}

// ======================================================================= parameters
enum class FxType { Delay = 0, Reverb, Dynamics, Distortion, Filter, Glitch, Grains, Shaper, Num };
constexpr int kNumFx = (int) FxType::Num;
inline const char* fxName (FxType t) {
    static const char* n[] = { "Delay", "Reverb", "Dynamics", "Distortion", "Filter", "Glitch", "Grains", "Shaper" };
    return n[(int) t];
}

struct DelayP   { int div = 8; float feedback = 0.4f, mix = 0.3f, tone = 0.7f, width = 1.0f; bool pingpong = true; };
struct ReverbP  { float size = 0.6f, decay = 2.5f, damp = 0.5f, predelayMs = 10.0f, mix = 0.25f, width = 1.0f; };
struct DynP     { int mode = 1; float amount = 0.5f, attackMs = 5.0f, releaseMs = 120.0f, outDb = 0.0f, mix = 1.0f; }; // mode 0 comp, 1 OTT
struct DistP    { int type = 0; float driveDb = 12.0f, tone = 0.7f, mix = 1.0f, outDb = 0.0f; };                  // Soft Hard Fold Crush Rectify
struct FiltP    { int type = 0; float cutoff = 0.7f, reso = 0.2f, drive = 0.0f; int lfoDiv = 10; float lfoDepth = 0.0f; }; // LP HP BP Notch
struct GlitchP  { int div = 4; float chance = 0.35f; int lengthSteps = 2; float reverse = 0.2f, tapestop = 0.15f, mix = 1.0f; };
struct GrainsP  { float sizeMs = 80.0f, density = 0.5f, spray = 0.3f, pitch = 0.0f, pitchRand = 0.0f, mix = 0.4f; bool freeze = false; };
struct ShaperP  { int shape = 0; int div = 7; float depth = 0.8f, smoothMs = 4.0f; };                             // Gate Duck SawDn SawUp Square Stairs

struct BusParams {
    std::array<bool, kNumFx> on {};
    std::array<int, kNumFx> order { 0, 1, 2, 3, 4, 5, 6, 7 };
    DelayP delay; ReverbP reverb; DynP dyn; DistP dist; FiltP filt; GlitchP glitch; GrainsP grains; ShaperP shaper;
};

// ======================================================================= effects
class Delay {
public:
    void prepare (double sr) { const int n = (int) (sr * 8.5) + 4; bl.assign ((size_t) n, 0.0f); br.assign ((size_t) n, 0.0f); w = 0; reset(); }
    void reset() { std::fill (bl.begin(), bl.end(), 0.0f); std::fill (br.begin(), br.end(), 0.0f); fl.reset(); fr.reset(); cur = -1; }
    void process (float* L, float* R, int n, const DelayP& p, const FxContext& c) {
        const int size = (int) bl.size();
        const double target = std::clamp (divBeats (p.div) * 60.0 / std::max (20.0, c.bpm) * c.sr, 16.0, (double) size - 8);
        if (cur < 0) cur = target;
        fl.set (800.0f + p.tone * p.tone * 18000.0f, 0.6f, c.sr); fr.set (800.0f + p.tone * p.tone * 18000.0f, 0.6f, c.sr);
        const float fb = std::clamp (p.feedback, 0.0f, 0.95f);
        for (int i = 0; i < n; ++i) {
            cur += (target - cur) * 0.0005;
            const double rp = (double) w - cur + size;
            float dl = ringRead (bl, rp), dr = ringRead (br, rp);
            dl = fl.lp (dl); dr = fr.lp (dr);
            const float inL = L[i], inR = R[i];
            if (p.pingpong) { bl[(size_t) w] = 0.5f * (inL + inR) + fb * dr; br[(size_t) w] = fb * dl; }
            else { bl[(size_t) w] = inL + fb * dl; br[(size_t) w] = inR + fb * dr; }
            if (++w >= size) w = 0;
            const float m = 0.5f * (dl + dr), s = 0.5f * (dl - dr) * p.width;
            L[i] = inL + p.mix * (m + s); R[i] = inR + p.mix * (m - s);
        }
    }
    double tailSec (const DelayP& p, double bpm) const {
        const double t = divBeats (p.div) * 60.0 / bpm;
        return p.feedback < 0.01f ? t : t * std::log (0.001) / std::log (std::max (0.01, (double) p.feedback)) + t;
    }
private:
    std::vector<float> bl, br; int w = 0; double cur = -1; SVF fl, fr;
};

class Reverb {
public:
    void prepare (double sr_) {
        sr = sr_;
        for (int i = 0; i < 8; ++i) line[i].assign ((size_t) (0.25 * sr) + 8, 0.0f);
        for (int i = 0; i < 4; ++i) ap[i].assign ((size_t) (0.02 * sr) + 8, 0.0f);
        pre.assign ((size_t) (0.25 * sr) + 8, 0.0f);
        reset();
    }
    void reset() {
        for (auto& l : line) std::fill (l.begin(), l.end(), 0.0f);
        for (auto& a : ap) std::fill (a.begin(), a.end(), 0.0f);
        std::fill (pre.begin(), pre.end(), 0.0f);
        for (int i = 0; i < 8; ++i) { pos[i] = 0; lpS[i] = 0; }
        for (int i = 0; i < 4; ++i) apPos[i] = 0;
        prePos = 0;
    }
    void process (float* L, float* R, int n, const ReverbP& p, const FxContext&) {
        static const float base[8] = { 0.0297f, 0.0371f, 0.0411f, 0.0437f, 0.0533f, 0.0617f, 0.0707f, 0.0791f };
        static const float apLen[4] = { 0.0047f, 0.0036f, 0.0127f, 0.0093f };
        int len[8]; float g[8];
        const float scale = 0.35f + 2.4f * p.size;
        for (int i = 0; i < 8; ++i) {
            len[i] = std::clamp ((int) (base[i] * scale * sr), 8, (int) line[i].size() - 1);
            g[i] = std::pow (10.0f, -3.0f * (float) len[i] / (std::max (0.1f, p.decay) * (float) sr));
        }
        const float damp = 0.05f + 0.9f * p.damp;
        const int pd = std::clamp ((int) (p.predelayMs * 0.001 * sr), 0, (int) pre.size() - 2);
        for (int s = 0; s < n; ++s) {
            const float in = 0.5f * (L[s] + R[s]);
            pre[(size_t) prePos] = in;
            int rp = prePos - pd; if (rp < 0) rp += (int) pre.size();
            float x = pre[(size_t) rp];
            if (++prePos >= (int) pre.size()) prePos = 0;
            for (int a = 0; a < 4; ++a) { // input diffusion
                const int al = std::clamp ((int) (apLen[a] * sr), 4, (int) ap[a].size() - 1);
                int r2 = apPos[a] - al; if (r2 < 0) r2 += (int) ap[a].size();
                const float d = ap[a][(size_t) r2];
                const float v = x + 0.6f * d;
                ap[a][(size_t) apPos[a]] = v;
                x = d - 0.6f * v;
                if (++apPos[a] >= (int) ap[a].size()) apPos[a] = 0;
            }
            float o[8]; float sum = 0;
            for (int i = 0; i < 8; ++i) {
                int r = pos[i] - len[i]; if (r < 0) r += (int) line[i].size();
                lpS[i] += (1.0f - damp) * (line[i][(size_t) r] - lpS[i]);
                o[i] = lpS[i]; sum += o[i];
            }
            sum *= 0.25f; // Householder: o - 2/N * sum
            for (int i = 0; i < 8; ++i) {
                float v = (o[i] - sum) * g[i] + x * 0.35f;
                if (! finite (v)) v = 0.0f;
                line[i][(size_t) pos[i]] = v;
                if (++pos[i] >= (int) line[i].size()) pos[i] = 0;
            }
            const float wl = o[0] + o[2] + o[4] + o[6], wr = o[1] + o[3] + o[5] + o[7];
            const float m = 0.5f * (wl + wr), sd = 0.5f * (wl - wr) * p.width;
            L[s] += p.mix * 0.6f * (m + sd);
            R[s] += p.mix * 0.6f * (m - sd);
        }
    }
private:
    double sr = 44100;
    std::vector<float> line[8], ap[4], pre;
    int pos[8] {}, apPos[4] {}, prePos = 0; float lpS[8] {};
};

class Dynamics {
public:
    void prepare (double sr_) { sr = sr_; reset(); }
    void reset() { for (auto& b : env) b = 0; for (auto& f : xo) f.reset(); single = 0; }
    void process (float* L, float* R, int n, const DynP& p, const FxContext&) {
        const float at = std::exp (-1.0f / (std::max (0.1f, p.attackMs) * 0.001f * (float) sr));
        const float rl = std::exp (-1.0f / (std::max (5.0f, p.releaseMs) * 0.001f * (float) sr));
        const float out = dbToGain (p.outDb);
        if (p.mode == 0) {
            const float thr = -2.0f - 34.0f * p.amount, ratio = 2.0f + 10.0f * p.amount;
            const float makeup = dbToGain (-thr * (1.0f - 1.0f / ratio) * 0.22f);
            for (int i = 0; i < n; ++i) {
                const float lvl = std::max (std::abs (L[i]), std::abs (R[i]));
                single = lvl > single ? at * single + (1 - at) * lvl : rl * single + (1 - rl) * lvl;
                const float db = gainToDb (single);
                const float gr = db > thr ? (thr + (db - thr) / ratio) - db : 0.0f;
                const float g = dbToGain (gr) * makeup;
                L[i] = out * (L[i] * (1 - p.mix) + L[i] * g * p.mix);
                R[i] = out * (R[i] * (1 - p.mix) + R[i] * g * p.mix);
            }
            return;
        }
        // OTT-style: three bands, each pushed down above -24 dB and lifted below -36 dB
        for (int k = 0; k < 4; ++k) xo[k].set (k < 2 ? 120.0f : 2500.0f, 0.7071f, sr), xo[k + 4].set (k < 2 ? 120.0f : 2500.0f, 0.7071f, sr);
        const float depth = p.amount;
        for (int i = 0; i < n; ++i) {
            float in[2] = { L[i], R[i] }, res[2] = { 0, 0 };
            float band[2][3];
            for (int ch = 0; ch < 2; ++ch) {
                SVF* f = &xo[ch * 4];
                float lo = f[1].lp (f[0].lp (in[ch]));
                float rest = in[ch] - lo; // complementary split keeps the sum flat
                float mid = f[3].lp (f[2].lp (rest));
                float hi = rest - mid;
                band[ch][0] = lo; band[ch][1] = mid; band[ch][2] = hi;
            }
            for (int b = 0; b < 3; ++b) {
                const float lvl = std::max (std::abs (band[0][b]), std::abs (band[1][b]));
                env[b] = lvl > env[b] ? at * env[b] + (1 - at) * lvl : rl * env[b] + (1 - rl) * lvl;
                const float db = gainToDb (env[b]);
                float gr = 0;
                if (db > -24.0f) gr = -(db + 24.0f) * (1.0f - 1.0f / 8.0f) * depth;
                else if (db < -36.0f && db > -75.0f) gr = std::min (24.0f, (-36.0f - db) * 0.75f) * depth;
                const float g = dbToGain (gr + 6.0f * depth);
                res[0] += band[0][b] * g; res[1] += band[1][b] * g;
            }
            L[i] = out * (in[0] * (1 - p.mix) + res[0] * p.mix);
            R[i] = out * (in[1] * (1 - p.mix) + res[1] * p.mix);
        }
    }
private:
    double sr = 44100; float env[3] {}; float single = 0; SVF xo[8];
};

class Distortion {
public:
    void prepare (double sr_) { sr = sr_; reset(); }
    void reset() { tl.reset(); tr.reset(); holdL = holdR = 0; holdN = 0; dcL = dcR = 0; dcxL = dcxR = 0; envIn = envOut = 0; match = 0.5f; }
    void process (float* L, float* R, int n, const DistP& p, const FxContext&) {
        const float drive = dbToGain (p.driveDb);
        const float outG = dbToGain (p.outDb);
        // automatic level match: the wet signal is scaled to the dry loudness (0.4 s average),
        // so drive changes the tone, not the volume. Held through silence.
        const float avg = std::exp (-1.0f / (0.4f * (float) sr));
        tl.set (600.0f + p.tone * p.tone * 19000.0f, 0.6f, sr); tr.set (600.0f + p.tone * p.tone * 19000.0f, 0.6f, sr);
        const int hold = 1 + (int) (p.driveDb / 36.0f * 15.0f);
        const float levels = std::pow (2.0f, 12.0f - p.driveDb / 36.0f * 9.0f);
        for (int i = 0; i < n; ++i) {
            float x[2] = { L[i] * drive, R[i] * drive };
            for (int ch = 0; ch < 2; ++ch) {
                float v = x[ch];
                switch (p.type) {
                    case 0: v = std::tanh (v); break;
                    case 1: v = std::clamp (v, -1.0f, 1.0f); break;
                    case 2: v = std::sin (v * 0.5f * (float) M_PI); break;
                    case 3: {
                        float& h = ch == 0 ? holdL : holdR;
                        if (holdN == 0) h = std::round (std::clamp (v, -1.0f, 1.0f) * levels) / levels;
                        v = h; break;
                    }
                    default: v = std::tanh (v + 0.5f * std::abs (v)); break; // even harmonics
                }
                x[ch] = v;
            }
            if (p.type == 3 && ++holdN >= hold) holdN = 0;
            // DC blocker (rectify adds offset)
            float yl = x[0] - dcxL + 0.995f * dcL; dcxL = x[0]; dcL = yl;
            float yr = x[1] - dcxR + 0.995f * dcR; dcxR = x[1]; dcR = yr;
            yl = tl.lp (yl); yr = tr.lp (yr);
            const float ein = 0.5f * (L[i] * L[i] + R[i] * R[i]), eout = 0.5f * (yl * yl + yr * yr);
            envIn = avg * envIn + (1 - avg) * ein; envOut = avg * envOut + (1 - avg) * eout;
            if (envIn > 1e-7f && envOut > 1e-9f) {
                const float target = std::clamp (std::sqrt (envIn / envOut), 0.06f, 2.0f);
                match += 0.0005f * (target - match);
            }
            yl *= match * outG; yr *= match * outG;
            L[i] = L[i] * (1 - p.mix) + yl * p.mix;
            R[i] = R[i] * (1 - p.mix) + yr * p.mix;
        }
    }
private:
    double sr = 44100; SVF tl, tr; float holdL = 0, holdR = 0; int holdN = 0; float dcL = 0, dcR = 0, dcxL = 0, dcxR = 0;
    float envIn = 0, envOut = 0, match = 0.5f;
};

class Filter {
public:
    void prepare (double sr_) { sr = sr_; reset(); }
    void reset() { fl.reset(); fr.reset(); smooth = -1; }
    void process (float* L, float* R, int n, const FiltP& p, const FxContext& c) {
        const double beatsPerSample = c.bpm / 60.0 / sr;
        const double period = divBeats (p.lfoDiv);
        const float drive = 1.0f + p.drive * 8.0f;
        const float q = 0.5f + p.reso * p.reso * 14.0f;
        for (int i = 0; i < n; i += 16) {
            const int m = std::min (16, n - i);
            const double ph = std::fmod ((c.ppq + i * beatsPerSample) / period, 1.0);
            const float lfo = (float) std::sin (2.0 * M_PI * ph);
            const float oct = (p.cutoff * 10.0f) + lfo * p.lfoDepth * 4.0f;
            const float target = std::clamp (20.0f * std::pow (2.0f, oct), 20.0f, 20000.0f);
            if (smooth < 0) smooth = target;
            smooth += 0.3f * (target - smooth);
            fl.set (smooth, q, sr); fr.set (smooth, q, sr);
            for (int k = i; k < i + m; ++k) {
                float x[2] = { L[k], R[k] };
                if (p.drive > 0.001f) { x[0] = std::tanh (x[0] * drive) / std::tanh (drive); x[1] = std::tanh (x[1] * drive) / std::tanh (drive); }
                float lp, bp, hp, out[2];
                for (int ch = 0; ch < 2; ++ch) {
                    (ch == 0 ? fl : fr).tick (x[ch], lp, bp, hp);
                    switch (p.type) { case 0: out[ch] = lp; break; case 1: out[ch] = hp; break; case 2: out[ch] = bp; break; default: out[ch] = lp + hp; break; }
                }
                L[k] = out[0]; R[k] = out[1];
            }
        }
    }
private:
    double sr = 44100; SVF fl, fr; float smooth = -1;
};

// Beat-repeat style glitch: on each grid step it may grab the step just played and loop it,
// play it backwards, or slow it to a stop.
class Glitch {
public:
    void prepare (double sr_) { sr = sr_; const int sz = (int) (sr * 9.0) + 8; bl.assign ((size_t) sz, 0.0f); br.assign ((size_t) sz, 0.0f); reset(); }
    void reset() { std::fill (bl.begin(), bl.end(), 0.0f); std::fill (br.begin(), br.end(), 0.0f); w = 0; lastStep = -1; active = 0; rng = 0x1234567u; }
    void process (float* L, float* R, int n, const GlitchP& p, const FxContext& c) {
        const double stepBeats = divBeats (p.div);
        const double bps = c.bpm / 60.0 / sr;
        const int size = (int) bl.size();
        const double stepLen = std::min ((double) size / 3.0, stepBeats / bps);
        for (int i = 0; i < n; ++i) {
            bl[(size_t) w] = L[i]; br[(size_t) w] = R[i];
            const double beat = c.ppq + i * bps;
            const long long step = (long long) std::floor (beat / stepBeats);
            if (step != lastStep) {
                lastStep = step;
                if (active > 0) --active;
                if (active <= 0) {
                    if (rand01() < p.chance) {
                        active = std::max (1, p.lengthSteps);
                        segStart = (double) w - stepLen; segLen = stepLen; played = 0;
                        const float r = rand01();
                        mode = r < p.tapestop ? 2 : (r < p.tapestop + p.reverse ? 1 : 0);
                        tapePos = 0; tapeSpeed = 1.0;
                    } else active = 0;
                }
            }
            if (active > 0) {
                double rp;
                const double ph = std::fmod (played, segLen);
                if (mode == 0) rp = segStart + ph;
                else if (mode == 1) rp = segStart + segLen - 1 - ph;
                else { tapeSpeed = std::max (0.0, 1.0 - played / (segLen * active)); tapePos += tapeSpeed; rp = segStart + std::fmod (tapePos, segLen); }
                const double fade = std::min (1.0, std::min (ph, segLen - ph) / (0.002 * sr));
                const float gl = (float) fade * ringRead (bl, rp + size), gr = (float) fade * ringRead (br, rp + size);
                L[i] = L[i] * (1 - p.mix) + gl * p.mix;
                R[i] = R[i] * (1 - p.mix) + gr * p.mix;
                played += 1.0;
            }
            if (++w >= size) w = 0;
        }
    }
private:
    float rand01() { rng = rng * 1664525u + 1013904223u; return (float) (rng >> 8) / 16777216.0f; }
    double sr = 44100; std::vector<float> bl, br; int w = 0; long long lastStep = -1; int active = 0, mode = 0;
    double segStart = 0, segLen = 1, played = 0, tapePos = 0, tapeSpeed = 1; uint32_t rng = 1;
};

class Grains {
public:
    void prepare (double sr_) { sr = sr_; const int sz = (int) (sr * 4.0); bl.assign ((size_t) sz, 0.0f); br.assign ((size_t) sz, 0.0f); reset(); }
    void reset() { std::fill (bl.begin(), bl.end(), 0.0f); std::fill (br.begin(), br.end(), 0.0f); w = 0; for (auto& g : gr) g.on = false; untilNext = 0; }
    void process (float* L, float* R, int n, const GrainsP& p, const FxContext&) {
        const int size = (int) bl.size();
        const double gl = std::clamp (p.sizeMs, 10.0f, 500.0f) * 0.001 * sr;
        const double perSec = 2.0 + p.density * p.density * 80.0;
        for (int i = 0; i < n; ++i) {
            if (! p.freeze) { bl[(size_t) w] = L[i]; br[(size_t) w] = R[i]; if (++w >= size) w = 0; }
            if (--untilNext <= 0) {
                untilNext = (int) (sr / perSec * (0.6 + 0.8 * rand01()));
                for (auto& g : gr) if (! g.on) {
                    const float semis = p.pitch + p.pitchRand * 12.0f * (2 * rand01() - 1);
                    g.rate = std::pow (2.0, semis / 12.0);
                    g.len = gl;
                    const double back = gl * std::max (1.0, g.rate) + p.spray * sr * 1.5 * rand01() + 64;
                    g.pos = (double) w - std::min (back, (double) size - gl * 4 - 8);
                    g.age = 0; g.on = true;
                    const float pan = (2 * rand01() - 1) * 0.8f;
                    g.gl = std::sqrt (0.5f * (1 - pan)); g.gr = std::sqrt (0.5f * (1 + pan));
                    break;
                }
            }
            float ol = 0, orr = 0;
            for (auto& g : gr) {
                if (! g.on) continue;
                const float win = 0.5f - 0.5f * std::cos (2.0f * (float) M_PI * (float) (g.age / g.len));
                const double rp = g.pos + g.age * g.rate + size;
                const float m = 0.5f * (ringRead (bl, rp) + ringRead (br, rp));
                ol += win * m * g.gl; orr += win * m * g.gr;
                g.age += 1; if (g.age >= g.len) g.on = false;
            }
            const float norm = 1.0f / std::sqrt (std::max (1.0f, (float) (perSec * gl / sr)));
            L[i] = L[i] * (1 - p.mix) + ol * norm * 4.0f * p.mix;
            R[i] = R[i] * (1 - p.mix) + orr * norm * 4.0f * p.mix;
        }
    }
private:
    struct G { bool on = false; double pos = 0, age = 0, len = 1, rate = 1; float gl = 0.7f, gr = 0.7f; };
    float rand01() { rng = rng * 1664525u + 1013904223u; return (float) (rng >> 8) / 16777216.0f; }
    double sr = 44100; std::vector<float> bl, br; int w = 0, untilNext = 0; std::array<G, 40> gr {}; uint32_t rng = 99;
};

class Shaper {
public:
    void prepare (double sr_) { sr = sr_; reset(); }
    void reset() { g = 1.0f; }
    static float shapeAt (int shape, double ph) {
        switch (shape) {
            case 0: return ph < 0.5 ? 1.0f : 0.0f;                                      // Gate
            case 1: return (float) std::min (1.0, std::pow (ph / 0.45, 0.7));              // Duck
            case 2: return (float) (1.0 - ph);                                             // Saw down
            case 3: return (float) ph;                                                     // Saw up
            case 4: return ph < 0.25 || (ph >= 0.5 && ph < 0.75) ? 1.0f : 0.0f;           // Square (double)
            default: return (float) (std::floor (ph * 4.0) / 3.0);                         // Stairs
        }
    }
    void process (float* L, float* R, int n, const ShaperP& p, const FxContext& c) {
        const double bps = c.bpm / 60.0 / sr, period = divBeats (p.div);
        const float a = std::exp (-1.0f / (std::max (0.2f, p.smoothMs) * 0.001f * (float) sr));
        for (int i = 0; i < n; ++i) {
            const double ph = std::fmod ((c.ppq + i * bps) / period, 1.0);
            const float target = 1.0f - p.depth * (1.0f - shapeAt (p.shape, ph < 0 ? ph + 1 : ph));
            g = a * g + (1 - a) * target;
            L[i] *= g; R[i] *= g;
        }
    }
private:
    double sr = 44100; float g = 1;
};

class FxChain {
public:
    void prepare (double sr) { delay.prepare (sr); reverb.prepare (sr); dyn.prepare (sr); dist.prepare (sr); filt.prepare (sr); glitch.prepare (sr); grains.prepare (sr); shaper.prepare (sr); }
    void reset() { delay.reset(); reverb.reset(); dyn.reset(); dist.reset(); filt.reset(); glitch.reset(); grains.reset(); shaper.reset(); }
    void process (float* L, float* R, int n, const BusParams& p, const FxContext& c) {
        for (int k = 0; k < kNumFx; ++k) {
            const int t = std::clamp (p.order[(size_t) k], 0, kNumFx - 1);
            if (! p.on[(size_t) t]) { wasOn[t] = false; continue; }
            if (! wasOn[t]) { resetOne (t); wasOn[t] = true; }
            switch ((FxType) t) {
                case FxType::Delay:      delay.process (L, R, n, p.delay, c); break;
                case FxType::Reverb:     reverb.process (L, R, n, p.reverb, c); break;
                case FxType::Dynamics:   dyn.process (L, R, n, p.dyn, c); break;
                case FxType::Distortion: dist.process (L, R, n, p.dist, c); break;
                case FxType::Filter:     filt.process (L, R, n, p.filt, c); break;
                case FxType::Glitch:     glitch.process (L, R, n, p.glitch, c); break;
                case FxType::Grains:     grains.process (L, R, n, p.grains, c); break;
                case FxType::Shaper:     shaper.process (L, R, n, p.shaper, c); break;
                case FxType::Num: break;
            }
        }
    }
    double tailSec (const BusParams& p, double bpm) const {
        double t = 0;
        if (p.on[(size_t) FxType::Delay]) t += delay.tailSec (p.delay, bpm);
        if (p.on[(size_t) FxType::Reverb]) t += p.reverb.decay + p.reverb.predelayMs * 0.001;
        if (p.on[(size_t) FxType::Grains]) t += 1.5 + p.grains.spray * 1.5;
        if (p.on[(size_t) FxType::Glitch]) t += divBeats (p.glitch.div) * p.glitch.lengthSteps * 60.0 / bpm;
        return t;
    }
private:
    void resetOne (int t) {
        switch ((FxType) t) {
            case FxType::Delay: delay.reset(); break; case FxType::Reverb: reverb.reset(); break;
            case FxType::Dynamics: dyn.reset(); break; case FxType::Distortion: dist.reset(); break;
            case FxType::Filter: filt.reset(); break; case FxType::Glitch: glitch.reset(); break;
            case FxType::Grains: grains.reset(); break; case FxType::Shaper: shaper.reset(); break;
            case FxType::Num: break;
        }
    }
    Delay delay; Reverb reverb; Dynamics dyn; Distortion dist; Filter filt; Glitch glitch; Grains grains; Shaper shaper;
    bool wasOn[kNumFx] {};
};

} // namespace ss
