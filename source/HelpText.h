#pragma once
// Plain-words hover help for every control. Parameters are looked up by their help key
// (effect parameters share one entry across Master / Bus 1 / Bus 2); other controls use "ui." keys.
#include <juce_core/juce_core.h>
#include "Params.h"

namespace slcrhelp {

inline const std::map<juce::String, juce::String>& table()
{
    static const std::map<juce::String, juce::String> t = {
        // global
        { "pitch", "Transposes every slice, in semitones. Stacks with each loop's own pitch and each step's pitch." },
        { "outGain", "Final volume of the plugin." },
        { "presetLevel", "Level trim stored with the preset, so presets come out at a similar loudness. Output is your own volume on top." },
        { "swing", "Pushes every other step later for a shuffled groove. 0% is straight." },
        { "swingGrid", "Which note length the swing works on. 1/16 swings the in-between 16ths." },
        { "declick", "Short fade at the start and end of every slice so cuts don't click. Turn it down for snappier, harder cuts." },
        { "seqOn", "Turns the sequence on or off. With it off, slices only play from MIDI keys." },
        // fx
        { "fxOn", "Turns this effect on for this bus. On means it's in the chain shown on the Effects page." },
        { "dlyTime", "Delay time, locked to your project tempo. D = dotted, T = triplet." },
        { "dlyFb", "How many times the echo repeats. High values ring out for a long time." },
        { "dlyTone", "Darkens the echoes. Lower = each repeat gets duller." },
        { "dlyWidth", "Stereo spread of the echoes." },
        { "dlyPing", "Echoes bounce left and right." },
        { "dlyMix", "How loud the echoes are against the dry sound." },
        { "rvbSize", "Size of the room. Bigger = longer gaps between reflections." },
        { "rvbDecay", "How long the reverb tail rings, in seconds." },
        { "rvbDamp", "Darkens the tail. Higher = less high end in the reverb." },
        { "rvbPre", "Gap before the reverb starts, so the hit stays clear." },
        { "rvbWidth", "Stereo spread of the reverb." },
        { "rvbMix", "How loud the reverb is against the dry sound." },
        { "dynMode", "Compressor evens out the level. OTT squashes three bands up and down for a dense, crackly sound." },
        { "dynAmt", "How hard it squashes." },
        { "dynAtk", "How fast it grabs a hit. Slower lets the attack through." },
        { "dynRel", "How fast it lets go after a hit." },
        { "dynOut", "Volume after the compressor." },
        { "dynMix", "Blend of squashed and untouched sound." },
        { "distType", "Soft = warm, Hard = clipped, Fold = metallic, Crush = lo-fi steps, Rectify = gritty and buzzy." },
        { "distDrive", "How hard it's pushed into the distortion." },
        { "distTone", "Cuts harsh highs after the distortion. Lower = darker." },
        { "distOut", "Volume after the distortion." },
        { "distMix", "Blend of distorted and clean sound." },
        { "filtType", "Low Pass keeps the lows, High Pass keeps the highs, Band Pass keeps a middle band, Notch cuts one." },
        { "filtCut", "Where the filter cuts." },
        { "filtRes", "Boosts right at the cutoff for a whistling, resonant edge." },
        { "filtDrive", "Pushes the signal into the filter for some grit." },
        { "filtLfoRate", "Speed of the automatic filter sweep, locked to tempo." },
        { "filtLfoDepth", "How far the automatic sweep moves the cutoff. 0 = no sweep." },
        { "glDiv", "Grid the glitch works on. Each step it may grab what just played and repeat it." },
        { "glChance", "How often a glitch kicks in on each step." },
        { "glLen", "How many steps a glitch lasts once it starts." },
        { "glRev", "Chance a glitch plays backwards." },
        { "glTape", "Chance a glitch slows to a stop, like a tape machine." },
        { "glMix", "How loud the glitches are against the normal sound." },
        { "grSize", "Length of each grain. Short = buzzy, long = smeared." },
        { "grDensity", "How many grains play at once." },
        { "grSpray", "How far back in time grains are picked from. Higher = more smeared." },
        { "grPitch", "Pitch of the grains, in semitones." },
        { "grRand", "Random pitch per grain, for a shimmering cloud." },
        { "grFreeze", "Holds the current sound so grains keep playing it." },
        { "grMix", "How loud the grain cloud is against the dry sound." },
        { "shShape", "Volume pattern: Gate chops, Duck pumps like sidechain, Saws fade in or out, Stairs steps down." },
        { "shRate", "How long one cycle of the volume pattern lasts, locked to tempo." },
        { "shDepth", "How deep the volume pattern cuts." },
        { "shSmooth", "Softens the edges of the volume pattern. Low = clicky chops, high = smooth." },
        // ui
        { "ui.load", "Load an audio loop (WAV, AIFF, FLAC, MP3, OGG). You can also drag files onto the plugin. Up to 8 loops." },
        { "ui.library", "Pick a loop from your SLCR sample folder (Documents/SLCR/Samples)." },
        { "ui.play", "Plays the sequence without starting FL. It also follows FL's play button." },
        { "ui.randomize", "New rhythm, new slices and a few random tweaks. Locked steps stay as they are." },
        { "ui.shuffleSamples", "Keeps the rhythm and moves steps onto slices from your other loops." },
        { "ui.shuffleSlices", "Keeps the rhythm and every step's settings, and picks new slices." },
        { "ui.undo", "Undo the last change to the sequence or slicing (Ctrl+Z)." },
        { "ui.redo", "Redo (Ctrl+Shift+Z or Ctrl+Y)." },
        { "ui.drag", "Drag this into the FL playlist or a channel to drop the sequence in as audio. Renders one pass of the pattern at the project tempo, effects included." },
        { "ui.preset", "Presets: rhythm, slice pattern, swing and effects. Your loops stay loaded." },
        { "ui.savePreset", "Save the current sequence and effects as a preset." },
        { "ui.help", "Turns these hover tips on and off." },
        { "ui.logo", "Settings: default window size and hover help." },
        { "ui.samplePitch", "Transposes this loop only." },
        { "ui.sampleGain", "Volume of this loop only." },
        { "ui.sampleTempo", "This loop's own tempo. SLCR reads it from the file name when it can; fix it here if it's wrong." },
        { "ui.half", "Halves the loop tempo (if it was read as double)." },
        { "ui.double", "Doubles the loop tempo (if it was read as half)." },
        { "ui.stretch", "On: slices follow the project tempo and keep their pitch. Off: they speed up and pitch up together, like a classic sampler." },
        { "ui.solo", "Hear only this loop's slices." },
        { "ui.mute", "Silence this loop's slices." },
        { "ui.remove", "Remove this loop. Steps that used it move to the other loops." },
        { "ui.audition", "Play the whole loop once." },
        { "ui.sliceMode", "How the loop is cut: Transient at hits, RMS at loudness jumps, Fixed into equal parts, Grid on the beat, One Shot as a single slice, Drum at hits sorted into kick, snare and hat." },
        { "ui.sensitivity", "More = more slices. In Fixed it sets the slice count, in Grid the note length." },
        { "ui.minGap", "Shortest allowed slice. Stops tiny slices in busy material." },
        { "ui.range", "Only slice this part of the loop (start and end, in seconds)." },
        { "ui.apply", "Re-slice the loop with these settings." },
        { "ui.patterns", "Pick a rhythm (when steps play) or a slice pattern (which slice each step plays)." },
        { "ui.hits", "How busy the rhythm is. Left removes hits, right fills in more." },
        { "ui.bars", "Length of the sequence." },
        { "ui.prevNext", "Step through the rhythm presets." },
        { "ui.rndClear", "Randomize parts of the sequence, or clear it." },
        { "ui.lane", "The sequence. Click a step to edit it, drag to move it, drag its right edge to change its length, double-click empty space to add one, right-click for more." },
        { "ui.bus1", "Send this step through Bus 1's effects." },
        { "ui.bus2", "Send this step through Bus 2's effects." },
        { "ui.stepPitch", "Pitch of this step, in semitones." },
        { "ui.repeat", "Repeats the slice inside the step: x2 = two quick hits, x4 = a roll." },
        { "ui.gate", "How much of the step the slice plays before cutting off." },
        { "ui.stepGain", "Volume of this step." },
        { "ui.reverse", "Play this step backwards." },
        { "ui.lock", "Locked steps are kept when you randomize." },
        { "ui.slicePick", "Which slice this step plays." },
        { "ui.stepShuffle", "Random slice for this step." },
        { "ui.duplicate", "Copy this step right after itself." },
        { "ui.delete", "Delete this step." },
        { "ui.keys", "Each key plays one slice. Click a key to hear it. In FL, notes C3 to B6 play these keys." },
        { "ui.keysRandom", "Give every key a random slice." },
        { "ui.keysReset", "Put the slices back in order: first slice on the lowest key." },
        { "ui.busSelect", "Which effect chain you're editing. Steps go to Bus 1 or Bus 2 (or neither); both buses then feed the Master chain." },
        { "ui.addFx", "Add this effect to the chain." },
        { "ui.fxMove", "Move this effect earlier or later in the chain." },
        { "ui.fxRemove", "Remove this effect from the chain." },
        { "ui.fxClear", "Remove every effect on this bus." },
        { "ui.wheel", "Every slice, around the circle. Lit dots are playing; lines trace the last few slices played." },
    };
    return t;
}

inline juce::String helpFor (const juce::String& idOrKey)
{
    const auto& t = table();
    if (auto it = t.find (idOrKey); it != t.end()) return it->second;
    if (auto* p = slcr::findParam (idOrKey)) {
        if (auto it2 = t.find (p->helpKey); it2 != t.end()) return it2->second;
    }
    return {};
}

} // namespace slcrhelp
