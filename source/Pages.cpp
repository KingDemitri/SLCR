#include "PluginEditor.h"

using namespace juce;

static void styleLabel (Label& l, float size = 13.0f, Colour c = pal::dim)
{
    l.setFont (pal::font (size, true));
    l.setColour (Label::textColourId, c);
}

// ============================================================ loops panel
SamplePanel::SamplePanel (SLCRProcessor& p) : proc (p)
{
    title.setText ("LOOPS", dontSendNotification); styleLabel (title, 13.5f, pal::accent);
    addAndMakeVisible (title);
    addTab.setTooltip (slcrhelp::helpFor ("ui.load"));
    addTab.onClick = [this] { if (onLoadRequest) onLoadRequest(); };
    addAndMakeVisible (addTab);
    addAndMakeVisible (view);

    audition.setTooltip (slcrhelp::helpFor ("ui.audition"));
    audition.setClickingTogglesState (true);
    audition.onClick = [this] { proc.auditionSample (audition.getToggleState() ? proc.selectedSample : -2); };
    half.setTooltip (slcrhelp::helpFor ("ui.half"));
    dbl.setTooltip (slcrhelp::helpFor ("ui.double"));
    half.onClick = [this] { tempo.slider.setValue (tempo.slider.getValue() / 2.0, dontSendNotification); pushLive (true); };
    dbl.onClick = [this] { tempo.slider.setValue (tempo.slider.getValue() * 2.0, dontSendNotification); pushLive (true); };
    stretch.setTooltip (slcrhelp::helpFor ("ui.stretch"));
    solo.setTooltip (slcrhelp::helpFor ("ui.solo")); mute.setTooltip (slcrhelp::helpFor ("ui.mute"));
    solo.setClickingTogglesState (true); mute.setClickingTogglesState (true);
    stretch.onClick = [this] { pushLive (true); };
    solo.onClick = [this] { pushLive (true); };
    mute.onClick = [this] { pushLive (true); };
    remove.setTooltip (slcrhelp::helpFor ("ui.remove"));
    remove.onClick = [this] { proc.removeSample (proc.selectedSample); sync(); };
    for (auto* b : { &audition, &half, &dbl, &solo, &mute, &remove }) addAndMakeVisible (b);
    addAndMakeVisible (stretch);
    for (auto* v : { &pitch, &gain, &tempo }) {
        addAndMakeVisible (v);
        v->onDragStart = [this] { proc.beginGesture(); };
        v->onChange = [this] { pushLive (false); };
    }

    for (int m = 0; m < (int) ss::SliceMode::NumModes; ++m) {
        auto* b = modeBtns.add (new TextButton (ss::sliceModeName ((ss::SliceMode) m)));
        b->setClickingTogglesState (true);
        b->setRadioGroupId (4711);
        b->setTooltip (slcrhelp::helpFor ("ui.sliceMode"));
        b->onClick = [this] { pushSlicing(); };
        addAndMakeVisible (b);
    }
    addAndMakeVisible (sens);
    sens.onDragEnd = [this] { pushSlicing(); };
    sens.slider.onValueChange = nullptr;
    minGap.addItemList ({ "Off", "10 ms", "25 ms", "50 ms", "100 ms", "200 ms" }, 1);
    minGap.setTooltip (slcrhelp::helpFor ("ui.minGap"));
    minGap.onChange = [this] { pushSlicing(); };
    addAndMakeVisible (minGap);
    minGapLbl.setText ("Min gap", dontSendNotification); styleLabel (minGapLbl);
    addAndMakeVisible (minGapLbl);
    for (auto* v : { &rangeA, &rangeB }) { addAndMakeVisible (v); v->onDragEnd = [this] { pushSlicing(); }; }
    apply.setTooltip (slcrhelp::helpFor ("ui.apply"));
    apply.onClick = [this] { pushSlicing(); };
    addAndMakeVisible (apply);
    styleLabel (countLbl, 13.0f, pal::text);
    addAndMakeVisible (countLbl);
    sync();
}

void SamplePanel::selectLoop (int i)
{
    if (auditioning || audition.getToggleState()) { proc.auditionSample (-2); audition.setToggleState (false, dontSendNotification); }
    proc.selectedSample = i;
    syncedSample = -1;
    sync();
}

void SamplePanel::pushLive (bool undoable)
{
    proc.setSampleLive (proc.selectedSample, (float) pitch.slider.getValue(), (float) gain.slider.getValue(), tempo.slider.getValue(),
                        stretch.getToggleState(), mute.getToggleState(), solo.getToggleState(), undoable);
}

void SamplePanel::pushSlicing()
{
    const auto* s = proc.sample (proc.selectedSample);
    if (s == nullptr) return;
    ss::SliceSettings st = s->sliceSettings;
    for (int m = 0; m < modeBtns.size(); ++m) if (modeBtns[m]->getToggleState()) st.mode = (ss::SliceMode) m;
    st.sensitivity = (float) sens.slider.getValue() / 100.0f;
    static const float gaps[] = { 0, 10, 25, 50, 100, 200 };
    st.minGapMs = gaps[jlimit (0, 5, minGap.getSelectedItemIndex())];
    const double len = s->lengthSec();
    st.rangeStartSec = jlimit (0.0, len, rangeA.slider.getValue());
    const double b = rangeB.slider.getValue();
    st.rangeEndSec = b >= len - 1e-3 ? -1.0 : jmax (st.rangeStartSec + 0.01, b);
    proc.setSliceSettings (proc.selectedSample, st);
    sync();
}

