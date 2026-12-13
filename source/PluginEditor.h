#pragma once
#include "PluginProcessor.h"
#include "HelpText.h"

// ============================================================ look
namespace pal {
const juce::Colour bg { 0xff0d0f14 }, panel { 0xff151922 }, panelHi { 0xff1c212c }, border { 0xff2a3140 },
    text { 0xffe8ecf2 }, dim { 0xff8a93a5 }, accent { 0xff35e0c2 }, accent2 { 0xffff8a3d }, track { 0xff262c39 };
// a colour per loop (slices of loop i use hue i, brightening across the loop)
inline juce::Colour loopColour (int i)
{
    static const juce::Colour c[] = { juce::Colour (0xff35e0c2), juce::Colour (0xffff8a3d), juce::Colour (0xffb38cff), juce::Colour (0xfff5d547),
                                      juce::Colour (0xff4fa8ff), juce::Colour (0xffff5c7a), juce::Colour (0xff8be36b), juce::Colour (0xffe8ecf2) };
    return c[((i % 8) + 8) % 8];
}
inline juce::Font font (float h, bool bold = false) { return juce::Font (juce::FontOptions (h, bold ? juce::Font::bold : juce::Font::plain)); }
}

class SLook : public juce::LookAndFeel_V4
{
public:
    SLook();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float minPos, float maxPos, juce::Slider::SliderStyle, juce::Slider&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override { return pal::font (14.0f); }
    juce::Font getPopupMenuFont() override { return pal::font (15.0f); }
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return pal::font (14.0f, true); }
    juce::Font getLabelFont (juce::Label& l) override { return l.getFont(); }
};

// ============================================================ parameter-bound controls
class Knob : public juce::Component
{
public:
    Knob (juce::AudioProcessorValueTreeState&, const juce::String& id, const juce::String& label, bool bipolar = false);
    void resized() override;
    juce::Slider slider;
    juce::Label name;
private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
};

class ChoiceBox : public juce::Component
{
public:
    ChoiceBox (juce::AudioProcessorValueTreeState&, const juce::String& id, const juce::String& label);
    void resized() override;
    juce::ComboBox box;
    juce::Label name;
private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> att;
};

// a labelled plain slider (not a parameter) for loop and step settings
class ValueSlider : public juce::Component
{
public:
    ValueSlider (const juce::String& label, double lo, double hi, double step, const juce::String& unit, const juce::String& helpKey, bool bipolar = false);
    void resized() override;
    juce::Slider slider;
    juce::Label name;
    std::function<void()> onDragStart, onChange, onDragEnd;
};

// ============================================================ shared views
class SLCREditor;

// waveform of the selected loop with its slice markers
class SampleView : public juce::Component
{
public:
    explicit SampleView (SLCRProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    void refresh() { peaks.clear(); repaint(); }
    void tick();
private:
    SLCRProcessor& proc;
    std::vector<std::pair<float, float>> peaks;
    int peaksFor = -1; const void* peaksSample = nullptr;
    int lastLit = -2;
};

// every slice as a dot on a ring; lit while playing, with a fading trail of the last few
class SliceWheel : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit SliceWheel (SLCRProcessor& p) : proc (p) { setTooltip (slcrhelp::helpFor ("ui.wheel")); }
    void paint (juce::Graphics&) override;
    void tick();
private:
    SLCRProcessor& proc;
    std::vector<int> trail; // recent slice indices
    int lastEvent = -1; double lastPpq = -1; float glow = 0;
};

// draws a slice's waveform into a rectangle (shared by lane, keyboard)
void drawSliceWave (juce::Graphics&, const ss::Content&, int slice, juce::Rectangle<float>, juce::Colour, bool reverse = false);
juce::Colour sliceColour (const ss::Content*, int slice);

