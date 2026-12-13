// Headless tests: drive the real processor and editor the way a host does.
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <thread>
#if JUCE_LINUX
#include <X11/Xlib.h>
#endif

using namespace juce;

static int failures = 0;
#define CHECK(cond, msg) do { if (! (cond)) { ++failures; std::cout << "FAIL: " << msg << "  (" #cond ")" << std::endl; } else std::cout << "ok: " << msg << std::endl; } while (0)

struct FakeHead : AudioPlayHead
{
    double bpm = 140.0, ppq = 0.0; bool playing = true;
    Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p; p.setBpm (bpm); p.setPpqPosition (ppq); p.setIsPlaying (playing);
        p.setTimeSignature (TimeSignature { 4, 4 });
        return p;
    }
};

// ---- original test material, synthesized here (no audio files in the repo)
static AudioBuffer<float> makeBreak (double sr, double bpm)
{
    const double beat = 60.0 / bpm, s16 = beat / 4;
    const int n = (int) (8 * beat * sr);
    AudioBuffer<float> b (2, n); b.clear();
    Random r (3);
    auto add = [&] (int step, int kind) {
        const int start = (int) (step * s16 * sr);
        for (int i = 0; i < (int) (0.3 * sr) && start + i < n; ++i) {
            const double t = i / sr;
            float v = 0;
            if (kind == 0) { const double f = 50 + 110 * std::exp (-t / 0.03); v = (float) (std::sin (2 * MathConstants<double>::pi * f * t) * std::exp (-t / 0.2)); }
            else if (kind == 1) v = (float) ((r.nextFloat() * 2 - 1) * std::exp (-t / 0.1) * 0.7 + std::sin (2 * MathConstants<double>::pi * 190 * t) * std::exp (-t / 0.05) * 0.5);
            else v = (float) ((r.nextFloat() * 2 - 1) * std::exp (-t / 0.02) * 0.3);
            b.addSample (0, start + i, v * 0.6f); b.addSample (1, start + i, v * 0.6f);
        }
    };
    for (int s : { 0, 3, 10, 16, 19, 26 }) add (s, 0);
    for (int s : { 4, 12, 20, 28, 30 }) add (s, 1);
    for (int s = 0; s < 32; s += 2) add (s, 2);
    return b;
}

static AudioBuffer<float> makeBass (double sr, double bpm)
{
    const double beat = 60.0 / bpm, s16 = beat / 4;
    const int n = (int) (8 * beat * sr);
    AudioBuffer<float> b (2, n); b.clear();
    const int notes[][3] = { { 0, 3, 29 }, { 4, 2, 41 }, { 6, 2, 36 }, { 8, 4, 32 }, { 12, 4, 29 }, { 16, 3, 34 }, { 20, 4, 39 }, { 24, 8, 24 } };
    for (auto& nt : notes) {
        const int start = (int) (nt[0] * s16 * sr), len = (int) (nt[1] * s16 * sr * 0.9);
        const double f = 440.0 * std::pow (2.0, (nt[2] - 69) / 12.0);
        double ph = 0, lp = 0;
        for (int i = 0; i < len && start + i < n; ++i) {
            ph += f / sr; if (ph >= 1) ph -= 1;
            const double saw = 2 * ph - 1;
            const double t = (double) i / sr;
            const double cut = 0.02 + 0.2 * std::exp (-t / 0.08);
            lp += cut * (saw - lp);
            const double env = std::min (1.0, t / 0.003) * std::min (1.0, (len - i) / (0.004 * sr));
            const float v = (float) (std::tanh (2.0 * lp + 0.4 * std::sin (2 * MathConstants<double>::pi * f * t)) * env * 0.6);
            b.setSample (0, start + i, v); b.setSample (1, start + i, v * 0.95f);
        }
    }
    return b;
}

struct RenderStats { double peak = 0, rms = 0, activeRms = 0; bool finite = true; double tailPeak = 0; };