void SamplePanel::sync()
{
    // tabs
    const int n = proc.numSamples();
    if (tabs.size() != n) {
        tabs.clear();
        for (int i = 0; i < n; ++i) {
            auto* b = tabs.add (new TextButton());
            b->setClickingTogglesState (false);
            b->onClick = [this, i] { selectLoop (i); };
            addAndMakeVisible (b);
        }
        resized();
    }
    for (int i = 0; i < n; ++i) {
        tabs[i]->setButtonText (String (i + 1) + "  " + String (proc.sample (i)->name).substring (0, 18));
        tabs[i]->setToggleState (i == proc.selectedSample, dontSendNotification);
        tabs[i]->setColour (TextButton::buttonOnColourId, pal::loopColour (i));
    }
    addTab.setEnabled (n < ss::kMaxSamples);
    const auto* s = proc.sample (proc.selectedSample);
    const bool has = s != nullptr;
    for (auto* c : std::initializer_list<Component*> { &audition, &half, &dbl, &solo, &mute, &remove, &stretch, &pitch, &gain, &tempo, &sens, &minGap, &rangeA, &rangeB, &apply })
        c->setEnabled (has);
    for (auto* b : modeBtns) b->setEnabled (has);
    if (! has) { countLbl.setText ({}, dontSendNotification); view.refresh(); return; }
    pitch.slider.setValue (s->pitchSemis, dontSendNotification);
    gain.slider.setValue (s->gainDb, dontSendNotification);
    tempo.slider.setValue (s->bpm, dontSendNotification);
    stretch.setToggleState (s->timestretch, dontSendNotification);
    solo.setToggleState (s->solo, dontSendNotification);
    mute.setToggleState (s->muted, dontSendNotification);
    const auto& st = s->sliceSettings;
    for (int m = 0; m < modeBtns.size(); ++m) modeBtns[m]->setToggleState ((int) st.mode == m, dontSendNotification);
    sens.slider.setValue (st.sensitivity * 100.0, dontSendNotification);
    static const float gaps[] = { 0, 10, 25, 50, 100, 200 };
    int gi = 0; for (int k = 0; k < 6; ++k) if (std::abs (gaps[k] - st.minGapMs) < 0.5f) gi = k;
    minGap.setSelectedItemIndex (gi, dontSendNotification);
    const double len = s->lengthSec();
    rangeA.slider.setRange (0.0, len, 0.001); rangeB.slider.setRange (0.0, len, 0.001);
    rangeA.slider.setValue (st.rangeStartSec, dontSendNotification);
    rangeB.slider.setValue (st.rangeEndSec < 0 ? len : st.rangeEndSec, dontSendNotification);
    static const char* sensName[] = { "Sensitivity", "Sensitivity", "Slices", "Note length", "Sensitivity", "Sensitivity" };
    sens.name.setText (sensName[(int) st.mode], dontSendNotification);
    sens.slider.setEnabled (st.mode != ss::SliceMode::OneShot);
    countLbl.setText (String (ss::sliceModeName (st.mode)) + "  -  " + String ((int) s->slices.size()) + " slices", dontSendNotification);
    syncedSample = proc.selectedSample;
    view.refresh();
}

void SamplePanel::paint (Graphics& g)
{
    g.setColour (pal::panel); g.fillRoundedRectangle (getLocalBounds().toFloat(), 10.0f);
    g.setColour (pal::border); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 10.0f, 1.0f);
}

void SamplePanel::resized()
{
    auto r = getLocalBounds().reduced (12, 8);
    auto top = r.removeFromTop (32);
    title.setBounds (top.removeFromLeft (64));
    const int tw = std::min (128, (top.getWidth() - 40) / std::max (1, tabs.size()));
    for (auto* t : tabs) t->setBounds (top.removeFromLeft (tw).reduced (2, 1));
    addTab.setBounds (top.removeFromLeft (36).reduced (2, 1));
    r.removeFromTop (6);
    view.setBounds (r.removeFromTop (136));
    r.removeFromTop (8);
    auto row = r.removeFromTop (34);
    audition.setBounds (row.removeFromLeft (92)); row.removeFromLeft (10);
    pitch.setBounds (row.removeFromLeft (230)); row.removeFromLeft (10);
    gain.setBounds (row.removeFromLeft (240));
    remove.setBounds (row.removeFromRight (78)); row.removeFromRight (6);
    mute.setBounds (row.removeFromRight (34)); row.removeFromRight (4);
    solo.setBounds (row.removeFromRight (34));
    r.removeFromTop (6);
    row = r.removeFromTop (34);
    tempo.setBounds (row.removeFromLeft (300)); row.removeFromLeft (6);
    half.setBounds (row.removeFromLeft (40)); row.removeFromLeft (4);
    dbl.setBounds (row.removeFromLeft (40)); row.removeFromLeft (10);
    stretch.setBounds (row.removeFromLeft (118));
    countLbl.setBounds (row.removeFromRight (230));
    r.removeFromTop (8);
    row = r.removeFromTop (34);
    for (auto* b : modeBtns) b->setBounds (row.removeFromLeft (100).reduced (2, 0));
    r.removeFromTop (6);
    row = r.removeFromTop (34);
    sens.setBounds (row.removeFromLeft (340)); row.removeFromLeft (14);
    minGapLbl.setBounds (row.removeFromLeft (62));
    minGap.setBounds (row.removeFromLeft (100).reduced (0, 2));
    r.removeFromTop (6);
    row = r.removeFromTop (34);
    apply.setBounds (row.removeFromRight (100)); row.removeFromRight (14);
    rangeA.setBounds (row.removeFromLeft ((row.getWidth() - 14) / 2)); row.removeFromLeft (14);
    rangeB.setBounds (row);
}

// ============================================================ lane
LaneView::LaneView (SLCRProcessor& p) : proc (p)
{
    setTooltip (slcrhelp::helpFor ("ui.lane"));
    setWantsKeyboardFocus (true);
}

float LaneView::tickToX (double t) const
{
    const double L = proc.seq().pattern.lengthTicks();
    return 6.0f + (float) (t / L) * ((float) getWidth() - 12.0f);
}

double LaneView::xToTick (float x) const
{
    const double L = proc.seq().pattern.lengthTicks();
    return jlimit (0.0, L - 1.0, (double) (x - 6.0f) / ((double) getWidth() - 12.0) * L);
}

int LaneView::hit (Point<float> p, bool& onEdge) const
{
    const auto& ev = proc.seq().pattern.events;
    onEdge = false;
    for (int i = (int) ev.size() - 1; i >= 0; --i) {
        const float x0 = tickToX (ev[(size_t) i].startTick), x1 = tickToX (ev[(size_t) i].startTick + ev[(size_t) i].lengthTicks);
        if (p.x >= x0 && p.x <= x1 + 2) { onEdge = p.x > x1 - 7; return i; }
    }
    return -1;
}