// ============================================================ loops panel (top-left)
class SamplePanel : public juce::Component
{
public:
    explicit SamplePanel (SLCRProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void sync();          // pull values from the processor
    void tick() { view.tick(); }
    std::function<void()> onLoadRequest;
private:
    void pushLive (bool undoable);
    void pushSlicing();
    void selectLoop (int i);
    SLCRProcessor& proc;
    juce::OwnedArray<juce::TextButton> tabs;
    juce::TextButton addTab { "+" };
    SampleView view { proc };
    juce::TextButton audition { "Play loop" }, half { "/2" }, dbl { "x2" }, solo { "S" }, mute { "M" }, remove { "Remove" };
    juce::ToggleButton stretch { "Timestretch" };
    ValueSlider pitch { "Pitch", -24, 24, 1, "st", "ui.samplePitch", true }, gain { "Gain", -36, 12, 0.1, "dB", "ui.sampleGain", true },
                tempo { "Tempo", 40, 300, 0.01, "bpm", "ui.sampleTempo" };
    juce::OwnedArray<juce::TextButton> modeBtns;
    ValueSlider sens { "Sensitivity", 0, 100, 1, "%", "ui.sensitivity" };
    juce::ComboBox minGap;
    juce::Label minGapLbl, countLbl, title;
    ValueSlider rangeA { "Start", 0, 1, 0.001, "s", "ui.range" }, rangeB { "End", 0, 1, 0.001, "s", "ui.range" };
    juce::TextButton apply { "Apply" };
    bool auditioning = false;
    int syncedSample = -1;
};

// ============================================================ bottom pages
class LaneView : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit LaneView (SLCRProcessor&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    void tick();
    std::function<void()> onSelect;
private:
    int hit (juce::Point<float>, bool& onEdge) const;
    float tickToX (double t) const;
    double xToTick (float x) const;
    void showEventMenu (int i);
    void eventMenuResult (int i, int r);
    SLCRProcessor& proc;
    enum class Drag { None, Move, Length } drag = Drag::None;
    int dragIndex = -1, dragStartTick = 0, dragStartLen = 0; float dragX0 = 0; bool gestureOpen = false;
    double shownPpq = -1;
};

class StepEditor : public juce::Component
{
public:
    explicit StepEditor (SLCRProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void sync();
private:
    void push (bool undoable);
    void edit (std::function<void (ss::Event&)>);
    SLCRProcessor& proc;
    juce::ToggleButton bus1 { "Bus 1" }, bus2 { "Bus 2" }, reverse { "Reverse" }, lock { "Lock" };
    ValueSlider pitch { "Pitch", -24, 24, 1, "st", "ui.stepPitch", true }, gate { "Gate", 5, 100, 1, "%", "ui.gate" }, gain { "Gain", -36, 12, 0.1, "dB", "ui.stepGain", true };
    juce::ComboBox repeat;
    juce::Label repeatLbl, sliceLbl, info;
    juce::TextButton slicePrev { "<" }, sliceNext { ">" }, shuffle { "Random slice" }, duplicate { "Duplicate" }, del { "Delete" };
};

class SequencePage : public juce::Component
{
public:
    explicit SequencePage (SLCRProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void sync();
    void tick() { lane.tick(); }
    LaneView& getLane() { return lane; }
private:
    void showPatternMenu();
    void patternMenuResult (int r);
    void showRndMenu();
    void rndMenuResult (int r);
    SLCRProcessor& proc;
    juce::TextButton patterns { "Patterns" }, prev { "<" }, next { ">" }, randomize { "Randomize" }, rndClear { "Rnd / Clear" };
    ValueSlider hits { "Hits", 0, 100, 1, "%", "ui.hits" };
    juce::ComboBox bars;
    juce::Label barsLbl, rhythmLbl;
    Knob swing;
    ChoiceBox swingGrid;
    LaneView lane { proc };
    StepEditor step { proc };
};

class KeyboardPage : public juce::Component
{
public:
    explicit KeyboardPage (SLCRProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void tick() { repaint(); }
    juce::Rectangle<float> keyRect (int k) const;
    static bool isBlack (int k) { const int n = k % 12; return n == 1 || n == 3 || n == 6 || n == 8 || n == 10; }
private:
    int keyAt (juce::Point<float>) const;
    void showKeyMenu (int k);
    SLCRProcessor& proc;
    juce::TextButton rnd { "Randomize Slices" }, reset { "Reset" };
    juce::Label info;
    juce::Rectangle<int> keysArea;
    int downKey = -1;
};

class FxCard : public juce::Component
{
public:
    FxCard (SLCRProcessor&, int bus, int fx);
    void paint (juce::Graphics&) override;
    void resized() override;
    int preferredWidth() const;
    std::function<void (int fx, int dir)> onMove;
    std::function<void (int fx)> onRemove;
private:
    SLCRProcessor& proc;
    int bus, fx;
    juce::OwnedArray<juce::Component> controls;
    juce::TextButton left { "<" }, right { ">" }, close { "X" };
};

class EffectsPage : public juce::Component
{
public:
    explicit EffectsPage (SLCRProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void tick();
    void showBus (int b);
private:
    void rebuild();
    void moveFx (int fx, int dir);
    void removeFx (int fx);
    SLCRProcessor& proc;
    int bus = 0;
    juce::TextButton busBtn[3];
    juce::TextButton addBtn[ss::kNumFx];
    juce::TextButton clear { "Clear" };
    juce::Label addLbl, emptyLbl;
    juce::Viewport view;
    juce::Component strip;
    juce::OwnedArray<FxCard> cards;
    juce::String signature;
};

// ============================================================ top bar pieces
class DragTile : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit DragTile (SLCRProcessor& p) : proc (p) { setTooltip (slcrhelp::helpFor ("ui.drag")); setMouseCursor (juce::MouseCursor::DraggingHandCursor); }
    void paint (juce::Graphics&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
private:
    SLCRProcessor& proc;
    bool dragging = false;
};

class PlayButton : public juce::Button
{
public:
    PlayButton() : juce::Button ("Play") {}
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;
};

// ============================================================ editor
class SLCREditor : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    explicit SLCREditor (SLCRProcessor&);
    ~SLCREditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;
    static constexpr int W = 1320, H = 860;