static RenderStats render (SLCRProcessor& p, FakeHead& head, double seconds, double sr = 44100, int block = 512, std::vector<float>* capture = nullptr)
{
    RenderStats st;
    AudioBuffer<float> buf (2, block);
    MidiBuffer midi;
    const int total = (int) (seconds * sr);
    double sum = 0; long long cnt = 0;
    double aSum = 0; long long aCnt = 0; // RMS over the playing parts only (50 ms windows above -50 dBFS)
    double wSum = 0; int wCnt = 0; const int win = (int) (0.05 * sr);
    for (int pos = 0; pos < total; pos += block) {
        buf.clear();
        p.processBlock (buf, midi);
        head.ppq += block * head.bpm / 60.0 / sr;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < block; ++i) {
                const float v = buf.getSample (ch, i);
                if (! std::isfinite (v)) st.finite = false;
                st.peak = std::max (st.peak, (double) std::abs (v));
                sum += (double) v * v; ++cnt;
                if (capture != nullptr && ch == 0) capture->push_back (v);
                if (ch == 0) {
                    const float r2 = buf.getSample (1, i);
                    wSum += 0.5 * ((double) v * v + (double) r2 * r2);
                    if (++wCnt == win) { if (wSum / win > 1e-5) { aSum += wSum; aCnt += win; } wSum = 0; wCnt = 0; }
                }
            }
    }
    st.activeRms = std::sqrt (aSum / std::max (1LL, aCnt));
    st.rms = std::sqrt (sum / std::max (1LL, cnt));
    return st;
}

static std::unique_ptr<SLCRProcessor> makeLoaded (double sr = 44100)
{
    auto p = std::make_unique<SLCRProcessor>();
    p->setPlayConfigDetails (0, 2, sr, 512);
    p->prepareToPlay (sr, 512);
    p->loadSampleFromBuffer (makeBass (sr, 140), sr, "Test Bass 140", 140);
    p->loadSampleFromBuffer (makeBreak (sr, 140), sr, "Test Break 140", 140);
    return p;
}

static void pump (int ms)
{
    const auto end = juce::Time::getMillisecondCounter() + (uint32) ms;
    while (juce::Time::getMillisecondCounter() < end) MessageManager::getInstance()->runDispatchLoopUntil (10);
}

static void saveShot (Component& c, const File& f, float scale = 1.0f)
{
    auto img = c.createComponentSnapshot (c.getLocalBounds(), true, scale);
    f.deleteFile();
    FileOutputStream os (f);
    PNGImageFormat().writeImageToStream (img, os);
}

// ---------------------------------------------------------------------------------------------
static void testHelpCoverage()
{
    int missing = 0;
    for (auto& d : slcr::paramTable()) if (slcrhelp::helpFor (d.id).isEmpty()) { ++missing; std::cout << "  no help for " << d.id << std::endl; }
    CHECK (missing == 0, "every parameter has hover help (" + String ((int) slcr::paramTable().size()) + " parameters)");
}

static void testSlicing()
{
    auto p = makeLoaded();
    CHECK (p->numSamples() == 2, "two loops load");
    CHECK (p->numSlices() > 8, "loops are sliced (" + String (p->numSlices()) + " slices)");
    CHECK (! p->seq().pattern.events.empty(), "a starting sequence is made on first load");
    // every slice mode gives slices inside the loop
    for (int m = 0; m < (int) ss::SliceMode::NumModes; ++m) {
        auto st = p->sample (1)->sliceSettings; st.mode = (ss::SliceMode) m;
        p->setSliceSettings (1, st);
        bool ok = ! p->sample (1)->slices.empty();
        for (auto& s : p->sample (1)->slices) ok &= s.start >= 0 && s.end <= p->sample (1)->numFrames() && s.end > s.start;
        CHECK (ok, String ("slice mode ") + ss::sliceModeName ((ss::SliceMode) m) + " gives " + String ((int) p->sample (1)->slices.size()) + " valid slices");
    }
    for (auto& e : p->seq().pattern.events) if (e.slice >= p->numSlices()) { CHECK (false, "events point at real slices"); return; }
    CHECK (true, "events point at real slices after re-slicing");
}