void LaneView::tick()
{
    const double ppq = proc.uiPlaying.load() ? proc.uiPpq.load() : -1.0;
    if (std::abs (ppq - shownPpq) > 1e-6) { shownPpq = ppq; repaint(); }
}

void LaneView::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (pal::bg); g.fillRoundedRectangle (r, 8.0f);
    g.setColour (pal::border); g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f);
    const auto& pat = proc.seq().pattern;
    const int L = pat.lengthTicks();
    for (int t = 0; t <= L; t += ss::kTicksPerBeat / 4) {
        const bool bar = t % (4 * ss::kTicksPerBeat) == 0, beat = t % ss::kTicksPerBeat == 0;
        g.setColour (bar ? pal::border.brighter (0.4f) : (beat ? pal::border : pal::border.withAlpha (0.35f)));
        g.drawVerticalLine ((int) tickToX (t), 4.0f, r.getBottom() - 4.0f);
    }
    const auto* c = proc.content();
    const auto& ev = pat.events;
    const float y0 = 10.0f, y1 = r.getBottom() - 10.0f;
    const int playing = proc.uiPlaying.load() ? proc.playingEvent() : -1;
    for (int i = 0; i < (int) ev.size(); ++i) {
        const auto& e = ev[(size_t) i];
        const float x0 = tickToX (e.startTick), x1 = std::min (tickToX (e.startTick + e.lengthTicks), r.getRight() - 6.0f);
        auto box = Rectangle<float> (x0 + 1, y0, std::max (3.0f, x1 - x0 - 2), y1 - y0);
        const auto col = sliceColour (c, e.slice);
        g.setColour (col.withAlpha (i == playing ? 0.32f : 0.14f)); g.fillRoundedRectangle (box, 5.0f);
        if (c != nullptr) {
            const int reps = std::max (1, e.repeat);
            const float pw = box.getWidth() / (float) reps;
            for (int k = 0; k < reps; ++k) {
                auto pr = Rectangle<float> (box.getX() + pw * (float) k, box.getY() + 18, pw * e.gate, box.getHeight() - 24).reduced (2, 0);
                drawSliceWave (g, *c, e.slice, pr, col.withAlpha (0.9f), e.reverse);
            }
        }
        g.setColour (i == proc.selectedEvent ? pal::text : col.withAlpha (0.7f));
        g.drawRoundedRectangle (box, 5.0f, i == proc.selectedEvent ? 2.0f : 1.0f);
        g.setFont (pal::font (11.5f, true)); g.setColour (pal::text.withAlpha (0.85f));
        String tag = String (e.slice + 1);
        if (e.bus > 0) tag << "  B" << e.bus;
        if (e.repeat > 1) tag << "  x" << e.repeat;
        if (e.reverse) tag << "  rev";
        if (std::abs (e.pitch) > 0.01f) tag << "  " << (e.pitch > 0 ? "+" : "") << (int) e.pitch;
        if (e.locked) tag << "  lock";
        g.drawText (tag, box.reduced (5, 2).removeFromTop (16), Justification::left, true);
    }
    if (ev.empty()) {
        g.setColour (pal::dim); g.setFont (pal::font (15.0f, true));
        g.drawText (proc.numSlices() > 0 ? "Empty sequence: pick Patterns, press Randomize, or double-click to add a step" : "Load a loop to start", r, Justification::centred);
    }
    if (proc.uiPlaying.load()) {
        const double t = std::fmod (proc.uiPpq.load() * ss::kTicksPerBeat, (double) L);
        g.setColour (pal::accent2); g.fillRect (tickToX (t < 0 ? t + L : t) - 1.0f, 2.0f, 2.0f, r.getHeight() - 4.0f);
    }
}

void LaneView::mouseMove (const MouseEvent& e)
{
    bool edge = false;
    const int i = hit (e.position, edge);
    setMouseCursor (i >= 0 && edge ? MouseCursor::LeftRightResizeCursor : (i >= 0 ? MouseCursor::DraggingHandCursor : MouseCursor::NormalCursor));
}

void LaneView::mouseDown (const MouseEvent& e)
{
    grabKeyboardFocus();
    bool edge = false;
    const int i = hit (e.position, edge);
    proc.selectedEvent = i;
    if (onSelect) onSelect();
    repaint();
    gestureOpen = false;
    drag = Drag::None;
    if (i < 0) return;
    if (e.mods.isPopupMenu()) { showEventMenu (i); return; }
    const auto& ev = proc.seq().pattern.events[(size_t) i];
    drag = edge ? Drag::Length : Drag::Move;
    dragIndex = i; dragStartTick = ev.startTick; dragStartLen = ev.lengthTicks; dragX0 = e.position.x;
}

void LaneView::mouseDrag (const MouseEvent& e)
{
    if (drag == Drag::None || dragIndex < 0 || dragIndex >= (int) proc.seq().pattern.events.size()) return;
    if (! gestureOpen) { if (e.getDistanceFromDragStart() < 3) return; proc.beginGesture(); gestureOpen = true; }
    const double L = proc.seq().pattern.lengthTicks();
    const double dt = (double) (e.position.x - dragX0) / ((double) getWidth() - 12.0) * L;
    const int snap = e.mods.isShiftDown() ? 4 : ss::kTicksPerBeat / 4;
    auto ev = proc.seq().pattern.events[(size_t) dragIndex];
    if (drag == Drag::Move) ev.startTick = jlimit (0, (int) L - 1, (int) std::lround ((dragStartTick + dt) / snap) * snap);
    else ev.lengthTicks = jlimit (snap, (int) L, (int) std::lround ((dragStartLen + dt) / snap) * snap);
    proc.setEvent (dragIndex, ev, false);
    dragIndex = proc.selectedEvent;
    if (onSelect) onSelect();
    repaint();
}

void LaneView::mouseUp (const MouseEvent&) { drag = Drag::None; gestureOpen = false; }

