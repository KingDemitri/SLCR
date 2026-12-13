#include "PluginEditor.h"

using namespace juce;

// ============================================================ look & feel
SLook::SLook()
{
    setColour (ResizableWindow::backgroundColourId, pal::bg);
    setColour (Label::textColourId, pal::text);
    setColour (Slider::textBoxTextColourId, pal::dim);
    setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
    setColour (Slider::textBoxBackgroundColourId, Colours::transparentBlack);
    setColour (Slider::textBoxHighlightColourId, pal::accent.withAlpha (0.4f));
    setColour (ComboBox::backgroundColourId, pal::panelHi);
    setColour (ComboBox::outlineColourId, pal::border);
    setColour (ComboBox::textColourId, pal::text);
    setColour (ComboBox::arrowColourId, pal::dim);
    setColour (PopupMenu::backgroundColourId, Colour (0xff181c25));
    setColour (PopupMenu::textColourId, pal::text);
    setColour (PopupMenu::highlightedBackgroundColourId, pal::accent.withAlpha (0.85f));
    setColour (PopupMenu::highlightedTextColourId, Colours::black);
    setColour (PopupMenu::headerTextColourId, pal::dim);
    setColour (TextButton::buttonColourId, pal::panelHi);
    setColour (TextButton::buttonOnColourId, pal::accent);
    setColour (TextButton::textColourOffId, pal::text);
    setColour (TextButton::textColourOnId, Colours::black);
    setColour (ToggleButton::textColourId, pal::text);
    setColour (TextEditor::backgroundColourId, pal::panelHi);
    setColour (TextEditor::textColourId, pal::text);
    setColour (TextEditor::outlineColourId, pal::border);
    setColour (TextEditor::highlightColourId, pal::accent.withAlpha (0.4f));
    setColour (CaretComponent::caretColourId, pal::accent);
    setColour (AlertWindow::backgroundColourId, pal::panel);
    setColour (AlertWindow::textColourId, pal::text);
    setColour (AlertWindow::outlineColourId, pal::border);
    setColour (TooltipWindow::backgroundColourId, Colour (0xff222837));
    setColour (TooltipWindow::textColourId, pal::text);
    setColour (TooltipWindow::outlineColourId, pal::accent.withAlpha (0.6f));
    setColour (ScrollBar::thumbColourId, pal::border.brighter (0.3f));
}

void SLook::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, Slider& s)
{
    const auto b = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (3.0f);
    const float r = jmin (b.getWidth(), b.getHeight()) * 0.5f;
    const auto c = b.getCentre();
    const float ang = a0 + pos * (a1 - a0);
    const bool bip = (bool) s.getProperties().getWithDefault ("bipolar", false);
    const float from = bip ? (a0 + a1) * 0.5f : a0;
    const float stroke = jmax (3.0f, r * 0.17f);
    Path trackArc; trackArc.addCentredArc (c.x, c.y, r - stroke * 0.5f, r - stroke * 0.5f, 0, a0, a1, true);
    g.setColour (pal::track); g.strokePath (trackArc, PathStrokeType (stroke, PathStrokeType::curved, PathStrokeType::rounded));
    Path val; val.addCentredArc (c.x, c.y, r - stroke * 0.5f, r - stroke * 0.5f, 0, jmin (from, ang), jmax (from, ang), true);
    g.setColour (s.isEnabled() ? pal::accent : pal::dim); g.strokePath (val, PathStrokeType (stroke, PathStrokeType::curved, PathStrokeType::rounded));
    const float inner = r - stroke * 1.9f;
    g.setGradientFill (ColourGradient (Colour (0xff283041), c.x, c.y - inner, Colour (0xff131720), c.x, c.y + inner, false));
    g.fillEllipse (Rectangle<float> (inner * 2, inner * 2).withCentre (c));
    g.setColour (pal::border); g.drawEllipse (Rectangle<float> (inner * 2, inner * 2).withCentre (c), 1.0f);
    g.setColour (pal::text);
    g.drawLine ({ c.getPointOnCircumference (inner * 0.25f, ang), c.getPointOnCircumference (inner * 0.82f, ang) }, 2.2f);
}