static void testPresetsRender (const File& outDir)
{
    auto p = makeLoaded();
    FakeHead head; p->setPlayHead (&head);
    const auto& fp = SLCRProcessor::factoryPresets();
    double minRms = 1e9, maxRms = 0;
    bool allFinite = true, allSilentAfter = true, anySilent = false;
    for (int i = 0; i < (int) fp.size(); ++i) {
        p->applyFactoryPreset (i);
        head.playing = true; head.ppq = 0;
        const auto st = render (*p, head, 4 * 4 * 60.0 / head.bpm);
        allFinite &= st.finite;
        if (st.rms < 1e-4) { anySilent = true; std::cout << "  silent preset: " << fp[(size_t) i].name << std::endl; }
        minRms = std::min (minRms, st.activeRms); maxRms = std::max (maxRms, st.activeRms);
        if (st.peak > 4.0) std::cout << "  loud preset: " << fp[(size_t) i].name << " peak " << st.peak << std::endl;
        head.playing = false;
        render (*p, head, p->getTailLengthSeconds() + 0.5);
        const auto after = render (*p, head, 0.3);
        if (after.peak > 1e-3) { allSilentAfter = false; std::cout << "  rings on: " << fp[(size_t) i].name << " " << after.peak << std::endl; }
        std::cout << "  " << fp[(size_t) i].category << " / " << fp[(size_t) i].name << ": peak " << String (st.peak, 2) << ", rms " << String (Decibels::gainToDecibels (st.rms), 1) << " dB, while playing " << String (Decibels::gainToDecibels (st.activeRms), 1) << " dB" << std::endl;
    }
    CHECK (allFinite, "all factory presets render without NaN/inf");
    CHECK (! anySilent, "no factory preset is silent");
    CHECK (allSilentAfter, "every preset releases to silence after the transport stops");
    CHECK (Decibels::gainToDecibels (maxRms) - Decibels::gainToDecibels (minRms) < 4.0,
           "preset loudness while playing within 4 dB of each other (spread " + String (Decibels::gainToDecibels (maxRms) - Decibels::gainToDecibels (minRms), 1) + " dB)");
    p->setPlayHead (nullptr);
    (void) outDir;
}

static void testStateRoundTrip()
{
    auto a = makeLoaded();
    a->applyFactoryPreset (6);
    a->setParam ("swing", 33.0f);
    a->setParam ("m_fx3On", 1.0f);
    a->setFxOrder (0, { 3, 0, 1, 2, 4, 5, 6, 7 });
    auto st = a->sample (0)->sliceSettings; st.mode = ss::SliceMode::RMS; st.sensitivity = 0.4f;
    a->setSliceSettings (0, st);
    a->setSampleLive (0, 3.0f, -2.0f, 140.0, false, false, false);
    a->editorScale = 1.2f;
    MemoryBlock mb; a->getStateInformation (mb);
    auto b = std::make_unique<SLCRProcessor>();
    b->setPlayConfigDetails (0, 2, 44100, 512); b->prepareToPlay (44100, 512);
    b->setStateInformation (mb.getData(), (int) mb.getSize());
    CHECK (b->numSamples() == 2, "loops are saved inside the project");
    CHECK (b->numSlices() == a->numSlices(), "slices match after reload (" + String (b->numSlices()) + ")");
    CHECK (std::abs (b->getParam ("swing") - 33.0f) < 0.01f, "parameters survive save/reload");
    CHECK (b->fxOrder (0)[0] == 3, "effect order survives save/reload");
    CHECK (b->seq().pattern.events.size() == a->seq().pattern.events.size(), "sequence survives save/reload");
    bool same = true;
    for (size_t i = 0; i < a->seq().pattern.events.size() && i < b->seq().pattern.events.size(); ++i) {
        const auto& x = a->seq().pattern.events[i]; const auto& y = b->seq().pattern.events[i];
        same &= x.startTick == y.startTick && x.slice == y.slice && x.repeat == y.repeat && x.bus == y.bus && std::abs (x.gate - y.gate) < 1e-4f;
    }
    CHECK (same, "every step's settings survive save/reload");
    CHECK (b->sample (0)->sliceSettings.mode == ss::SliceMode::RMS && std::abs (b->sample (0)->pitchSemis - 3.0f) < 1e-4f && ! b->sample (0)->timestretch,
           "loop settings survive save/reload");
    CHECK (std::abs (b->editorScale.load() - 1.2f) < 1e-3f, "window size is saved with the project");
    // both render the same
    FakeHead h1, h2; a->setPlayHead (&h1); b->setPlayHead (&h2);
    std::vector<float> ca, cb;
    render (*a, h1, 2.0, 44100, 512, &ca); render (*b, h2, 2.0, 44100, 512, &cb);
    double d = 0, e = 0;
    for (size_t i = 0; i < std::min (ca.size(), cb.size()); ++i) { d += (ca[i] - cb[i]) * (ca[i] - cb[i]); e += ca[i] * ca[i]; }
    CHECK (e > 0 && 10 * std::log10 ((d + 1e-20) / e) < -60.0, "reloaded project sounds the same (diff " + String (10 * std::log10 ((d + 1e-20) / (e + 1e-20)), 1) + " dB)");
    a->setPlayHead (nullptr); b->setPlayHead (nullptr);
    // a user preset round trip
    CHECK (a->saveUserPreset ("SLCR Test Preset"), "user preset saves");
    auto f = SLCRSettings::presetsFolder().getChildFile ("SLCR Test Preset.slcrpreset");
    a->clearSequence();
    CHECK (a->loadUserPreset (f) && ! a->seq().pattern.events.empty(), "user preset loads back");
    f.deleteFile();
}