void LaneView::mouseDoubleClick (const MouseEvent& e)
{
    bool edge = false;
    if (hit (e.position, edge) >= 0 || proc.numSlices() == 0) return;
    const int snap = ss::kTicksPerBeat / 4;
    const int t = (int) (xToTick (e.position.x) / snap) * snap;
    const int slice = proc.selectedEvent >= 0 && proc.selectedEvent < (int) proc.seq().pattern.events.size()
                        ? proc.seq().pattern.events[(size_t) proc.selectedEvent].slice : Random::getSystemRandom().nextInt (proc.numSlices());
    proc.addEvent (t, slice);
    if (onSelect) onSelect();
    repaint();
}

bool LaneView::keyPressed (const KeyPress& k)
{
    if ((k == KeyPress::deleteKey || k == KeyPress::backspaceKey) && proc.selectedEvent >= 0) {
        proc.deleteEvent (proc.selectedEvent);
        if (onSelect) onSelect();
        repaint();
        return true;
    }
    return false;
}

void LaneView::showEventMenu (int i)
{
    const auto& e = proc.seq().pattern.events[(size_t) i];
    PopupMenu m, rep, bus;
    for (int r : { 1, 2, 3, 4, 6, 8 }) rep.addItem (100 + r, "x" + String (r), true, e.repeat == r);
    bus.addItem (200, "Master only", true, e.bus == 0);
    bus.addItem (201, "Bus 1", true, e.bus == 1);
    bus.addItem (202, "Bus 2", true, e.bus == 2);
    m.addItem (1, "Duplicate");
    m.addItem (2, "Delete");
    m.addSeparator();
    m.addItem (3, "Reverse", true, e.reverse);
    m.addItem (4, "Lock", true, e.locked);
    m.addItem (5, "Random slice");
    m.addSubMenu ("Repeat", rep);
    m.addSubMenu ("Send to", bus);
    Component::SafePointer<LaneView> sp (this);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition(), [sp, i] (int r) { if (sp != nullptr) sp->eventMenuResult (i, r); });
}

void LaneView::eventMenuResult (int i, int r)
{
    if (r == 0 || i >= (int) proc.seq().pattern.events.size()) return;
    auto e = proc.seq().pattern.events[(size_t) i];
    if (r == 1) proc.duplicateEvent (i);
    else if (r == 2) proc.deleteEvent (i);
    else {
        if (r == 3) e.reverse = ! e.reverse;
        else if (r == 4) e.locked = ! e.locked;
        else if (r == 5 && proc.numSlices() > 0) e.slice = Random::getSystemRandom().nextInt (proc.numSlices());
        else if (r > 100 && r < 110) e.repeat = r - 100;
        else if (r >= 200 && r <= 202) e.bus = r - 200;
        proc.setEvent (i, e);
    }
    if (onSelect) onSelect();
    repaint();
}

// ============================================================ step editor
StepEditor::StepEditor (SLCRProcessor& p) : proc (p)
{
    bus1.setTooltip (slcrhelp::helpFor ("ui.bus1")); bus2.setTooltip (slcrhelp::helpFor ("ui.bus2"));
    reverse.setTooltip (slcrhelp::helpFor ("ui.reverse")); lock.setTooltip (slcrhelp::helpFor ("ui.lock"));
    bus1.onClick = [this] { const bool on = bus1.getToggleState(); edit ([on] (ss::Event& e) { e.bus = on ? 1 : 0; }); };
    bus2.onClick = [this] { const bool on = bus2.getToggleState(); edit ([on] (ss::Event& e) { e.bus = on ? 2 : 0; }); };
    reverse.onClick = [this] { const bool on = reverse.getToggleState(); edit ([on] (ss::Event& e) { e.reverse = on; }); };
    lock.onClick = [this] { const bool on = lock.getToggleState(); edit ([on] (ss::Event& e) { e.locked = on; }); };
    for (auto* b : { &bus1, &bus2, &reverse, &lock }) addAndMakeVisible (b);
    for (auto* v : { &pitch, &gate, &gain }) {
        addAndMakeVisible (v);
        v->onDragStart = [this] { proc.beginGesture(); };
        v->onChange = [this] { push (false); };
    }
    repeat.addItemList ({ "x1", "x2", "x3", "x4", "x6", "x8" }, 1);
    repeat.setTooltip (slcrhelp::helpFor ("ui.repeat"));
    repeat.onChange = [this] { static const int m[] = { 1, 2, 3, 4, 6, 8 }; const int v = m[jlimit (0, 5, repeat.getSelectedItemIndex())]; edit ([v] (ss::Event& e) { e.repeat = v; }); };
    addAndMakeVisible (repeat);
    repeatLbl.setText ("Repeat", dontSendNotification); styleLabel (repeatLbl);
    addAndMakeVisible (repeatLbl);
    styleLabel (sliceLbl, 14.0f, pal::text); sliceLbl.setJustificationType (Justification::centred);
    sliceLbl.setTooltip (slcrhelp::helpFor ("ui.slicePick"));
    addAndMakeVisible (sliceLbl);
    slicePrev.onClick = [this] { const int n = proc.numSlices(); edit ([n] (ss::Event& e) { e.slice = n > 0 ? (e.slice - 1 + n) % n : 0; }); };
    sliceNext.onClick = [this] { const int n = proc.numSlices(); edit ([n] (ss::Event& e) { e.slice = n > 0 ? (e.slice + 1) % n : 0; }); };
    shuffle.onClick = [this] { const int n = proc.numSlices(); const int r = n > 0 ? Random::getSystemRandom().nextInt (n) : 0; edit ([r] (ss::Event& e) { e.slice = r; }); };
    duplicate.onClick = [this] { proc.duplicateEvent (proc.selectedEvent); sync(); };
    del.onClick = [this] { proc.deleteEvent (proc.selectedEvent); sync(); };
    slicePrev.setTooltip (slcrhelp::helpFor ("ui.slicePick")); sliceNext.setTooltip (slcrhelp::helpFor ("ui.slicePick"));
    shuffle.setTooltip (slcrhelp::helpFor ("ui.stepShuffle")); duplicate.setTooltip (slcrhelp::helpFor ("ui.duplicate")); del.setTooltip (slcrhelp::helpFor ("ui.delete"));
    for (auto* b : { &slicePrev, &sliceNext, &shuffle, &duplicate, &del }) addAndMakeVisible (b);
    styleLabel (info, 13.0f, pal::dim);
    addAndMakeVisible (info);
    sync();
}