void SLook::drawLinearSlider (Graphics& g, int x, int y, int w, int h, float pos, float, float, Slider::SliderStyle, Slider& s)
{
    const auto r = Rectangle<float> ((float) x, (float) y + h * 0.5f - 3.0f, (float) w, 6.0f);
    g.setColour (pal::track); g.fillRoundedRectangle (r, 3.0f);
    const bool bip = (bool) s.getProperties().getWithDefault ("bipolar", false);
    const float from = bip ? r.getCentreX() : r.getX();
    g.setColour (s.isEnabled() ? pal::accent : pal::dim);
    g.fillRoundedRectangle (Rectangle<float> (jmin (from, pos), r.getY(), std::abs (pos - from), r.getHeight()), 3.0f);
    g.setColour (pal::text); g.fillEllipse (Rectangle<float> (13.0f, 13.0f).withCentre ({ pos, r.getCentreY() }));
}

void SLook::drawToggleButton (Graphics& g, ToggleButton& b, bool highlighted, bool)
{
    auto r = b.getLocalBounds().toFloat().reduced (1.0f);
    const bool on = b.getToggleState();
    g.setColour (on ? pal::accent : (highlighted ? pal::panelHi.brighter (0.1f) : pal::panelHi));
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (on ? pal::accent : pal::border); g.drawRoundedRectangle (r, 6.0f, 1.0f);
    g.setColour (on ? Colours::black : (b.isEnabled() ? pal::text : pal::dim));
    g.setFont (pal::font (13.5f, true));
    g.drawFittedText (b.getButtonText(), r.toNearestInt(), Justification::centred, 1);
}

void SLook::drawButtonBackground (Graphics& g, Button& b, const Colour&, bool highlighted, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const bool on = b.getToggleState();
    auto col = on ? pal::accent : pal::panelHi;
    if (! on && highlighted) col = col.brighter (0.12f);
    if (down) col = col.darker (0.1f);
    if (! b.isEnabled()) col = col.darker (0.3f);
    g.setColour (col); g.fillRoundedRectangle (r, 6.0f);
    g.setColour (on ? pal::accent : pal::border); g.drawRoundedRectangle (r, 6.0f, 1.0f);
}

void SLook::drawComboBox (Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& box)
{
    auto r = Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
    g.setColour (box.findColour (ComboBox::backgroundColourId)); g.fillRoundedRectangle (r, 6.0f);
    g.setColour (pal::border); g.drawRoundedRectangle (r, 6.0f, 1.0f);
    Path arrow; const float ax = (float) w - 14.0f, ay = (float) h * 0.5f;
    arrow.addTriangle (ax - 5, ay - 2.5f, ax + 5, ay - 2.5f, ax, ay + 3.5f);
    g.setColour (pal::dim); g.fillPath (arrow);
}

// ============================================================ parameter controls
Knob::Knob (AudioProcessorValueTreeState& s, const String& id, const String& label, bool bipolar)
{
    slider.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (Slider::TextBoxBelow, false, 84, 18);
    slider.getProperties().set ("bipolar", bipolar);
    slider.setMouseDragSensitivity (220);
    att = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (s, id, slider);
    slider.setTooltip (slcrhelp::helpFor (id));
    if (auto* p = s.getParameter (id)) {
        slider.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
        const auto unit = p->getLabel();
        const bool isInt = dynamic_cast<AudioParameterInt*> (p) != nullptr;
        slider.textFromValueFunction = [unit, isInt, bipolar] (double v) {
            const double a = std::abs (v);
            const int dec = isInt ? 0 : (unit == "Hz" || a >= 100 ? 0 : (a >= 10 ? 1 : 2));
            String t = (bipolar && v > 0.0005 ? "+" : "") + String (v, dec);
            if (unit == "Hz" && v >= 1000) t = String (v / 1000.0, 1) + " k";
            return unit.isNotEmpty() ? t + " " + unit : t;
        };
        slider.valueFromTextFunction = [] (const String& t) {
            double v = t.retainCharacters ("-0123456789.").getDoubleValue();
            if (t.containsIgnoreCase ("k")) v *= 1000.0;
            return v;
        };
        slider.updateText();
    }
    name.setText (label.toUpperCase(), dontSendNotification);
    name.setFont (pal::font (12.5f, true));
    name.setJustificationType (Justification::centred);
    addAndMakeVisible (slider); addAndMakeVisible (name);
}

void Knob::resized()
{
    auto r = getLocalBounds();
    name.setBounds (r.removeFromTop (18));
    slider.setBounds (r);
}

ChoiceBox::ChoiceBox (AudioProcessorValueTreeState& s, const String& id, const String& label)
{
    if (auto* p = dynamic_cast<AudioParameterChoice*> (s.getParameter (id))) box.addItemList (p->choices, 1);
    att = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (s, id, box);
    box.setTooltip (slcrhelp::helpFor (id));
    name.setText (label.toUpperCase(), dontSendNotification);
    name.setFont (pal::font (12.5f, true));
    name.setJustificationType (Justification::centred);
    addAndMakeVisible (box); addAndMakeVisible (name);
}