    // for tests
    juce::Component& getContent() { return content; }
    void showPage (int p);
    int currentPage() const { return page; }
    juce::Button& pageButton (int i) { return pageBtn[i]; }

private:
    void timerCallback() override;
    void layout();
    void setHelp (bool on);
    void showLogoMenu();
    void logoMenuResult (int r);
    void showPresetMenu();
    void presetMenuResult (int r);
    void showLibraryMenu();
    void libraryMenuResult (int r);
    void openLoadDialog();
    void loadFiles (const juce::StringArray&);
    void askPresetName();
    void syncAll();
    void flashMessage (const juce::String&);

    SLCRProcessor& proc;
    SLook look;
    juce::Component content;
    std::unique_ptr<juce::TooltipWindow> tips;

    juce::TextButton logo { "SLCR" }, load { "Load" }, library { "Library" }, presetBtn { "Presets" }, savePreset { "Save" },
        undoBtn { "Undo" }, redoBtn { "Redo" }, randomize { "Randomize" }, shSamples { "Samples" }, shSlices { "Slices" }, help { "?" };
    PlayButton play;
    DragTile drag { proc };
    Knob pitch, out;
    SamplePanel samplePanel { proc };
    SliceWheel wheel { proc };
    juce::TextButton pageBtn[3];
    SequencePage seqPage { proc };
    KeyboardPage keyPage { proc };
    EffectsPage fxPage { proc };
    juce::Label message;
    int page = 0, seenVersion = -1, messageTicks = 0;
    bool sizeReady = false;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Array<juce::File> libraryFiles, userPresetFiles;
    std::unique_ptr<juce::AlertWindow> nameWindow;
};
