#pragma once
// Portable sample + slice data. No JUCE dependency.
#include <vector>
#include <string>
#include <cmath>
#include <algorithm>
#include <memory>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace ss {

struct Slice {
    int start = 0;      // sample frame (inclusive)
    int end = 0;        // sample frame (exclusive)
    int sampleIndex = 0;// which loaded sample this slice belongs to
    int drumClass = -1; // Drum mode: 0 kick, 1 snare/clap, 2 hat/top, -1 none
    int length() const { return end - start; }
};

enum class SliceMode { Transient = 0, RMS, Fixed, Grid, OneShot, Drum, NumModes };

inline const char* sliceModeName (SliceMode m) {
    switch (m) {
        case SliceMode::Transient: return "Transient";
        case SliceMode::RMS:       return "RMS";
        case SliceMode::Fixed:     return "Fixed";
        case SliceMode::Grid:      return "Grid";
        case SliceMode::OneShot:   return "One Shot";
        case SliceMode::Drum:      return "Drum";
        case SliceMode::NumModes:  break;
    }
    return "?";
}

struct SliceSettings {
    SliceMode mode = SliceMode::Transient;
    float sensitivity = 0.5f;   // 0..1; meaning depends on mode
    float minGapMs = 0.0f;      // 0 = off
    double rangeStartSec = 0.0; // slice only inside this range
    double rangeEndSec = -1.0;  // <0 = to end
    float declickMs = 3.0f;     // fade in/out on every slice
};

struct Sample {
    std::string name;
    std::vector<float> L, R;    // equal length
    double sampleRate = 44100.0;
    double bpm = 120.0;         // loop's own tempo (detected or typed)
    float pitchSemis = 0.0f;    // per-sample transpose
    float gainDb = 0.0f;
    bool timestretch = true;    // follow host tempo without changing pitch
    bool muted = false;
    bool solo = false;
    SliceSettings sliceSettings;
    std::vector<Slice> slices;

    int numFrames() const { return (int) L.size(); }
    double lengthSec() const { return numFrames() / sampleRate; }
};

using SamplePtr = std::shared_ptr<const Sample>;

} // namespace ss