void ChoiceBox::resized()
{
    auto r = getLocalBounds();
    name.setBounds (r.removeFromTop (18));
    box.setBounds (r.withSizeKeepingCentre (r.getWidth() - 6, 30).withY (r.getY() + 8));
}

ValueSlider::ValueSlider (const String& label, double lo, double hi, double step, const String& unit, const String& helpKey, bool bipolar)
{
    slider.setSliderStyle (Slider::LinearHorizontal);
    slider.setTextBoxStyle (Slider::TextBoxRight, false, 70, 22);
    slider.setRange (lo, hi, step);
    slider.getProperties().set ("bipolar", bipolar);
    slider.setTextValueSuffix (unit.isEmpty() ? String() : " " + unit);
    slider.setTooltip (slcrhelp::helpFor (helpKey));
    slider.setColour (Slider::textBoxTextColourId, pal::text);
    slider.onDragStart = [this] { if (onDragStart) onDragStart(); };
    slider.onValueChange = [this] { if (onChange) onChange(); };
    slider.onDragEnd = [this] { if (onDragEnd) onDragEnd(); };
    name.setText (label, dontSendNotification);
    name.setFont (pal::font (13.0f, true));
    name.setColour (Label::textColourId, pal::dim);
    addAndMakeVisible (slider); addAndMakeVisible (name);
}

void ValueSlider::resized()
{
    auto r = getLocalBounds();
    const int want = 14 + (int) (name.getText().length() * 8.2f);
    name.setBounds (r.removeFromLeft (jmin (want, r.getWidth() / 3)));
    slider.setBounds (r);
}

// ============================================================ slice drawing
Colour sliceColour (const ss::Content* c, int slice)
{
    if (c == nullptr || slice < 0 || slice >= (int) c->slices.size()) return pal::dim;
    const auto& fs = c->slices[(size_t) slice];
    const int li = fs.slice.sampleIndex;
    // position within its loop brightens the colour a little, so neighbouring slices read apart
    int first = slice, last = slice;
    while (first > 0 && c->slices[(size_t) first - 1].slice.sampleIndex == li) --first;
    while (last + 1 < (int) c->slices.size() && c->slices[(size_t) last + 1].slice.sampleIndex == li) ++last;
    const float t = last > first ? (float) (slice - first) / (float) (last - first) : 0.0f;
    return pal::loopColour (li).withRotatedHue (-0.06f + 0.12f * t).brighter (0.15f * t);
}

void drawSliceWave (Graphics& g, const ss::Content& c, int slice, Rectangle<float> r, Colour col, bool reverse)
{
    if (slice < 0 || slice >= (int) c.slices.size() || r.getWidth() < 2) return;
    const auto& fs = c.slices[(size_t) slice];
    const auto& s = *fs.sample;
    const int a = fs.slice.start, b = std::min (fs.slice.end, s.numFrames());
    const int cols = (int) r.getWidth();
    if (b <= a || cols <= 0) return;
    Path p;
    const float mid = r.getCentreY(), hh = r.getHeight() * 0.48f;
    std::vector<float> pk ((size_t) cols);
    float mx = 1e-4f;
    for (int x = 0; x < cols; ++x) {
        const int i0 = a + (int) ((long long) (b - a) * x / cols), i1 = std::max (i0 + 1, a + (int) ((long long) (b - a) * (x + 1) / cols));
        float m = 0;
        const int step = std::max (1, (i1 - i0) / 32);
        for (int i = i0; i < i1 && i < b; i += step) m = std::max (m, std::max (std::abs (s.L[(size_t) i]), std::abs (s.R[(size_t) i])));
        pk[(size_t) (reverse ? cols - 1 - x : x)] = m; mx = std::max (mx, m);
    }
    p.startNewSubPath (r.getX(), mid);
    for (int x = 0; x < cols; ++x) p.lineTo (r.getX() + (float) x, mid - hh * pk[(size_t) x] / mx);
    for (int x = cols - 1; x >= 0; --x) p.lineTo (r.getX() + (float) x, mid + hh * pk[(size_t) x] / mx);
    p.closeSubPath();
    g.setColour (col); g.fillPath (p);
}

// ============================================================ sample view
void SampleView::tick()
{
    const int lit = proc.uiPlaying.load() ? proc.playingEvent() : -1;
    if (lit != lastLit) { lastLit = lit; repaint(); }
}