void StepEditor::edit (std::function<void (ss::Event&)> f)
{
    const int i = proc.selectedEvent;
    if (i < 0 || i >= (int) proc.seq().pattern.events.size()) return;
    auto e = proc.seq().pattern.events[(size_t) i];
    f (e);
    proc.setEvent (i, e);
    sync();
}

void StepEditor::push (bool undoable)
{
    const int i = proc.selectedEvent;
    if (i < 0 || i >= (int) proc.seq().pattern.events.size()) return;
    auto e = proc.seq().pattern.events[(size_t) i];
    e.pitch = (float) pitch.slider.getValue();
    e.gate = (float) gate.slider.getValue() / 100.0f;
    e.gainDb = (float) gain.slider.getValue();
    proc.setEvent (i, e, undoable);
}

void StepEditor::sync()
{
    const int i = proc.selectedEvent;
    const bool has = i >= 0 && i < (int) proc.seq().pattern.events.size();
    for (auto* c : std::initializer_list<Component*> { &bus1, &bus2, &reverse, &lock, &pitch, &gate, &gain, &repeat, &slicePrev, &sliceNext, &shuffle, &duplicate, &del })
        c->setEnabled (has);
    if (! has) {
        sliceLbl.setText ("-", dontSendNotification);
        info.setText ("Click a step to edit it", dontSendNotification);
        return;
    }
    const auto& e = proc.seq().pattern.events[(size_t) i];
    bus1.setToggleState (e.bus == 1, dontSendNotification);
    bus2.setToggleState (e.bus == 2, dontSendNotification);
    reverse.setToggleState (e.reverse, dontSendNotification);
    lock.setToggleState (e.locked, dontSendNotification);
    pitch.slider.setValue (e.pitch, dontSendNotification);
    gate.slider.setValue (e.gate * 100.0, dontSendNotification);
    gain.slider.setValue (e.gainDb, dontSendNotification);
    static const int m[] = { 1, 2, 3, 4, 6, 8 };
    int ri = 0; for (int k = 0; k < 6; ++k) if (m[k] == e.repeat) ri = k;
    repeat.setSelectedItemIndex (ri, dontSendNotification);
    sliceLbl.setText ("Slice " + String (e.slice + 1) + " / " + String (proc.numSlices()), dontSendNotification);
    const int beat = e.startTick / ss::kTicksPerBeat, sub = (e.startTick % ss::kTicksPerBeat) / (ss::kTicksPerBeat / 4);
    info.setText ("Step " + String (i + 1) + "  -  beat " + String (beat + 1) + "." + String (sub + 1), dontSendNotification);
}

void StepEditor::paint (Graphics& g)
{
    g.setColour (pal::panelHi.withAlpha (0.5f)); g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);
}

void StepEditor::resized()
{
    auto r = getLocalBounds().reduced (8, 6);
    auto row = r.removeFromTop (34);
    info.setBounds (row.removeFromLeft (170));
    bus1.setBounds (row.removeFromLeft (70)); row.removeFromLeft (4);
    bus2.setBounds (row.removeFromLeft (70)); row.removeFromLeft (10);
    slicePrev.setBounds (row.removeFromLeft (30));
    sliceLbl.setBounds (row.removeFromLeft (120));
    sliceNext.setBounds (row.removeFromLeft (30)); row.removeFromLeft (6);
    shuffle.setBounds (row.removeFromLeft (110)); row.removeFromLeft (10);
    reverse.setBounds (row.removeFromLeft (84)); row.removeFromLeft (4);
    lock.setBounds (row.removeFromLeft (64));
    del.setBounds (row.removeFromRight (74)); row.removeFromRight (6);
    duplicate.setBounds (row.removeFromRight (92));
    r.removeFromTop (6);
    row = r.removeFromTop (34);
    pitch.setBounds (row.removeFromLeft (310)); row.removeFromLeft (12);
    gate.setBounds (row.removeFromLeft (310)); row.removeFromLeft (12);
    gain.setBounds (row.removeFromLeft (310)); row.removeFromLeft (12);
    repeatLbl.setBounds (row.removeFromLeft (56));
    repeat.setBounds (row.removeFromLeft (80).reduced (0, 2));
}

// ============================================================ sequence page
SequencePage::SequencePage (SLCRProcessor& p)
    : proc (p), swing (p.apvts, "swing", "Swing"), swingGrid (p.apvts, "swingGrid", "Swing on")
{
    patterns.setTooltip (slcrhelp::helpFor ("ui.patterns"));
    patterns.onClick = [this] { showPatternMenu(); };
    prev.setTooltip (slcrhelp::helpFor ("ui.prevNext")); next.setTooltip (slcrhelp::helpFor ("ui.prevNext"));
    const int nr = (int) ss::rhythmLibrary().size();
    prev.onClick = [this, nr] { proc.applyRhythm ((proc.currentRhythm() - 1 + nr) % nr); sync(); };
    next.onClick = [this, nr] { proc.applyRhythm ((proc.currentRhythm() + 1) % nr); sync(); };
    randomize.setTooltip (slcrhelp::helpFor ("ui.randomize"));
    randomize.onClick = [this] { proc.randomizeAll(); sync(); };
    rndClear.setTooltip (slcrhelp::helpFor ("ui.rndClear"));
    rndClear.onClick = [this] { showRndMenu(); };
    hits.onDragEnd = [this] { proc.setDensity ((float) hits.slider.getValue() / 100.0f); proc.applyRhythm (proc.currentRhythm()); sync(); };
    bars.addItemList ({ "1 bar", "2 bars", "4 bars" }, 1);
    bars.setTooltip (slcrhelp::helpFor ("ui.bars"));
    bars.onChange = [this] { static const int m[] = { 1, 2, 4 }; proc.setBars (m[jlimit (0, 2, bars.getSelectedItemIndex())]); sync(); };
    barsLbl.setText ("Length", dontSendNotification); styleLabel (barsLbl);
    styleLabel (rhythmLbl, 13.5f, pal::text);
    for (auto* c : std::initializer_list<Component*> { &patterns, &prev, &next, &randomize, &rndClear, &hits, &bars, &barsLbl, &rhythmLbl, &swing, &swingGrid, &lane, &step })
        addAndMakeVisible (c);
    lane.onSelect = [this] { step.sync(); };
    sync();
}

