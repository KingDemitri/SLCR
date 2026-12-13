#pragma once
// Every automatable parameter is declared once here: id, name, range, default, and how it
// reaches the engine. The layout, the audio-thread read and the presets all use this table.
#include <juce_audio_processors/juce_audio_processors.h>
#include "Engine.h"
#include <functional>

struct ParamDef
{
    enum Kind { Float, Int, Choice } kind;
    juce::String id, name;
    float lo = 0, hi = 1, def = 0, centre = 0; // centre > 0: skew so this value sits mid-travel
    juce::String unit;
    juce::StringArray choices;
    std::function<void (ss::GlobalParams&, float)> apply; // plain (denormalised) value
    juce::String helpKey; // which help entry explains it (fx params share one per suffix)
};

namespace slcr {

inline juce::StringArray divisionNames()
{
    juce::StringArray a;
    for (auto& d : ss::syncDivisions()) a.add (d.first);
    return a;
}
inline const juce::StringArray& offOn() { static const juce::StringArray a { "Off", "On" }; return a; }

inline const char* busPrefix (int b) { static const char* p[] = { "m_", "b1_", "b2_" }; return p[b]; }
inline const char* busName (int b) { static const char* n[] = { "Master", "Bus 1", "Bus 2" }; return n[b]; }

// effect parameter ids within a bus (prefix + suffix), used by the editor to build cards
struct FxParamIds { ss::FxType type; std::vector<juce::String> suffixes; };
inline const std::vector<FxParamIds>& fxParamLayout()
{
    static const std::vector<FxParamIds> l = {
        { ss::FxType::Delay,      { "dlyTime", "dlyFb", "dlyTone", "dlyWidth", "dlyPing", "dlyMix" } },
        { ss::FxType::Reverb,     { "rvbSize", "rvbDecay", "rvbDamp", "rvbPre", "rvbWidth", "rvbMix" } },
        { ss::FxType::Dynamics,   { "dynMode", "dynAmt", "dynAtk", "dynRel", "dynOut", "dynMix" } },
        { ss::FxType::Distortion, { "distType", "distDrive", "distTone", "distOut", "distMix" } },
        { ss::FxType::Filter,     { "filtType", "filtCut", "filtRes", "filtDrive", "filtLfoRate", "filtLfoDepth" } },
        { ss::FxType::Glitch,     { "glDiv", "glChance", "glLen", "glRev", "glTape", "glMix" } },
        { ss::FxType::Grains,     { "grSize", "grDensity", "grSpray", "grPitch", "grRand", "grFreeze", "grMix" } },
        { ss::FxType::Shaper,     { "shShape", "shRate", "shDepth", "shSmooth" } },
    };
    return l;
}
inline juce::String fxOnId (int bus, int fx) { return juce::String (busPrefix (bus)) + "fx" + juce::String (fx) + "On"; }

inline const std::vector<ParamDef>& paramTable()
{
    static const std::vector<ParamDef> table = [] {
        using GP = ss::GlobalParams;
        std::vector<ParamDef> v;
        auto fl = [&] (juce::String id, juce::String name, float lo, float hi, float def, float centre, juce::String unit,
                       std::function<void (GP&, float)> f, juce::String help = {}) {
            v.push_back ({ ParamDef::Float, id, name, lo, hi, def, centre, unit, {}, std::move (f), help.isEmpty() ? id : help });
        };
        auto in = [&] (juce::String id, juce::String name, int lo, int hi, int def, juce::String unit,
                       std::function<void (GP&, float)> f, juce::String help = {}) {
            v.push_back ({ ParamDef::Int, id, name, (float) lo, (float) hi, (float) def, 0, unit, {}, std::move (f), help.isEmpty() ? id : help });
        };
        auto ch = [&] (juce::String id, juce::String name, juce::StringArray c, int def,
                       std::function<void (GP&, float)> f, juce::String help = {}) {
            v.push_back ({ ParamDef::Choice, id, name, 0, (float) c.size() - 1, (float) def, 0, {}, c, std::move (f), help.isEmpty() ? id : help });
        };
        auto idx = [] (float x) { return (int) std::lround (x); };

        // ---- global
        in ("pitch", "Pitch", -24, 24, 0, "st", [] (GP& p, float x) { p.pitch = x; });
        fl ("outGain", "Output", -36.0f, 12.0f, 0.0f, 0, "dB", [] (GP& p, float x) { p.outDb = x; });
        fl ("presetLevel", "Preset Level", -18.0f, 18.0f, 0.0f, 0, "dB", [] (GP& p, float x) { p.presetDb = x; });
        fl ("swing", "Swing", 0.0f, 100.0f, 0.0f, 0, "%", [] (GP& p, float x) { p.swing = x / 100.0f; });
        ch ("swingGrid", "Swing Grid", { "1/32", "1/16", "1/8" }, 1, [idx] (GP& p, float x) { static const int m[] = { 2, 4, 7 }; p.swingGrid = m[std::clamp (idx (x), 0, 2)]; });
        fl ("declick", "De-click", 0.0f, 20.0f, 3.0f, 0, "ms", [] (GP& p, float x) { p.declickMs = x; });
        ch ("seqOn", "Sequence", offOn(), 1, [idx] (GP& p, float x) { p.seqOn = idx (x) == 1; });

        // ---- three effect buses
        const auto divs = divisionNames();
        for (int b = 0; b < 3; ++b) {
            const juce::String P = busPrefix (b), N = juce::String (busName (b)) + " ";
            auto bp = [b] (GP& p) -> ss::BusParams& { return p.bus[(size_t) b]; };
            for (int f = 0; f < ss::kNumFx; ++f)
                ch (fxOnId (b, f), N + ss::fxName ((ss::FxType) f), offOn(), 0,
                    [bp, f, idx] (GP& p, float x) { bp (p).on[(size_t) f] = idx (x) == 1; }, "fxOn");
            // delay
            ch (P + "dlyTime", N + "Delay Time", divs, 8, [bp, idx] (GP& p, float x) { bp (p).delay.div = idx (x); }, "dlyTime");
            fl (P + "dlyFb", N + "Delay Feedback", 0, 95, 40, 0, "%", [bp] (GP& p, float x) { bp (p).delay.feedback = x / 100; }, "dlyFb");
            fl (P + "dlyTone", N + "Delay Tone", 0, 100, 70, 0, "%", [bp] (GP& p, float x) { bp (p).delay.tone = x / 100; }, "dlyTone");
            fl (P + "dlyWidth", N + "Delay Width", 0, 100, 100, 0, "%", [bp] (GP& p, float x) { bp (p).delay.width = x / 100; }, "dlyWidth");
            ch (P + "dlyPing", N + "Delay Ping-Pong", offOn(), 1, [bp, idx] (GP& p, float x) { bp (p).delay.pingpong = idx (x) == 1; }, "dlyPing");
            fl (P + "dlyMix", N + "Delay Mix", 0, 100, 30, 0, "%", [bp] (GP& p, float x) { bp (p).delay.mix = x / 100; }, "dlyMix");
            // reverb
            fl (P + "rvbSize", N + "Reverb Size", 0, 100, 60, 0, "%", [bp] (GP& p, float x) { bp (p).reverb.size = x / 100; }, "rvbSize");
            fl (P + "rvbDecay", N + "Reverb Decay", 0.2f, 12.0f, 2.5f, 2.0f, "s", [bp] (GP& p, float x) { bp (p).reverb.decay = x; }, "rvbDecay");
            fl (P + "rvbDamp", N + "Reverb Damp", 0, 100, 50, 0, "%", [bp] (GP& p, float x) { bp (p).reverb.damp = x / 100; }, "rvbDamp");
            fl (P + "rvbPre", N + "Reverb Pre-delay", 0, 200, 10, 0, "ms", [bp] (GP& p, float x) { bp (p).reverb.predelayMs = x; }, "rvbPre");
            fl (P + "rvbWidth", N + "Reverb Width", 0, 100, 100, 0, "%", [bp] (GP& p, float x) { bp (p).reverb.width = x / 100; }, "rvbWidth");
            fl (P + "rvbMix", N + "Reverb Mix", 0, 100, 25, 0, "%", [bp] (GP& p, float x) { bp (p).reverb.mix = x / 100; }, "rvbMix");
            // dynamics
            ch (P + "dynMode", N + "Dynamics Mode", { "Compressor", "OTT" }, 1, [bp, idx] (GP& p, float x) { bp (p).dyn.mode = idx (x); }, "dynMode");
            fl (P + "dynAmt", N + "Dynamics Amount", 0, 100, 50, 0, "%", [bp] (GP& p, float x) { bp (p).dyn.amount = x / 100; }, "dynAmt");
            fl (P + "dynAtk", N + "Dynamics Attack", 0.1f, 100.0f, 5.0f, 8.0f, "ms", [bp] (GP& p, float x) { bp (p).dyn.attackMs = x; }, "dynAtk");
            fl (P + "dynRel", N + "Dynamics Release", 10.0f, 1000.0f, 120.0f, 120.0f, "ms", [bp] (GP& p, float x) { bp (p).dyn.releaseMs = x; }, "dynRel");
            fl (P + "dynOut", N + "Dynamics Output", -24, 24, 0, 0, "dB", [bp] (GP& p, float x) { bp (p).dyn.outDb = x; }, "dynOut");
            fl (P + "dynMix", N + "Dynamics Mix", 0, 100, 100, 0, "%", [bp] (GP& p, float x) { bp (p).dyn.mix = x / 100; }, "dynMix");
            // distortion
            ch (P + "distType", N + "Distortion Type", { "Soft", "Hard", "Fold", "Crush", "Rectify" }, 0, [bp, idx] (GP& p, float x) { bp (p).dist.type = idx (x); }, "distType");
            fl (P + "distDrive", N + "Distortion Drive", 0, 36, 12, 0, "dB", [bp] (GP& p, float x) { bp (p).dist.driveDb = x; }, "distDrive");
            fl (P + "distTone", N + "Distortion Tone", 0, 100, 70, 0, "%", [bp] (GP& p, float x) { bp (p).dist.tone = x / 100; }, "distTone");
            fl (P + "distOut", N + "Distortion Output", -24, 12, 0, 0, "dB", [bp] (GP& p, float x) { bp (p).dist.outDb = x; }, "distOut");
            fl (P + "distMix", N + "Distortion Mix", 0, 100, 100, 0, "%", [bp] (GP& p, float x) { bp (p).dist.mix = x / 100; }, "distMix");
            // filter
            ch (P + "filtType", N + "Filter Type", { "Low Pass", "High Pass", "Band Pass", "Notch" }, 0, [bp, idx] (GP& p, float x) { bp (p).filt.type = idx (x); }, "filtType");
            fl (P + "filtCut", N + "Filter Cutoff", 20.0f, 20000.0f, 2500.0f, 1000.0f, "Hz",
                [bp] (GP& p, float x) { bp (p).filt.cutoff = std::log2 (std::max (20.0f, x) / 20.0f) / 10.0f; }, "filtCut");
            fl (P + "filtRes", N + "Filter Resonance", 0, 100, 20, 0, "%", [bp] (GP& p, float x) { bp (p).filt.reso = x / 100; }, "filtRes");
            fl (P + "filtDrive", N + "Filter Drive", 0, 100, 0, 0, "%", [bp] (GP& p, float x) { bp (p).filt.drive = x / 100; }, "filtDrive");
            ch (P + "filtLfoRate", N + "Filter LFO Rate", divs, 10, [bp, idx] (GP& p, float x) { bp (p).filt.lfoDiv = idx (x); }, "filtLfoRate");
            fl (P + "filtLfoDepth", N + "Filter LFO Depth", 0, 100, 0, 0, "%", [bp] (GP& p, float x) { bp (p).filt.lfoDepth = x / 100; }, "filtLfoDepth");
            // glitch
            ch (P + "glDiv", N + "Glitch Rate", divs, 4, [bp, idx] (GP& p, float x) { bp (p).glitch.div = idx (x); }, "glDiv");
            fl (P + "glChance", N + "Glitch Chance", 0, 100, 35, 0, "%", [bp] (GP& p, float x) { bp (p).glitch.chance = x / 100; }, "glChance");
            ch (P + "glLen", N + "Glitch Length", { "1 step", "2 steps", "4 steps", "8 steps" }, 1,
                [bp, idx] (GP& p, float x) { static const int m[] = { 1, 2, 4, 8 }; bp (p).glitch.lengthSteps = m[std::clamp (idx (x), 0, 3)]; }, "glLen");
            fl (P + "glRev", N + "Glitch Reverse", 0, 100, 20, 0, "%", [bp] (GP& p, float x) { bp (p).glitch.reverse = x / 100; }, "glRev");
            fl (P + "glTape", N + "Glitch Tape Stop", 0, 100, 15, 0, "%", [bp] (GP& p, float x) { bp (p).glitch.tapestop = x / 100; }, "glTape");
            fl (P + "glMix", N + "Glitch Mix", 0, 100, 100, 0, "%", [bp] (GP& p, float x) { bp (p).glitch.mix = x / 100; }, "glMix");
            // grains
            fl (P + "grSize", N + "Grains Size", 10, 500, 80, 80, "ms", [bp] (GP& p, float x) { bp (p).grains.sizeMs = x; }, "grSize");
            fl (P + "grDensity", N + "Grains Density", 0, 100, 50, 0, "%", [bp] (GP& p, float x) { bp (p).grains.density = x / 100; }, "grDensity");
            fl (P + "grSpray", N + "Grains Spray", 0, 100, 30, 0, "%", [bp] (GP& p, float x) { bp (p).grains.spray = x / 100; }, "grSpray");
            in (P + "grPitch", N + "Grains Pitch", -24, 24, 0, "st", [bp] (GP& p, float x) { bp (p).grains.pitch = x; }, "grPitch");
            fl (P + "grRand", N + "Grains Pitch Random", 0, 100, 0, 0, "%", [bp] (GP& p, float x) { bp (p).grains.pitchRand = x / 100; }, "grRand");
            ch (P + "grFreeze", N + "Grains Freeze", offOn(), 0, [bp, idx] (GP& p, float x) { bp (p).grains.freeze = idx (x) == 1; }, "grFreeze");
            fl (P + "grMix", N + "Grains Mix", 0, 100, 40, 0, "%", [bp] (GP& p, float x) { bp (p).grains.mix = x / 100; }, "grMix");
            // shaper
            ch (P + "shShape", N + "Shaper Shape", { "Gate", "Duck", "Saw Down", "Saw Up", "Double", "Stairs" }, 0, [bp, idx] (GP& p, float x) { bp (p).shaper.shape = idx (x); }, "shShape");
            ch (P + "shRate", N + "Shaper Rate", divs, 7, [bp, idx] (GP& p, float x) { bp (p).shaper.div = idx (x); }, "shRate");
            fl (P + "shDepth", N + "Shaper Depth", 0, 100, 80, 0, "%", [bp] (GP& p, float x) { bp (p).shaper.depth = x / 100; }, "shDepth");
            fl (P + "shSmooth", N + "Shaper Smooth", 0.2f, 50.0f, 4.0f, 6.0f, "ms", [bp] (GP& p, float x) { bp (p).shaper.smoothMs = x; }, "shSmooth");
        }
        return v;
    }();
    return table;
}

inline const ParamDef* findParam (const juce::String& id)
{
    for (auto& p : paramTable()) if (p.id == id) return &p;
    return nullptr;
}

} // namespace slcr
