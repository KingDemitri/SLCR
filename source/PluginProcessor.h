#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "Params.h"

// options that apply to every instance (the logo menu), kept in Documents/SLCR/settings.xml
namespace SLCRSettings {
juce::File folder();
juce::File samplesFolder();
juce::File presetsFolder();
bool helpTips();
void setHelpTips (bool);
float defaultScale();
void setDefaultScale (float);
}

class SLCRProcessor : public juce::AudioProcessor
{
public:
    SLCRProcessor();
    ~SLCRProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "SLCR"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return tailSec.load(); }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

    // ------------------------------------------------------------------ model (message thread)
    struct LoadedSample { std::shared_ptr<ss::Sample> s; juce::MemoryBlock flac; bool isWav = false; }; // audio kept for saving
    int numSamples() const { return (int) samples.size(); }
    const ss::Sample* sample (int i) const { return i >= 0 && i < numSamples() ? samples[(size_t) i].s.get() : nullptr; }
    juce::String loadSample (const juce::File&);   // returns an error message, empty on success
    bool loadSampleFromBuffer (const juce::AudioBuffer<float>&, double sr, const juce::String& name, double bpm);
    void removeSample (int i);
    void setSampleLive (int i, float pitch, float gainDb, double bpm, bool stretch, bool mute, bool solo, bool undoable = true);
    void setSliceSettings (int i, const ss::SliceSettings&);
    void auditionSample (int i);
    int selectedSample = 0;

    const ss::SeqState& seq() const { return seqState; }
    const ss::Content* content() const { return contentPtr.get(); }
    int numSlices() const { return contentPtr ? (int) contentPtr->slices.size() : 0; }
    int selectedEvent = -1;

    // sequence edits (each one is undoable)
    void applyRhythm (int rhythmIndex);
    void applySliceStyle (ss::SliceStyle style, int variant);
    void randomizeAll();
    void shuffleSamples();
    void shuffleSlices();
    void clearSequence();
    void setBars (int bars);
    void setDensity (float d) { density = juce::jlimit (0.0f, 1.0f, d); }
    float getDensity() const { return density; }
    int currentRhythm() const { return rhythmIndex; }
    void setEvent (int i, const ss::Event& e, bool undoable = true);
    int addEvent (int tick, int slice);
    void deleteEvent (int i);
    int duplicateEvent (int i);
    void beginGesture() { pushUndo(); } // call on mouse down before a drag that edits live
    void randomizeKeys();
    void setKey (int key, int slice);
    void resetKeys();
    void playKey (int key, bool on); // keyboard page audition

    // effects chain order per bus (non-parameter)
    std::array<int, ss::kNumFx> fxOrder (int bus) const;
    void setFxOrder (int bus, const std::array<int, ss::kNumFx>&);
    void setParam (const juce::String& id, float plainValue);
    float getParam (const juce::String& id) const;

    // undo / redo
    void undo();
    void redo();
    bool canUndo() const { return ! undoStack.empty(); }
    bool canRedo() const { return ! redoStack.empty(); }

    // presets
    struct FactoryPreset { juce::String category, name; std::function<void (SLCRProcessor&)> apply; };
    static const std::vector<FactoryPreset>& factoryPresets();
    void applyFactoryPreset (int i);
    bool saveUserPreset (const juce::String& name);
    bool loadUserPreset (const juce::File&);
    juce::String presetName;

    // drag-to-DAW: render one pass of the pattern (with effects) to a WAV
    juce::File renderPatternToFile();

    // preview transport + what the editor shows
    std::atomic<bool> previewPlaying { false };
    std::atomic<double> uiPpq { 0.0 }, uiBpm { 120.0 };
    std::atomic<bool> uiPlaying { false };
    int playingEvent() const { return engine.playingEvent(); }
    std::atomic<int> stateVersion { 0 };
    std::atomic<float> editorScale { 1.0f };
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);

    // for tests
    ss::Engine& engineForTests() { return engine; }

private:
    void rebuildContent();               // after loading/removing/re-slicing
    void pushSeq();                      // copy the sequence to the engine
    void clampEventsToSlices();
    ss::GlobalParams snapshotParams() const;
    juce::ValueTree modelToTree() const;
    void treeToModel (const juce::ValueTree&);
    static double guessBpm (const juce::String& name, double lengthSec);
    void bump() { ++stateVersion; }

    struct Snap {
        ss::SeqState seq;
        std::vector<ss::Sample> meta; // settings only (audio vectors left empty)
    };
    Snap makeSnap() const;
    void restoreSnap (const Snap&);
    void pushUndo();

    ss::Engine engine;
    std::vector<const ParamDef*> defs;
    std::vector<std::atomic<float>*> raw;
    std::vector<LoadedSample> samples;
    std::shared_ptr<ss::Content> contentPtr;
    ss::SeqState seqState;
    std::array<std::array<std::atomic<int>, ss::kNumFx>, 3> order;
    std::vector<Snap> undoStack, redoStack;
    float density = 0.5f;
    int rhythmIndex = 3;
    juce::uint32 seedCounter = 1;

    juce::CriticalSection stateLock;     // model vs. get/setStateInformation (which hosts call from any thread)
    juce::AudioFormatManager formats;

    // audio thread
    double sr = 44100.0;
    double freePpq = 0.0;
    std::vector<ss::MidiNote> midiScratch;
    juce::AbstractFifo uiNoteFifo { 64 };
    std::array<ss::MidiNote, 64> uiNotes {};
    std::atomic<double> tailSec { 1.0 };
    bool wasHostPlaying = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SLCRProcessor)
};