void SequencePage::sync()
{
    hits.slider.setValue (proc.getDensity() * 100.0, dontSendNotification);
    const int b = proc.seq().pattern.bars;
    bars.setSelectedItemIndex (b <= 1 ? 0 : (b <= 2 ? 1 : 2), dontSendNotification);
    rhythmLbl.setText (ss::rhythmLibrary()[(size_t) jlimit (0, (int) ss::rhythmLibrary().size() - 1, proc.currentRhythm())].name, dontSendNotification);
    step.sync();
    lane.repaint();
}

void SequencePage::showPatternMenu()
{
    PopupMenu m, rh, sl;
    const auto& lib = ss::rhythmLibrary();
    const char* feelNames[] = { "Straight", "Dotted", "Triplet" };
    for (int f = 0; f < 3; ++f) {
        PopupMenu sub;
        for (int i = 0; i < (int) lib.size(); ++i) if ((int) lib[(size_t) i].feel == f) sub.addItem (1 + i, lib[(size_t) i].name, true, i == proc.currentRhythm());
        rh.addSubMenu (feelNames[f], sub);
    }
    for (int s = 0; s < (int) ss::SliceStyle::NumStyles; ++s) {
        if (s == 0) { sl.addItem (1000, "Free (any slice, anywhere)"); continue; }
        PopupMenu sub;
        for (int v = 0; v < ss::kSliceStyleVariants; ++v)
            sub.addItem (1000 + s * 10 + v, String (ss::sliceStyleName ((ss::SliceStyle) s)) + " " + String (v + 1).paddedLeft ('0', 2));
        sl.addSubMenu (ss::sliceStyleName ((ss::SliceStyle) s), sub);
    }
    m.addSectionHeader ("Rhythm: when steps play");
    m.addSubMenu ("Rhythms", rh);
    m.addSectionHeader ("Slice pattern: which slice each step plays");
    m.addSubMenu ("Slice patterns", sl, proc.numSlices() > 0);
    Component::SafePointer<SequencePage> sp (this);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&patterns), [sp] (int r) { if (sp != nullptr) sp->patternMenuResult (r); });
}

void SequencePage::patternMenuResult (int r)
{
    if (r <= 0) return;
    if (r < 1000) proc.applyRhythm (r - 1);
    else if (r == 1000) proc.applySliceStyle (ss::SliceStyle::Free, 0);
    else proc.applySliceStyle ((ss::SliceStyle) ((r - 1000) / 10), (r - 1000) % 10);
    sync();
}

void SequencePage::showRndMenu()
{
    PopupMenu m;
    m.addItem (1, "Randomize everything");
    m.addItem (2, "New slices (keep rhythm)");
    m.addItem (3, "Move steps to other loops", proc.numSamples() > 1);
    m.addItem (4, "New rhythm (keep slices)");
    m.addSeparator();
    m.addItem (5, "Clear sequence");
    Component::SafePointer<SequencePage> sp (this);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&rndClear), [sp] (int r) { if (sp != nullptr) sp->rndMenuResult (r); });
}

void SequencePage::rndMenuResult (int r)
{
    if (r == 1) proc.randomizeAll();
    else if (r == 2) proc.shuffleSlices();
    else if (r == 3) proc.shuffleSamples();
    else if (r == 4) proc.applyRhythm (Random::getSystemRandom().nextInt ((int) ss::rhythmLibrary().size()));
    else if (r == 5) proc.clearSequence();
    sync();
}

void SequencePage::paint (Graphics&) {}

void SequencePage::resized()
{
    auto r = getLocalBounds();
    auto row = r.removeFromTop (64);
    auto tb = row.withTrimmedTop (16).withHeight (34);
    patterns.setBounds (tb.removeFromLeft (100)); tb.removeFromLeft (4);
    prev.setBounds (tb.removeFromLeft (30)); tb.removeFromLeft (2);
    next.setBounds (tb.removeFromLeft (30)); tb.removeFromLeft (8);
    rhythmLbl.setBounds (tb.removeFromLeft (150));
    hits.setBounds (tb.removeFromLeft (240)); tb.removeFromLeft (10);
    barsLbl.setBounds (tb.removeFromLeft (54));
    bars.setBounds (tb.removeFromLeft (92)); tb.removeFromLeft (10);
    rndClear.setBounds (tb.removeFromRight (110)); tb.removeFromRight (6);
    randomize.setBounds (tb.removeFromRight (110));
    auto right = tb;
    swing.setBounds (right.removeFromLeft (90).withY (row.getY()).withHeight (64));
    swingGrid.setBounds (right.removeFromLeft (100).withY (row.getY()).withHeight (64));
    r.removeFromTop (6);
    step.setBounds (r.removeFromBottom (90));
    r.removeFromBottom (6);
    lane.setBounds (r);
}

// ============================================================ keyboard page
KeyboardPage::KeyboardPage (SLCRProcessor& p) : proc (p)
{
    rnd.setTooltip (slcrhelp::helpFor ("ui.keysRandom"));
    reset.setTooltip (slcrhelp::helpFor ("ui.keysReset"));
    rnd.onClick = [this] { proc.randomizeKeys(); repaint(); };
    reset.onClick = [this] { proc.resetKeys(); repaint(); };
    styleLabel (info, 13.5f, pal::dim);
    info.setText ("48 keys, C3 to B6 in FL Studio. Click a key to hear it, scroll on a key to change its slice, right-click to pick one.", dontSendNotification);
    for (auto* c : std::initializer_list<Component*> { &rnd, &reset, &info }) addAndMakeVisible (c);
}