static void testInstantDestroy()
{
    auto src = makeLoaded();
    MemoryBlock mb; src->getStateInformation (mb);
    const double rates[] = { 44100, 48000, 88200, 96000, 22050 };
    for (int i = 0; i < 20; ++i) {
        auto p = std::make_unique<SLCRProcessor>();
        p->setPlayConfigDetails (0, 2, rates[i % 5], 256 << (i % 3));
        p->prepareToPlay (rates[i % 5], 256 << (i % 3));
        p->setStateInformation (mb.getData(), (int) mb.getSize());
        if (i % 2 == 0) { std::unique_ptr<AudioProcessorEditor> ed (p->createEditor()); }
    }
    pump (300);
    CHECK (true, "20 instances created, loaded and destroyed at once without a crash");
}

static void testUndoAndEdits()
{
    auto p = makeLoaded();
    const auto before = p->seq().pattern.events.size();
    p->clearSequence();
    CHECK (p->seq().pattern.events.empty(), "clear empties the sequence");
    p->undo();
    CHECK (p->seq().pattern.events.size() == before, "undo brings it back");
    p->redo();
    CHECK (p->seq().pattern.events.empty(), "redo clears it again");
    p->undo();
    const int i = p->addEvent (12, 0);
    CHECK (i >= 0, "a step can be added");
    const int j = p->duplicateEvent (i);
    CHECK (j != i, "a step can be duplicated");
    p->setBars (4);
    CHECK (p->seq().pattern.bars == 4 && ! p->seq().pattern.events.empty(), "length change to 4 bars keeps the steps");
    p->randomizeAll();
    CHECK (! p->seq().pattern.events.empty(), "randomize makes a sequence");
    p->removeSample (0);
    bool ok = p->numSamples() == 1;
    for (auto& e : p->seq().pattern.events) ok &= e.slice < p->numSlices();
    CHECK (ok, "removing a loop moves its steps onto the remaining loop");
}

static void testKeysAndDrag()
{
    auto p = makeLoaded();
    p->setParam ("seqOn", 0.0f);
    FakeHead head; head.playing = false; p->setPlayHead (&head);
    AudioBuffer<float> buf (2, 512);
    MidiBuffer midi; midi.addEvent (MidiMessage::noteOn (1, 40, (uint8) 100), 10);
    buf.clear(); p->processBlock (buf, midi);
    double pk = 0;
    for (int k = 0; k < 20; ++k) { MidiBuffer none; buf.clear(); p->processBlock (buf, none); pk = std::max (pk, (double) buf.getMagnitude (0, 512)); }
    CHECK (pk > 1e-3, "MIDI notes play slices (keyboard mode)");
    p->setParam ("seqOn", 1.0f);
    p->setPlayHead (nullptr);
    const auto f = p->renderPatternToFile();
    CHECK (f.existsAsFile(), "drag-to-DAW renders a WAV");
    if (auto r = std::unique_ptr<AudioFormatReader> (WavAudioFormat().createReaderFor (f.createInputStream().release(), true))) {
        const double expect = p->seq().pattern.bars * 4 * 60.0 / p->uiBpm.load();
        CHECK (std::abs (r->lengthInSamples / r->sampleRate - expect) < 0.01, "the WAV is exactly one pass of the pattern");
    }
    f.deleteFile();
}