void SampleView::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (pal::bg); g.fillRoundedRectangle (r, 8.0f);
    g.setColour (pal::border); g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f);
    const auto* s = proc.sample (proc.selectedSample);
    const auto* c = proc.content();
    if (s == nullptr || c == nullptr) {
        g.setColour (pal::dim); g.setFont (pal::font (17.0f, true));
        g.drawText ("Drop a loop here, or click Load", r, Justification::centred);
        return;
    }
    r = r.reduced (8.0f, 6.0f);
    const int cols = (int) r.getWidth(), n = s->numFrames();
    if (peaksFor != cols || peaksSample != (const void*) s || peaks.empty()) {
        peaks.assign ((size_t) cols, { 0.0f, 0.0f });
        for (int x = 0; x < cols; ++x) {
            const int i0 = (int) ((long long) n * x / cols), i1 = std::max (i0 + 1, (int) ((long long) n * (x + 1) / cols));
            float lo = 0, hi = 0;
            const int step = std::max (1, (i1 - i0) / 64);
            for (int i = i0; i < i1 && i < n; i += step) { const float v = 0.5f * (s->L[(size_t) i] + s->R[(size_t) i]); lo = std::min (lo, v); hi = std::max (hi, v); }
            peaks[(size_t) x] = { lo, hi };
        }
        peaksFor = cols; peaksSample = s;
    }
    // slices: tinted regions in slice colours
    int litSlice = -1;
    if (proc.uiPlaying.load()) {
        const int ev = proc.playingEvent();
        const auto& evs = proc.seq().pattern.events;
        if (ev >= 0 && ev < (int) evs.size()) litSlice = evs[(size_t) ev].slice;
    }
    for (int k = 0; k < (int) c->slices.size(); ++k) {
        const auto& fs = c->slices[(size_t) k];
        if (fs.slice.sampleIndex != proc.selectedSample) continue;
        const float x0 = r.getX() + r.getWidth() * (float) fs.slice.start / (float) n;
        const float x1 = r.getX() + r.getWidth() * (float) fs.slice.end / (float) n;
        const auto col = sliceColour (c, k);
        g.setColour (col.withAlpha (k == litSlice ? 0.35f : 0.08f)); g.fillRect (x0, r.getY(), x1 - x0, r.getHeight());
        g.setColour (col.withAlpha (0.9f)); g.fillRect (x0, r.getY(), 1.5f, r.getHeight());
        Path tri; tri.addTriangle (x0, r.getY(), x0 + 7, r.getY(), x0, r.getY() + 7); g.fillPath (tri);
    }
    const float mid = r.getCentreY(), hh = r.getHeight() * 0.46f;
    for (int x = 0; x < cols; ++x) {
        const float xx = r.getX() + (float) x;
        // colour each column by the slice it falls in
        const int frame = (int) ((long long) n * x / cols);
        int sl = -1;
        for (int k = 0; k < (int) c->slices.size(); ++k) {
            const auto& fs = c->slices[(size_t) k];
            if (fs.slice.sampleIndex == proc.selectedSample && frame >= fs.slice.start && frame < fs.slice.end) { sl = k; break; }
        }
        g.setColour (sl >= 0 ? sliceColour (c, sl) : pal::dim.withAlpha (0.5f));
        g.drawVerticalLine ((int) xx, mid - hh * std::min (1.0f, -peaks[(size_t) x].first * 1.2f), mid + hh * std::min (1.0f, peaks[(size_t) x].second * 1.2f) + 1.0f);
    }
    // range shading outside the slicing range
    const auto& st = s->sliceSettings;
    const float ra = r.getX() + r.getWidth() * (float) (st.rangeStartSec * s->sampleRate / n);
    const float rb = st.rangeEndSec < 0 ? r.getRight() : r.getX() + r.getWidth() * (float) (st.rangeEndSec * s->sampleRate / n);
    g.setColour (Colours::black.withAlpha (0.55f));
    if (ra > r.getX()) g.fillRect (r.getX(), r.getY(), ra - r.getX(), r.getHeight());
    if (rb < r.getRight()) g.fillRect (rb, r.getY(), r.getRight() - rb, r.getHeight());
}

// ============================================================ slice wheel
void SliceWheel::tick()
{
    const int ev = proc.uiPlaying.load() ? proc.playingEvent() : -1;
    const auto& evs = proc.seq().pattern.events;
    if (ev != lastEvent && ev >= 0 && ev < (int) evs.size()) {
        trail.push_back (evs[(size_t) ev].slice);
        if (trail.size() > 9) trail.erase (trail.begin());
        glow = 1.0f;
    }
    lastEvent = ev;
    if (! proc.uiPlaying.load() && ! trail.empty()) { trail.erase (trail.begin()); }
    glow *= 0.86f;
    repaint();
}