Rectangle<float> KeyboardPage::keyRect (int k) const
{
    const auto a = keysArea.toFloat();
    const int whites = 28;
    const float ww = a.getWidth() / (float) whites;
    int wi = 0;
    for (int i = 0; i < k; ++i) if (! isBlack (i)) ++wi;
    if (! isBlack (k)) return { a.getX() + ww * (float) wi, a.getY(), ww, a.getHeight() };
    return { a.getX() + ww * (float) wi - ww * 0.32f, a.getY(), ww * 0.64f, a.getHeight() * 0.58f };
}

int KeyboardPage::keyAt (Point<float> p) const
{
    for (int k = 0; k < ss::kNumKeys; ++k) if (isBlack (k) && keyRect (k).contains (p)) return k;
    for (int k = 0; k < ss::kNumKeys; ++k) if (! isBlack (k) && keyRect (k).contains (p)) return k;
    return -1;
}

void KeyboardPage::paint (Graphics& g)
{
    const auto* c = proc.content();
    const auto& map = proc.seq().keyMap;
    for (int pass = 0; pass < 2; ++pass)
        for (int k = 0; k < ss::kNumKeys; ++k) {
            if (isBlack (k) != (pass == 1)) continue;
            auto r = keyRect (k).reduced (1.0f, 0.0f);
            const bool down = k == downKey;
            g.setColour (isBlack (k) ? (down ? pal::accent.darker (0.5f) : Colour (0xff0b0d12)) : (down ? pal::accent.withAlpha (0.35f) : pal::panelHi));
            g.fillRoundedRectangle (r, 4.0f);
            g.setColour (pal::border); g.drawRoundedRectangle (r, 4.0f, 1.0f);
            if (c != nullptr && ! c->slices.empty()) {
                const int s = map[(size_t) k] % (int) c->slices.size();
                auto wr = isBlack (k) ? r.reduced (3.0f, 8.0f) : r.withTrimmedTop (r.getHeight() * 0.6f).reduced (3.0f, 6.0f);
                g.saveState();
                g.addTransform (AffineTransform::rotation (MathConstants<float>::halfPi, wr.getCentreX(), wr.getCentreY()));
                auto rot = Rectangle<float> (wr.getHeight(), wr.getWidth()).withCentre (wr.getCentre());
                drawSliceWave (g, *c, s, rot, sliceColour (c, s).withAlpha (0.9f));
                g.restoreState();
            }
            if (k % 12 == 0) {
                g.setColour (pal::dim); g.setFont (pal::font (12.0f, true));
                g.drawText ("C" + String (3 + k / 12), r.removeFromBottom (18.0f), Justification::centred);
            }
        }
}

void KeyboardPage::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (48).withTrimmedTop (8);
    reset.setBounds (top.removeFromRight (90)); top.removeFromRight (6);
    rnd.setBounds (top.removeFromRight (150)); top.removeFromRight (12);
    info.setBounds (top);
    r.removeFromTop (8);
    keysArea = r.reduced (2, 0);
}

void KeyboardPage::mouseDown (const MouseEvent& e)
{
    const int k = keyAt (e.position);
    if (k < 0) return;
    if (e.mods.isPopupMenu()) { showKeyMenu (k); return; }
    downKey = k;
    proc.playKey (k, true);
    repaint();
}

void KeyboardPage::mouseUp (const MouseEvent&)
{
    if (downKey >= 0) proc.playKey (downKey, false);
    downKey = -1;
    repaint();
}

void KeyboardPage::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
{
    const int k = keyAt (e.position);
    if (k < 0 || proc.numSlices() == 0) return;
    const int dir = w.deltaY > 0 ? 1 : -1;
    proc.setKey (k, proc.seq().keyMap[(size_t) k] + dir);
    repaint();
}

void KeyboardPage::showKeyMenu (int k)
{
    PopupMenu m;
    const int n = proc.numSlices();
    for (int s = 0; s < n && s < 128; ++s) m.addItem (1 + s, "Slice " + String (s + 1), true, proc.seq().keyMap[(size_t) k] == s);
    Component::SafePointer<KeyboardPage> sp (this);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition(), [sp, k] (int r) {
        if (sp != nullptr && r > 0) { sp->proc.setKey (k, r - 1); sp->repaint(); }
    });
}

// ============================================================ effects
FxCard::FxCard (SLCRProcessor& p, int b, int f) : proc (p), bus (b), fx (f)
{
    const auto& lay = slcr::fxParamLayout()[(size_t) f];
    for (auto& sfx : lay.suffixes) {
        const String id = String (slcr::busPrefix (b)) + sfx;
        const auto* d = slcr::findParam (id);
        if (d == nullptr) continue;
        auto label = d->name.fromFirstOccurrenceOf (ss::fxName ((ss::FxType) f), false, false).trim();
        if (label.isEmpty()) label = d->name;
        if (d->kind == ParamDef::Choice) controls.add (new ChoiceBox (p.apvts, id, label));
        else controls.add (new Knob (p.apvts, id, label, d->lo < 0));
        addAndMakeVisible (controls.getLast());
    }
    left.setTooltip (slcrhelp::helpFor ("ui.fxMove")); right.setTooltip (slcrhelp::helpFor ("ui.fxMove"));
    close.setTooltip (slcrhelp::helpFor ("ui.fxRemove"));
    left.onClick = [this] { if (onMove) onMove (fx, -1); };
    right.onClick = [this] { if (onMove) onMove (fx, 1); };
    close.onClick = [this] { if (onRemove) onRemove (fx); };
    for (auto* b2 : { &left, &right, &close }) addAndMakeVisible (b2);
}

int FxCard::preferredWidth() const
{
    int w = 20;
    for (auto* c : controls) w += dynamic_cast<ChoiceBox*> (c) != nullptr ? 112 : 84;
    return std::max (w, 220);
}

void FxCard::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (pal::panel); g.fillRoundedRectangle (r, 8.0f);
    g.setColour (pal::loopColour (fx).withAlpha (0.7f)); g.drawRoundedRectangle (r, 8.0f, 1.2f);
    g.setColour (pal::loopColour (fx)); g.setFont (pal::font (14.0f, true));
    g.drawText (String (ss::fxName ((ss::FxType) fx)).toUpperCase(), 12, 6, 160, 22, Justification::left);
}