// ---------------------------------------------------------------------------------------------
struct AudioThread : Thread
{
    SLCRProcessor& p; FakeHead head;
    AudioThread (SLCRProcessor& pp) : Thread ("audio"), p (pp) {}
    void run() override
    {
        AudioBuffer<float> buf (2, 256);
        while (! threadShouldExit()) {
            MidiBuffer m;
            if (Random::getSystemRandom().nextInt (40) == 0) m.addEvent (MidiMessage::noteOn (1, 36 + Random::getSystemRandom().nextInt (48), (uint8) 90), 0);
            buf.clear(); p.processBlock (buf, m);
            head.ppq += 256 * head.bpm / 60.0 / 44100.0;
            for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < 256; ++i) if (! std::isfinite (buf.getSample (ch, i))) bad = true;
            Thread::sleep (2);
        }
    }
    std::atomic<bool> bad { false };
};

static void testEditor (const File& outDir)
{
    auto p = makeLoaded();
    p->editorScale = 1.0f;
    std::unique_ptr<SLCREditor> ed (dynamic_cast<SLCREditor*> (p->createEditor()));
    CHECK (ed != nullptr && ed->getWidth() == SLCREditor::W && ed->getHeight() == SLCREditor::H, "editor opens at its saved size");
    // every visible control has a real size
    int zero = 0;
    std::function<void (Component&)> walk = [&] (Component& c) {
        for (auto* ch : c.getChildren()) { if (ch->isVisible() && (ch->getWidth() <= 0 || ch->getHeight() <= 0)) ++zero; walk (*ch); }
    };
    walk (ed->getContent());
    CHECK (zero == 0, "no visible control is 0x0 (" + String (zero) + ")");
    p->applyFactoryPreset (7);
    for (int pg = 0; pg < 3; ++pg) {
        ed->showPage (pg);
        if (pg == 2) { p->setParam ("m_fx0On", 1.0f); p->setParam ("m_fx2On", 1.0f); p->setParam ("m_fx4On", 1.0f); pump (200); }
        pump (100);
        saveShot (*ed, outDir.getChildFile ("editor_page" + String (pg) + ".png"));
    }
    ed->setSize (SLCREditor::W * 7 / 10, SLCREditor::H * 7 / 10);
    ed->showPage (0);
    pump (100);
    saveShot (*ed, outDir.getChildFile ("editor_70pct.png"));
    CHECK (std::abs (p->editorScale.load() - 0.7f) < 0.01f, "resizing stores the new scale");
    MemoryBlock mb; p->getStateInformation (mb);
    ed.reset();
    auto q = std::make_unique<SLCRProcessor>();
    q->setStateInformation (mb.getData(), (int) mb.getSize());
    std::unique_ptr<AudioProcessorEditor> ed2 (q->createEditor());
    CHECK (std::abs (ed2->getWidth() - SLCREditor::W * 0.7) < 2, "editor reopens at the saved smaller size");
}

static void testFuzzWithEditor()
{
    auto p = makeLoaded();
    std::unique_ptr<AudioProcessorEditor> ed (p->createEditor());
    AudioThread at (*p);
    at.startThread();
    std::atomic<bool> stop { false };
    std::thread automation ([&] {
        Random r (9);
        auto& params = p->getParameters();
        while (! stop) { params[r.nextInt (params.size())]->setValueNotifyingHost (r.nextFloat()); std::this_thread::sleep_for (std::chrono::microseconds (300)); }
    });
    for (int k = 0; k < 40; ++k) {
        pump (40);
        if (k % 5 == 0) p->randomizeAll();
        if (k % 7 == 0) { MemoryBlock mb; p->getStateInformation (mb); }
        if (k == 20) { auto st = p->sample (0)->sliceSettings; st.mode = ss::SliceMode::Fixed; p->setSliceSettings (0, st); }
    }
    stop = true; automation.join();
    at.stopThread (2000);
    CHECK (! at.bad.load(), "random automation from another thread with the editor open: no NaN/inf, no crash");
}

#if JUCE_LINUX
static Display* keepDisplay = nullptr;
#endif

