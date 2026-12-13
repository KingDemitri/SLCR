# SLCR

A loop-slicing sampler instrument (VST3 for Windows, VST3 + AU for macOS).

Load up to 8 loops, slice them (Transient, RMS, Fixed, Grid, One Shot, Drum), and play the slices
back as a tempo-synced sequence or from MIDI keys. Each step has its own pitch, repeat, gate, gain,
reverse and bus. Bus 1 and Bus 2 feed the Master chain; each chain can hold Delay, Reverb, Dynamics,
Distortion, Filter, Glitch, Grains and Shaper. Turn on the **?** button for a plain-words tip on every control.

## Install

Download the `SLCR-Windows-VST3` artifact from the latest successful Actions run, unzip it, and copy
`SLCR.vst3` to `C:\Program Files\Common Files\VST3\` (close FL Studio first if you're replacing an older build).

## Using it in FL Studio

- Add SLCR as an instrument on a channel. Drag loops onto the window, or use **Load** / **Library**
  (the library reads `Documents/SLCR/Samples`).
- The sequence plays whenever FL's transport is playing, or with SLCR's own play button.
- MIDI notes C3 to B6 (FL naming) play one slice per key.
- **Drag to FL** renders one pass of the pattern, effects included, as a WAV you can drop on the playlist.

## Building

```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target SLCR_VST3
```

Tests: configure with `-DSLCR_BUILD_TESTS=ON`, build `SLCRTest`, and run it (under `xvfb-run` on Linux).
`SLCR_QUICK=1` skips the long preset sweep and click storm.