void SliceWheel::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (pal::panel); g.fillRoundedRectangle (r, 10.0f);
    g.setColour (pal::border); g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f);
    const auto* c = proc.content();
    const auto ctr = r.getCentre();
    const float rad = jmin (r.getWidth(), r.getHeight()) * 0.40f;
    g.setColour (pal::track); g.drawEllipse (Rectangle<float> (rad * 2, rad * 2).withCentre (ctr), 1.5f);
    g.setColour (pal::track.withAlpha (0.5f)); g.drawEllipse (Rectangle<float> (rad * 1.3f, rad * 1.3f).withCentre (ctr), 1.0f);
    const int n = c != nullptr ? (int) c->slices.size() : 0;
    if (n == 0) {
        g.setColour (pal::dim); g.setFont (pal::font (15.0f, true));
        g.drawText ("Slices appear here", r, Justification::centred);
        return;
    }
    auto pos = [&] (int k) {
        const float a = MathConstants<float>::twoPi * (float) k / (float) n - MathConstants<float>::halfPi;
        // loops on alternating rings so they read apart
        const int li = c->slices[(size_t) k].slice.sampleIndex;
        const float rr = rad * (li % 2 == 0 ? 1.0f : 0.65f);
        return ctr + Point<float> (std::cos (a) * rr, std::sin (a) * rr);
    };
    // trail
    for (size_t i = 1; i < trail.size(); ++i) {
        if (trail[i - 1] >= n || trail[i] >= n) continue;
        const float a = (float) i / (float) trail.size();
        g.setColour (sliceColour (c, trail[i]).withAlpha (0.15f + 0.6f * a));
        g.drawLine ({ pos (trail[i - 1]), pos (trail[i]) }, 1.0f + 2.0f * a);
    }
    const int cur = trail.empty() ? -1 : trail.back();
    for (int k = 0; k < n; ++k) {
        const auto p = pos (k);
        const auto col = sliceColour (c, k);
        const bool lit = k == cur && proc.uiPlaying.load();
        const float d = lit ? 12.0f + 8.0f * glow : 6.0f;
        if (lit) { g.setColour (col.withAlpha (0.25f)); g.fillEllipse (Rectangle<float> (d * 2.4f, d * 2.4f).withCentre (p)); }
        g.setColour (lit ? col.brighter (0.4f) : col.withAlpha (0.75f));
        g.fillEllipse (Rectangle<float> (d, d).withCentre (p));
    }
    g.setColour (pal::dim); g.setFont (pal::font (13.0f, true));
    g.drawText (String (n) + " slices  -  " + String (proc.numSamples()) + (proc.numSamples() == 1 ? " loop" : " loops"), r.removeFromBottom (26.0f), Justification::centred);
}

// ============================================================ top bar bits
void DragTile::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (pal::panelHi); g.fillRoundedRectangle (r, 6.0f);
    g.setColour (dragging ? pal::accent : pal::border); g.drawRoundedRectangle (r, 6.0f, 1.0f);
    g.setColour (pal::text); g.setFont (pal::font (13.5f, true));
    g.drawText ("Drag to FL", r, Justification::centred);
}

void DragTile::mouseDrag (const MouseEvent& e)
{
    if (dragging || e.getDistanceFromDragStart() < 8) return;
    dragging = true; repaint();
    const auto f = proc.renderPatternToFile();
    if (f.existsAsFile()) DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, this);
}

void DragTile::mouseUp (const MouseEvent& e)
{
    if (! dragging && e.mouseWasClicked()) { // a click: render and show the file
        const auto f = proc.renderPatternToFile();
        if (f.existsAsFile()) f.revealToUser();
    }
    dragging = false; repaint();
}

void PlayButton::paintButton (Graphics& g, bool highlighted, bool)
{
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    const bool on = getToggleState();
    g.setColour (on ? pal::accent : (highlighted ? pal::panelHi.brighter (0.15f) : pal::panelHi));
    g.fillRoundedRectangle (r, 8.0f);
    g.setColour (on ? pal::accent : pal::border); g.drawRoundedRectangle (r, 8.0f, 1.0f);
    const auto c = r.getCentre();
    g.setColour (on ? Colours::black : pal::text);
    if (on) { g.fillRect (Rectangle<float> (14.0f, 14.0f).withCentre (c)); }
    else { Path p; p.addTriangle (c.x - 6, c.y - 9, c.x - 6, c.y + 9, c.x + 10, c.y); g.fillPath (p); }
}