static void testClickStorm (const File& outDir)
{
    auto p = makeLoaded();
    p->editorScale = 1.0f;
    std::unique_ptr<SLCREditor> ed (dynamic_cast<SLCREditor*> (p->createEditor()));
    ed->setOpaque (true);
    ed->addToDesktop (0);
    ed->setVisible (true);
    pump (300);
    auto* peer = ed->getPeer();
    if (peer == nullptr) { CHECK (false, "editor gets a window for the click storm"); return; }
    AudioThread at (*p);
    at.startThread();
    auto click = [&] (Point<float> pos, bool right = false, int dragDx = 0) {
        const auto mods = right ? ModifierKeys::rightButtonModifier : ModifierKeys::leftButtonModifier;
        const auto t = juce::Time::currentTimeMillis();
        peer->handleMouseEvent (MouseInputSource::InputSourceType::mouse, pos, ModifierKeys(), MouseInputSource::defaultPressure, 0.0f, t);
        peer->handleMouseEvent (MouseInputSource::InputSourceType::mouse, pos, mods, MouseInputSource::defaultPressure, 0.0f, t + 1);
        if (dragDx != 0) for (int k = 1; k <= 6; ++k)
            peer->handleMouseEvent (MouseInputSource::InputSourceType::mouse, pos + Point<float> ((float) (dragDx * k / 6), (float) (-dragDx * k / 6)), mods, MouseInputSource::defaultPressure, 0.0f, t + 1 + k);
        peer->handleMouseEvent (MouseInputSource::InputSourceType::mouse, pos + Point<float> ((float) dragDx, (float) -dragDx), ModifierKeys(), MouseInputSource::defaultPressure, 0.0f, t + 20);
        MessageManager::getInstance()->runDispatchLoopUntil (15);
    };
    auto centreOf = [&] (Component& c) { return ed->getLocalPoint (&c, c.getLocalBounds().getCentre()).toFloat(); };
    auto closePopups = [&] {
        PopupMenu::dismissAllActiveMenus();
        for (int k = Desktop::getInstance().getNumComponents() - 1; k >= 0; --k) {
            auto* c = Desktop::getInstance().getComponent (k);
            if (c != ed.get() && dynamic_cast<TooltipWindow*> (c) == nullptr) if (auto* aw = dynamic_cast<AlertWindow*> (c)) aw->exitModalState (0);
        }
        MessageManager::getInstance()->runDispatchLoopUntil (30);
    };

    // 1) prove clicks land
    click (centreOf (ed->pageButton (2)));
    CHECK (ed->currentPage() == 2, "click storm: a click on a page tab switches page");
    click (centreOf (ed->pageButton (0)));
    CHECK (ed->currentPage() == 0, "click storm: clicking back works");
    const float before = p->getParam ("outGain");
    Component* outKnob = nullptr;
    std::function<void (Component&)> find = [&] (Component& c) { for (auto* ch : c.getChildren()) { if (auto* k = dynamic_cast<Knob*> (ch)) if (k->name.getText() == "OUTPUT") outKnob = &k->slider; find (*ch); } };
    find (ed->getContent());
    if (outKnob != nullptr) click (centreOf (*outKnob), false, 40);
    CHECK (std::abs (p->getParam ("outGain") - before) > 0.1f, "click storm: dragging a knob changes its parameter");
    const int desk0 = Desktop::getInstance().getNumComponents();
    Component* patternsBtn = nullptr;
    std::function<void (Component&)> findBtn = [&] (Component& c) { for (auto* ch : c.getChildren()) { if (auto* b = dynamic_cast<TextButton*> (ch)) if (b->getButtonText() == "Patterns" && b->isShowing()) patternsBtn = b; findBtn (*ch); } };
    findBtn (ed->getContent());
    if (patternsBtn != nullptr) click (centreOf (*patternsBtn));
    pump (100);
    CHECK (Desktop::getInstance().getNumComponents() > desk0, "click storm: a menu button opens a popup window");
    closePopups();

    // 2) storm: random clicks, drags and right-clicks over every page, audio running the whole time
    Random r (1234);
    int clicks = 0, popupClicks = 0;
    for (int pg = 0; pg < 3; ++pg) {
        click (centreOf (ed->pageButton (pg)));
        for (int k = 0; k < 220; ++k) {
            const Point<float> pos ((float) r.nextInt (ed->getWidth()), (float) r.nextInt (ed->getHeight()));
            // skip the top bar's dialog openers (OS file chooser / folder)
            if (pos.y < 72 && (pos.x < 260 || (pos.x > 470 && pos.x < 560))) continue;
            const int kind = r.nextInt (10);
            click (pos, kind == 0, kind == 1 ? r.nextInt (60) - 30 : 0);
            ++clicks;
            // click inside an opened popup through its own window, then close it
            for (int d = 0; d < Desktop::getInstance().getNumComponents(); ++d) {
                auto* c = Desktop::getInstance().getComponent (d);
                if (c == ed.get() || dynamic_cast<TooltipWindow*> (c) != nullptr || c->getPeer() == nullptr) continue;
                const auto b = c->getLocalBounds();
                if (b.isEmpty()) continue;
                const Point<float> pp ((float) (b.getX() + 10 + r.nextInt (std::max (1, b.getWidth() - 20))), (float) (b.getY() + 10 + r.nextInt (std::max (1, b.getHeight() - 20))));
                const auto t = juce::Time::currentTimeMillis();
                c->getPeer()->handleMouseEvent (MouseInputSource::InputSourceType::mouse, pp, ModifierKeys::leftButtonModifier, 1.0f, 0.0f, t);
                c->getPeer()->handleMouseEvent (MouseInputSource::InputSourceType::mouse, pp, ModifierKeys(), 1.0f, 0.0f, t + 5);
                ++popupClicks;
                break;
            }
            MessageManager::getInstance()->runDispatchLoopUntil (5);
            if (k % 10 == 9) closePopups();
        }
        closePopups();
        // the editor is still in one piece and every page still draws
        saveShot (*ed, outDir.getChildFile ("storm_page" + String (pg) + ".png"), 0.5f);
    }
    // resize mid-storm
    ed->setSize (SLCREditor::W * 9 / 10, SLCREditor::H * 9 / 10);
    for (int k = 0; k < 60; ++k) click ({ (float) r.nextInt (ed->getWidth()), (float) (90 + r.nextInt (ed->getHeight() - 90)) });
    closePopups();
    at.stopThread (2000);
    std::cout << "  " << clicks << " clicks, " << popupClicks << " inside popups" << std::endl;
    CHECK (popupClicks > 0, "click storm reached inside popup menus");
    CHECK (! at.bad.load(), "click storm with audio running: no NaN/inf, no crash");
    ed->removeFromDesktop();
}