void FxCard::resized()
{
    auto r = getLocalBounds().reduced (8, 6);
    auto top = r.removeFromTop (26);
    close.setBounds (top.removeFromRight (28)); top.removeFromRight (4);
    right.setBounds (top.removeFromRight (28)); top.removeFromRight (2);
    left.setBounds (top.removeFromRight (28));
    r.removeFromTop (4);
    for (auto* c : controls) c->setBounds (r.removeFromLeft (dynamic_cast<ChoiceBox*> (c) != nullptr ? 112 : 84).reduced (2, 0));
}

EffectsPage::EffectsPage (SLCRProcessor& p) : proc (p)
{
    for (int b = 0; b < 3; ++b) {
        busBtn[b].setButtonText (slcr::busName (b));
        busBtn[b].setClickingTogglesState (true);
        busBtn[b].setRadioGroupId (8123);
        busBtn[b].setTooltip (slcrhelp::helpFor ("ui.busSelect"));
        busBtn[b].onClick = [this, b] { showBus (b); };
        addAndMakeVisible (busBtn[b]);
    }
    busBtn[0].setToggleState (true, dontSendNotification);
    for (int f = 0; f < ss::kNumFx; ++f) {
        addBtn[f].setButtonText (ss::fxName ((ss::FxType) f));
        addBtn[f].setTooltip (slcrhelp::helpFor ("ui.addFx"));
        addBtn[f].onClick = [this, f] {
            proc.setParam (slcr::fxOnId (bus, f), 1.0f);
            // newly added effects go to the end of the chain
            auto o = proc.fxOrder (bus);
            std::stable_partition (o.begin(), o.end(), [f] (int x) { return x != f; });
            proc.setFxOrder (bus, o);
            tick();
        };
        addAndMakeVisible (addBtn[f]);
    }
    clear.setTooltip (slcrhelp::helpFor ("ui.fxClear"));
    clear.onClick = [this] { for (int f = 0; f < ss::kNumFx; ++f) proc.setParam (slcr::fxOnId (bus, f), 0.0f); tick(); };
    addAndMakeVisible (clear);
    addLbl.setText ("ADD EFFECT", dontSendNotification); styleLabel (addLbl, 13.0f, pal::accent);
    emptyLbl.setText ("No effects on this bus yet. Add one on the right.", dontSendNotification); styleLabel (emptyLbl, 15.0f, pal::dim);
    emptyLbl.setJustificationType (Justification::centred);
    addAndMakeVisible (addLbl); addAndMakeVisible (emptyLbl);
    view.setViewedComponent (&strip, false);
    view.setScrollBarsShown (false, true);
    addAndMakeVisible (view);
    rebuild();
}

void EffectsPage::showBus (int b)
{
    bus = b;
    for (int k = 0; k < 3; ++k) busBtn[k].setToggleState (k == b, dontSendNotification);
    signature.clear();
    tick();
}

void EffectsPage::tick()
{
    String sig = String (bus) + ":";
    for (int f : proc.fxOrder (bus)) if (proc.getParam (slcr::fxOnId (bus, f)) > 0.5f) sig << f << ",";
    if (sig != signature) { signature = sig; rebuild(); }
}

void EffectsPage::rebuild()
{
    cards.clear();
    int x = 0;
    const int h = std::max (120, view.getHeight() - 12);
    for (int f : proc.fxOrder (bus)) {
        if (proc.getParam (slcr::fxOnId (bus, f)) < 0.5f) continue;
        auto* c = cards.add (new FxCard (proc, bus, f));
        c->onMove = [this] (int fx, int dir) { moveFx (fx, dir); };
        c->onRemove = [this] (int fx) { removeFx (fx); };
        c->setBounds (x, 0, c->preferredWidth(), h);
        strip.addAndMakeVisible (c);
        x += c->preferredWidth() + 8;
    }
    strip.setSize (std::max (x, 10), h);
    emptyLbl.setVisible (cards.isEmpty());
    for (int f = 0; f < ss::kNumFx; ++f) addBtn[f].setEnabled (proc.getParam (slcr::fxOnId (bus, f)) < 0.5f);
}

void EffectsPage::moveFx (int fx, int dir)
{
    auto o = proc.fxOrder (bus);
    // move among the active effects only
    std::vector<int> act;
    for (int f : o) if (proc.getParam (slcr::fxOnId (bus, f)) > 0.5f) act.push_back (f);
    auto it = std::find (act.begin(), act.end(), fx);
    if (it == act.end()) return;
    const int i = (int) (it - act.begin()), j = i + dir;
    if (j < 0 || j >= (int) act.size()) return;
    std::swap (act[(size_t) i], act[(size_t) j]);
    std::array<int, ss::kNumFx> no {};
    size_t k = 0;
    for (int f : act) no[k++] = f;
    for (int f : o) if (std::find (act.begin(), act.end(), f) == act.end()) no[k++] = f;
    proc.setFxOrder (bus, no);
    tick();
}

void EffectsPage::removeFx (int fx)
{
    proc.setParam (slcr::fxOnId (bus, fx), 0.0f);
    // rebuild later: we are inside the card's own button callback
    Component::SafePointer<EffectsPage> sp (this);
    MessageManager::callAsync ([sp] { if (sp != nullptr) sp->tick(); });
}

void EffectsPage::paint (Graphics&) {}

void EffectsPage::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (48).withTrimmedTop (8);
    for (int b = 0; b < 3; ++b) { busBtn[b].setBounds (top.removeFromLeft (96)); top.removeFromLeft (4); }
    clear.setBounds (top.removeFromRight (80));
    r.removeFromTop (8);
    auto side = r.removeFromRight (260);
    r.removeFromRight (10);
    addLbl.setBounds (side.removeFromTop (24));
    for (int row = 0; row < 4; ++row) {
        auto line = side.removeFromTop (48);
        addBtn[row * 2].setBounds (line.removeFromLeft (line.getWidth() / 2).reduced (3));
        addBtn[row * 2 + 1].setBounds (line.reduced (3));
    }
    view.setBounds (r);
    emptyLbl.setBounds (r);
    signature.clear();
    tick();
}