int main (int argc, char** argv)
{
#if JUCE_LINUX
    // Xvfb drops atoms when its last client disconnects: keep one connection open with JUCE's atoms made
    keepDisplay = XOpenDisplay (nullptr);
    if (keepDisplay != nullptr)
        for (auto* a : { "WM_PROTOCOLS", "WM_DELETE_WINDOW", "WM_TAKE_FOCUS", "_NET_WM_STATE", "_NET_WM_STATE_HIDDEN", "_NET_WM_STATE_FULLSCREEN",
                         "_MOTIF_WM_HINTS", "_NET_WM_WINDOW_TYPE", "_NET_WM_WINDOW_TYPE_NORMAL", "_NET_WM_WINDOW_TYPE_DIALOG", "_NET_WM_PING",
                         "_NET_WM_ICON", "_NET_WM_PID", "_NET_FRAME_EXTENTS", "XdndAware", "_NET_ACTIVE_WINDOW", "_NET_WM_NAME", "UTF8_STRING", "_NET_WM_STATE_SKIP_TASKBAR" })
            XInternAtom (keepDisplay, a, False);
#endif
    ScopedJuceInitialiser_GUI gui;
    const File outDir (argc > 1 ? File::getCurrentWorkingDirectory().getChildFile (argv[1]) : File::getCurrentWorkingDirectory().getChildFile ("testout"));
    outDir.createDirectory();
    const bool quick = SystemStats::getEnvironmentVariable ("SLCR_QUICK", {}).isNotEmpty();

    testHelpCoverage();
    testSlicing();
    testUndoAndEdits();
    testKeysAndDrag();
    testStateRoundTrip();
    testEditor (outDir);
    if (! quick) {
        testPresetsRender (outDir);
        testInstantDestroy();
        testFuzzWithEditor();
        testClickStorm (outDir);
    }
    std::cout << (failures == 0 ? "ALL PASSED" : String (failures) + " FAILED") << std::endl;
    return failures == 0 ? 0 : 1;
}
