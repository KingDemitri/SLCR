#include "PluginProcessor.h"
#include "PluginEditor.h"

// ================================================================ settings shared by all instances
namespace {
juce::CriticalSection settingsLock;
juce::PropertiesFile& settingsFile()
{
    static juce::PropertiesFile f (SLCRSettings::folder().getChildFile ("settings.xml"),
                                   [] { juce::PropertiesFile::Options o; o.storageFormat = juce::PropertiesFile::storeAsXML; o.millisecondsBeforeSaving = 0; return o; }());
    return f;
}
} // namespace

namespace SLCRSettings {
juce::File folder() { return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("SLCR"); }
juce::File samplesFolder() { auto f = folder().getChildFile ("Samples"); f.createDirectory(); return f; }
juce::File presetsFolder() { auto f = folder().getChildFile ("Presets"); f.createDirectory(); return f; }
bool helpTips() { const juce::ScopedLock l (settingsLock); return settingsFile().getBoolValue ("helpTips", true); }
void setHelpTips (bool b) { const juce::ScopedLock l (settingsLock); settingsFile().setValue ("helpTips", b); }
float defaultScale() { const juce::ScopedLock l (settingsLock); return (float) juce::jlimit (0.6, 1.6, settingsFile().getDoubleValue ("defaultScale", 1.0)); }
void setDefaultScale (float s) { const juce::ScopedLock l (settingsLock); settingsFile().setValue ("defaultScale", s); }
} // namespace SLCRSettings

// ================================================================ parameters
static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (auto& d : slcr::paramTable()) {
        const juce::ParameterID pid { d.id, 1 };
        if (d.kind == ParamDef::Choice) {
            layout.add (std::make_unique<juce::AudioParameterChoice> (pid, d.name, d.choices, (int) d.def));
        } else if (d.kind == ParamDef::Int) {
            layout.add (std::make_unique<juce::AudioParameterInt> (pid, d.name, (int) d.lo, (int) d.hi, (int) d.def,
                juce::AudioParameterIntAttributes().withLabel (d.unit)));
        } else {
            juce::NormalisableRange<float> r (d.lo, d.hi);
            if (d.centre > 0) r.setSkewForCentre (d.centre);
            layout.add (std::make_unique<juce::AudioParameterFloat> (pid, d.name, r, d.def,
                juce::AudioParameterFloatAttributes().withLabel (d.unit)));
        }
    }
    return layout;
}

SLCRProcessor::SLCRProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", makeLayout())
{
    for (auto& d : slcr::paramTable()) { defs.push_back (&d); raw.push_back (apvts.getRawParameterValue (d.id)); }
    for (auto& b : order) for (int i = 0; i < ss::kNumFx; ++i) b[(size_t) i] = i;
    formats.registerBasicFormats();
    midiScratch.reserve (1024);
    editorScale = SLCRSettings::defaultScale(); // a saved project overrides this
    contentPtr = std::make_shared<ss::Content>();
    engine.setContent (contentPtr);
}

SLCRProcessor::~SLCRProcessor() { *alive = false; }

bool SLCRProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo() && l.getMainInputChannelSet().isDisabled();
}

void SLCRProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    sr = sampleRate;
    engine.prepare (sampleRate, std::max (32, samplesPerBlock));
    const juce::ScopedLock l (stateLock);
    engine.setContent (contentPtr);
    engine.setSeq (seqState);
}

ss::GlobalParams SLCRProcessor::snapshotParams() const
{
    ss::GlobalParams p;
    for (size_t i = 0; i < defs.size(); ++i) defs[i]->apply (p, raw[i]->load());
    for (int b = 0; b < 3; ++b) for (int k = 0; k < ss::kNumFx; ++k) p.bus[(size_t) b].order[(size_t) k] = order[(size_t) b][(size_t) k].load();
    return p;
}

// ================================================================ audio
void SLCRProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals nd;
    const int n = buffer.getNumSamples();
    for (size_t i = 0; i < defs.size(); ++i) defs[i]->apply (engine.params, raw[i]->load());
    for (int b = 0; b < 3; ++b) for (int k = 0; k < ss::kNumFx; ++k) engine.params.bus[(size_t) b].order[(size_t) k] = order[(size_t) b][(size_t) k].load();

    ss::Transport t;
    bool hostPlaying = false;
    if (auto* ph = getPlayHead()) {
        if (auto pos = ph->getPosition()) {
            if (auto bpm = pos->getBpm()) t.bpm = *bpm;
            hostPlaying = pos->getIsPlaying();
            if (hostPlaying) if (auto ppq = pos->getPpqPosition()) t.ppq = *ppq;
        }
    }
    if (hostPlaying) { t.playing = true; freePpq = t.ppq; }
    else {
        if (wasHostPlaying) previewPlaying = false; // FL stopped: stop the preview too
        t.playing = previewPlaying.load();
        t.ppq = freePpq;
    }
    wasHostPlaying = hostPlaying;
    freePpq = (hostPlaying ? t.ppq : freePpq) + n * t.bpm / 60.0 / sr;

    midiScratch.clear();
    for (const auto m : midi) {
        const auto msg = m.getMessage();
        if (msg.isNoteOn()) midiScratch.push_back ({ m.samplePosition, msg.getNoteNumber(), msg.getFloatVelocity(), true });
        else if (msg.isNoteOff()) midiScratch.push_back ({ m.samplePosition, msg.getNoteNumber(), 0.0f, false });
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
            for (int k = 0; k < ss::kNumKeys; ++k) midiScratch.push_back ({ m.samplePosition, ss::kFirstKey + k, 0.0f, false });
        if (midiScratch.size() >= 1000) break;
    }
    {   // keyboard-page clicks
        int s1, z1, s2, z2;
        uiNoteFifo.prepareToRead (uiNoteFifo.getNumReady(), s1, z1, s2, z2);
        for (int i = 0; i < z1; ++i) midiScratch.push_back (uiNotes[(size_t) (s1 + i)]);
        for (int i = 0; i < z2; ++i) midiScratch.push_back (uiNotes[(size_t) (s2 + i)]);
        uiNoteFifo.finishedRead (z1 + z2);
    }
    midi.clear();

    for (int ch = 2; ch < buffer.getNumChannels(); ++ch) buffer.clear (ch, 0, n);
    float* L = buffer.getWritePointer (0);
    float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : L;
    engine.process (L, R, n, t, midiScratch.data(), (int) midiScratch.size());

    uiPpq = t.ppq; uiBpm = t.bpm; uiPlaying = t.playing;
    tailSec = engine.tailSeconds (t.bpm);
}

// ================================================================ samples
double SLCRProcessor::guessBpm (const juce::String& name, double lengthSec)
{
    // "150 BPM", "150bpm", "_150_", "-150-", "150 "
    const auto lower = name.toLowerCase();
    for (int i = 0; i < lower.length(); ++i) {
        if (! juce::CharacterFunctions::isDigit (lower[i])) continue;
        int j = i; while (j < lower.length() && juce::CharacterFunctions::isDigit (lower[j])) ++j;
        const int v = lower.substring (i, j).getIntValue();
        const auto after = lower.substring (j).trimStart();
        const bool tagged = after.startsWith ("bpm") || (i > 0 && (lower[i - 1] == '_' || lower[i - 1] == '-' || lower[i - 1] == ' ') && (j >= lower.length() || lower[j] == '_' || lower[j] == '-' || lower[j] == ' ' || lower[j] == '.'));
        if (tagged && v >= 60 && v <= 220) return v;
        i = j;
    }
    // otherwise: a whole number of 4/4 bars, closest to 140
    double best = 120.0, bestD = 1e9;
    for (int bars : { 1, 2, 4, 8, 16 }) {
        const double b = bars * 4 * 60.0 / std::max (0.1, lengthSec);
        if (b < 70 || b > 200) continue;
        if (std::abs (b - 140.0) < bestD) { bestD = std::abs (b - 140.0); best = b; }
    }
    return std::round (best * 100.0) / 100.0;
}

juce::String SLCRProcessor::loadSample (const juce::File& f)
{
    std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (f));
    if (r == nullptr) return "Can't read " + f.getFileName();
    const double sec = (double) r->lengthInSamples / r->sampleRate;
    if (sec > 120.0) return f.getFileName() + " is longer than 2 minutes";
    if (sec < 0.05) return f.getFileName() + " is too short";
    juce::AudioBuffer<float> b ((int) std::max (1u, r->numChannels), (int) r->lengthInSamples);
    r->read (&b, 0, (int) r->lengthInSamples, 0, true, true);
    if (! loadSampleFromBuffer (b, r->sampleRate, f.getFileNameWithoutExtension(), guessBpm (f.getFileNameWithoutExtension(), sec)))
        return "You can load up to 8 loops";
    return {};
}

bool SLCRProcessor::loadSampleFromBuffer (const juce::AudioBuffer<float>& b, double srate, const juce::String& name, double bpm)
{
    const juce::ScopedLock l (stateLock);
    if (numSamples() >= ss::kMaxSamples) return false;
    auto s = std::make_shared<ss::Sample>();
    s->name = name.toStdString();
    s->sampleRate = srate; s->bpm = bpm;
    const int n = b.getNumSamples();
    s->L.assign (b.getReadPointer (0), b.getReadPointer (0) + n);
    const float* rp = b.getReadPointer (b.getNumChannels() > 1 ? 1 : 0);
    s->R.assign (rp, rp + n);
    for (size_t i = 0; i < s->L.size(); ++i) { if (! std::isfinite (s->L[i])) s->L[i] = 0; if (! std::isfinite (s->R[i])) s->R[i] = 0; }
    s->sliceSettings.mode = ss::SliceMode::Transient;
    s->sliceSettings.sensitivity = 0.6f;
    ss::computeSlices (*s, numSamples());
    // keep the audio (lossless, compact) for saving with the project
    LoadedSample ls; ls.s = s;
    {
        juce::FlacAudioFormat flac;
        std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::MemoryOutputStream> (ls.flac, false);
        juce::AudioBuffer<float> st (2, n);
        st.copyFrom (0, 0, s->L.data(), n); st.copyFrom (1, 0, s->R.data(), n);
        const double wsr = juce::jlimit (8000.0, 192000.0, srate);
        if (auto w = flac.createWriterFor (os, juce::AudioFormatWriterOptions{}.withSampleRate (wsr).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (st, 0, n);
        if (ls.flac.getSize() == 0) { // odd sample rate FLAC won't take: keep it as WAV instead
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::OutputStream> os2 = std::make_unique<juce::MemoryOutputStream> (ls.flac, false);
            if (auto w2 = wav.createWriterFor (os2, juce::AudioFormatWriterOptions{}.withSampleRate (srate).withNumChannels (2).withBitsPerSample (24)))
                w2->writeFromAudioSampleBuffer (st, 0, n);
            ls.isWav = true;
        }
    }
    const bool first = samples.empty();
    pushUndo();
    samples.push_back (std::move (ls));
    selectedSample = numSamples() - 1;
    rebuildContent();
    if (first && seqState.pattern.events.empty()) {
        auto p = ss::makeRhythm (rhythmIndex, density, 1, seedCounter++);
        seqState.pattern = p;
        ss::applySliceStyle (seqState.pattern, ss::SliceStyle::Groovy, 1, contentPtr->genContext(), seedCounter++);
    }
    clampEventsToSlices();
    pushSeq();
    return true;
}

void SLCRProcessor::removeSample (int i)
{
    const juce::ScopedLock l (stateLock);
    if (i < 0 || i >= numSamples()) return;
    pushUndo();
    std::vector<int> owner; // which loop each step's slice came from
    for (auto& e : seqState.pattern.events)
        owner.push_back (e.slice >= 0 && e.slice < numSlices() ? contentPtr->slices[(size_t) e.slice].slice.sampleIndex : -1);
    int firstOfRemoved = 0;
    for (auto& fs : contentPtr->slices) { if (fs.slice.sampleIndex == i) break; ++firstOfRemoved; }
    const int removedCount = (int) samples[(size_t) i].s->slices.size();
    samples.erase (samples.begin() + i);
    undoStack.clear(); redoStack.clear(); // snapshots no longer line up with the loops
    rebuildContent();
    for (size_t k = 0; k < seqState.pattern.events.size(); ++k) {
        auto& e = seqState.pattern.events[k];
        if (owner[k] == i) e.slice = numSlices() > 0 ? (e.slice * 7 + 3) % numSlices() : 0; // moved onto another loop
        else if (e.slice >= firstOfRemoved + removedCount) e.slice -= removedCount;
    }
    selectedSample = juce::jlimit (0, std::max (0, numSamples() - 1), selectedSample);
    clampEventsToSlices();
    pushSeq();
}

void SLCRProcessor::setSampleLive (int i, float pitch, float gainDb, double bpm, bool stretch, bool mute, bool solo, bool undoable)
{
    const juce::ScopedLock l (stateLock);
    if (i < 0 || i >= numSamples()) return;
    if (undoable) pushUndo();
    auto& s = *samples[(size_t) i].s;
    s.pitchSemis = pitch; s.gainDb = gainDb; s.bpm = juce::jlimit (20.0, 400.0, bpm); s.timestretch = stretch; s.muted = mute; s.solo = solo;
    engine.live[(size_t) i].setFrom (s);
    bump();
}

void SLCRProcessor::setSliceSettings (int i, const ss::SliceSettings& st)
{
    const juce::ScopedLock l (stateLock);
    if (i < 0 || i >= numSamples()) return;
    pushUndo();
    // a new Sample object: the engine may still be reading the old one
    auto ns = std::make_shared<ss::Sample> (*samples[(size_t) i].s);
    ns->sliceSettings = st;
    ss::computeSlices (*ns, i);
    samples[(size_t) i].s = ns;
    rebuildContent();
    clampEventsToSlices();
    pushSeq();
}

void SLCRProcessor::auditionSample (int i)
{
    engine.requestAudition (i); // -2 stops it
}

void SLCRProcessor::rebuildContent()
{
    auto c = std::make_shared<ss::Content>();
    for (size_t i = 0; i < samples.size(); ++i) {
        auto& s = samples[i].s;
        bool ok = true;
        for (auto& sl : s->slices) ok &= sl.sampleIndex == (int) i;
        if (! ok) { // index changed (a loop before it was removed): copy and renumber
            auto ns = std::make_shared<ss::Sample> (*s);
            for (auto& sl : ns->slices) sl.sampleIndex = (int) i;
            s = ns;
        }
        c->samples.push_back (s);
        engine.live[i].setFrom (*s);
    }
    c->rebuild();
    contentPtr = c;
    engine.setContent (c);
    engine.collectGarbage();
    bump();
}

void SLCRProcessor::clampEventsToSlices()
{
    const int n = numSlices();
    for (auto& e : seqState.pattern.events) e.slice = n > 0 ? ((e.slice % n) + n) % n : 0;
    for (auto& k : seqState.keyMap) k = std::max (0, k); // wrapped at play time, so loading more loops spreads keys over them
    if (selectedEvent >= (int) seqState.pattern.events.size()) selectedEvent = -1;
}

void SLCRProcessor::pushSeq()
{
    if (seqState.pattern.events.size() > (size_t) ss::kMaxEvents) seqState.pattern.events.resize ((size_t) ss::kMaxEvents);
    engine.setSeq (seqState);
    bump();
}

// ================================================================ sequence edits
void SLCRProcessor::applyRhythm (int ri)
{
    const juce::ScopedLock l (stateLock);
    pushUndo();
    rhythmIndex = juce::jlimit (0, (int) ss::rhythmLibrary().size() - 1, ri);
    const auto old = seqState.pattern;
    seqState.pattern = ss::makeRhythm (rhythmIndex, density, std::max (1, old.bars), seedCounter++, &old);
    // keep the old events' per-step settings where a new hit lands on the same time
    for (auto& e : seqState.pattern.events)
        for (auto& o : old.events) if (o.startTick == e.startTick) { const int len = e.lengthTicks; e = o; e.lengthTicks = len; }
    selectedEvent = -1;
    clampEventsToSlices();
    pushSeq();
}

void SLCRProcessor::applySliceStyle (ss::SliceStyle style, int variant)
{
    const juce::ScopedLock l (stateLock);
    if (numSlices() == 0) return;
    pushUndo();
    if (seqState.pattern.events.empty()) seqState.pattern = ss::makeRhythm (rhythmIndex, density, 1, seedCounter++);
    ss::applySliceStyle (seqState.pattern, style, variant, contentPtr->genContext(), 1000u + (juce::uint32) variant);
    clampEventsToSlices();
    pushSeq();
}

void SLCRProcessor::randomizeAll()
{
    const juce::ScopedLock l (stateLock);
    if (numSlices() == 0) return;
    pushUndo();
    const auto seed = (juce::uint32) juce::Random::getSystemRandom().nextInt();
    seqState.pattern = ss::randomizePattern (seqState.pattern, contentPtr->genContext(), seed, density, std::max (1, seqState.pattern.bars));
    selectedEvent = -1;
    clampEventsToSlices();
    pushSeq();
}

void SLCRProcessor::shuffleSamples()
{
    const juce::ScopedLock l (stateLock);
    if (numSamples() < 2) return;
    pushUndo();
    ss::shuffleSamples (seqState.pattern, contentPtr->genContext(), (juce::uint32) juce::Random::getSystemRandom().nextInt());
    pushSeq();
}

void SLCRProcessor::shuffleSlices()
{
    const juce::ScopedLock l (stateLock);
    if (numSlices() == 0) return;
    pushUndo();
    ss::shuffleSlices (seqState.pattern, contentPtr->genContext(), (juce::uint32) juce::Random::getSystemRandom().nextInt());
    pushSeq();
}

void SLCRProcessor::clearSequence()
{
    const juce::ScopedLock l (stateLock);
    pushUndo();
    seqState.pattern.events.clear();
    selectedEvent = -1;
    pushSeq();
}

void SLCRProcessor::setBars (int bars)
{
    const juce::ScopedLock l (stateLock);
    bars = bars <= 1 ? 1 : (bars <= 2 ? 2 : 4);
    if (bars == seqState.pattern.bars) return;
    pushUndo();
    auto& p = seqState.pattern;
    const int oldLen = p.lengthTicks();
    if (bars > p.bars) { // repeat what's there to fill the new length
        const auto base = p.events;
        for (int rep = 1; rep * oldLen < bars * 4 * ss::kTicksPerBeat; ++rep)
            for (auto e : base) { e.startTick += rep * oldLen; p.events.push_back (e); }
    }
    p.bars = bars;
    p.events.erase (std::remove_if (p.events.begin(), p.events.end(), [&] (const ss::Event& e) { return e.startTick >= p.lengthTicks(); }), p.events.end());
    p.sort();
    if (! p.events.empty()) { // last event may now run past the end
        auto& last = p.events.back();
        last.lengthTicks = std::min (last.lengthTicks, p.lengthTicks() - last.startTick + p.events.front().startTick);
        last.lengthTicks = std::max (4, last.lengthTicks);
    }
    selectedEvent = -1;
    pushSeq();
}

void SLCRProcessor::setEvent (int i, const ss::Event& e, bool undoable)
{
    const juce::ScopedLock l (stateLock);
    if (i < 0 || i >= (int) seqState.pattern.events.size()) return;
    if (undoable) pushUndo();
    auto ev = e;
    ev.startTick = juce::jlimit (0, seqState.pattern.lengthTicks() - 1, ev.startTick);
    ev.lengthTicks = juce::jlimit (4, seqState.pattern.lengthTicks(), ev.lengthTicks);
    ev.repeat = juce::jlimit (1, 8, ev.repeat);
    ev.gate = juce::jlimit (0.05f, 1.0f, ev.gate);
    ev.pitch = juce::jlimit (-24.0f, 24.0f, ev.pitch);
    ev.gainDb = juce::jlimit (-36.0f, 12.0f, ev.gainDb);
    ev.bus = juce::jlimit (0, 2, ev.bus);
    seqState.pattern.events[(size_t) i] = ev;
    // keep sorted, and keep the selection on the same event
    const auto key = ev.startTick;
    seqState.pattern.sort();
    for (size_t k = 0; k < seqState.pattern.events.size(); ++k)
        if (seqState.pattern.events[k].startTick == key && seqState.pattern.events[k].slice == ev.slice) { selectedEvent = (int) k; break; }
    clampEventsToSlices();
    pushSeq();
}

int SLCRProcessor::addEvent (int tick, int slice)
{
    const juce::ScopedLock l (stateLock);
    if ((int) seqState.pattern.events.size() >= ss::kMaxEvents) return -1;
    pushUndo();
    ss::Event e; e.startTick = juce::jlimit (0, seqState.pattern.lengthTicks() - 1, tick); e.slice = slice;
    // length: until the next event (or a 16th)
    int next = seqState.pattern.lengthTicks();
    for (auto& o : seqState.pattern.events) if (o.startTick > e.startTick) next = std::min (next, o.startTick);
    e.lengthTicks = std::max (6, std::min (next - e.startTick, ss::kTicksPerBeat));
    seqState.pattern.events.push_back (e);
    seqState.pattern.sort();
    for (size_t k = 0; k < seqState.pattern.events.size(); ++k) if (seqState.pattern.events[k].startTick == e.startTick) selectedEvent = (int) k;
    clampEventsToSlices();
    pushSeq();
    return selectedEvent;
}

void SLCRProcessor::deleteEvent (int i)
{
    const juce::ScopedLock l (stateLock);
    if (i < 0 || i >= (int) seqState.pattern.events.size()) return;
    pushUndo();
    seqState.pattern.events.erase (seqState.pattern.events.begin() + i);
    selectedEvent = -1;
    pushSeq();
}

int SLCRProcessor::duplicateEvent (int i)
{
    const juce::ScopedLock l (stateLock);
    if (i < 0 || i >= (int) seqState.pattern.events.size() || (int) seqState.pattern.events.size() >= ss::kMaxEvents) return i;
    pushUndo();
    auto e = seqState.pattern.events[(size_t) i];
    e.startTick += e.lengthTicks;
    e.locked = false;
    if (e.startTick >= seqState.pattern.lengthTicks()) return i;
    // the copy replaces anything that started inside its span
    auto& ev = seqState.pattern.events;
    ev.erase (std::remove_if (ev.begin(), ev.end(), [&] (const ss::Event& o) { return o.startTick >= e.startTick && o.startTick < e.startTick + e.lengthTicks; }), ev.end());
    ev.push_back (e);
    seqState.pattern.sort();
    for (size_t k = 0; k < ev.size(); ++k) if (ev[k].startTick == e.startTick) selectedEvent = (int) k;
    pushSeq();
    return selectedEvent;
}

void SLCRProcessor::randomizeKeys()
{
    const juce::ScopedLock l (stateLock);
    if (numSlices() == 0) return;
    pushUndo();
    juce::Random r;
    for (auto& k : seqState.keyMap) k = r.nextInt (numSlices());
    pushSeq();
}

void SLCRProcessor::setKey (int key, int slice)
{
    const juce::ScopedLock l (stateLock);
    if (key < 0 || key >= ss::kNumKeys || numSlices() == 0) return;
    pushUndo();
    seqState.keyMap[(size_t) key] = ((slice % numSlices()) + numSlices()) % numSlices();
    pushSeq();
}

void SLCRProcessor::resetKeys()
{
    const juce::ScopedLock l (stateLock);
    pushUndo();
    for (int k = 0; k < ss::kNumKeys; ++k) seqState.keyMap[(size_t) k] = k;
    clampEventsToSlices();
    pushSeq();
}

void SLCRProcessor::playKey (int key, bool on)
{
    int s1, z1, s2, z2;
    uiNoteFifo.prepareToWrite (1, s1, z1, s2, z2);
    if (z1 > 0) uiNotes[(size_t) s1] = { 0, ss::kFirstKey + key, on ? 0.85f : 0.0f, on };
    else if (z2 > 0) uiNotes[(size_t) s2] = { 0, ss::kFirstKey + key, on ? 0.85f : 0.0f, on };
    uiNoteFifo.finishedWrite (z1 + z2 > 0 ? 1 : 0);
}

// ================================================================ fx order + params
std::array<int, ss::kNumFx> SLCRProcessor::fxOrder (int bus) const
{
    std::array<int, ss::kNumFx> a {};
    for (int k = 0; k < ss::kNumFx; ++k) a[(size_t) k] = order[(size_t) juce::jlimit (0, 2, bus)][(size_t) k].load();
    return a;
}

void SLCRProcessor::setFxOrder (int bus, const std::array<int, ss::kNumFx>& a)
{
    // must be a permutation of 0..7
    std::array<bool, ss::kNumFx> seen {};
    for (int x : a) { if (x < 0 || x >= ss::kNumFx || seen[(size_t) x]) return; seen[(size_t) x] = true; }
    for (int k = 0; k < ss::kNumFx; ++k) order[(size_t) juce::jlimit (0, 2, bus)][(size_t) k] = a[(size_t) k];
    bump();
}

void SLCRProcessor::setParam (const juce::String& id, float v)
{
    if (auto* p = apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v));
}

float SLCRProcessor::getParam (const juce::String& id) const
{
    if (auto* r = apvts.getRawParameterValue (id)) return r->load();
    return 0.0f;
}

// ================================================================ undo
SLCRProcessor::Snap SLCRProcessor::makeSnap() const
{
    Snap s; s.seq = seqState;
    for (auto& ls : samples) {
        ss::Sample m; // settings only
        m.name = ls.s->name; m.sampleRate = ls.s->sampleRate; m.bpm = ls.s->bpm; m.pitchSemis = ls.s->pitchSemis; m.gainDb = ls.s->gainDb;
        m.timestretch = ls.s->timestretch; m.muted = ls.s->muted; m.solo = ls.s->solo; m.sliceSettings = ls.s->sliceSettings;
        s.meta.push_back (m);
    }
    return s;
}

void SLCRProcessor::restoreSnap (const Snap& s)
{
    bool reslice = false;
    if (s.meta.size() == samples.size()) {
        for (size_t i = 0; i < samples.size(); ++i) {
            const auto& m = s.meta[i];
            auto& cur = samples[i].s;
            const auto& a = cur->sliceSettings; const auto& b = m.sliceSettings;
            const bool sliceChanged = a.mode != b.mode || std::abs (a.sensitivity - b.sensitivity) > 1e-6f || std::abs (a.minGapMs - b.minGapMs) > 1e-6f
                                      || std::abs (a.rangeStartSec - b.rangeStartSec) > 1e-9 || std::abs (a.rangeEndSec - b.rangeEndSec) > 1e-9 || std::abs (a.declickMs - b.declickMs) > 1e-6f;
            if (sliceChanged) {
                auto ns = std::make_shared<ss::Sample> (*cur);
                ns->sliceSettings = b;
                ss::computeSlices (*ns, (int) i);
                cur = ns; reslice = true;
            }
            cur->pitchSemis = m.pitchSemis; cur->gainDb = m.gainDb; cur->bpm = m.bpm; cur->timestretch = m.timestretch; cur->muted = m.muted; cur->solo = m.solo;
            engine.live[i].setFrom (*cur);
        }
    }
    if (reslice) rebuildContent();
    seqState = s.seq;
    selectedEvent = -1;
    clampEventsToSlices();
    pushSeq();
}

void SLCRProcessor::pushUndo()
{
    undoStack.push_back (makeSnap());
    if (undoStack.size() > 100) undoStack.erase (undoStack.begin());
    redoStack.clear();
}

void SLCRProcessor::undo()
{
    const juce::ScopedLock l (stateLock);
    if (undoStack.empty()) return;
    redoStack.push_back (makeSnap());
    auto s = undoStack.back(); undoStack.pop_back();
    restoreSnap (s);
}

void SLCRProcessor::redo()
{
    const juce::ScopedLock l (stateLock);
    if (redoStack.empty()) return;
    undoStack.push_back (makeSnap());
    auto s = redoStack.back(); redoStack.pop_back();
    restoreSnap (s);
}

// ================================================================ state
static juce::String joinInts (const int* a, int n)
{
    juce::StringArray s;
    for (int i = 0; i < n; ++i) s.add (juce::String (a[i]));
    return s.joinIntoString (",");
}

juce::ValueTree SLCRProcessor::modelToTree() const
{
    juce::ValueTree t ("MODEL");
    juce::ValueTree sq ("SEQ");
    sq.setProperty ("bars", seqState.pattern.bars, nullptr);
    sq.setProperty ("density", density, nullptr);
    sq.setProperty ("rhythm", rhythmIndex, nullptr);
    for (auto& e : seqState.pattern.events) {
        juce::ValueTree ev ("E");
        ev.setProperty ("t", e.startTick, nullptr); ev.setProperty ("l", e.lengthTicks, nullptr);
        ev.setProperty ("s", e.slice, nullptr); ev.setProperty ("b", e.bus, nullptr);
        ev.setProperty ("p", e.pitch, nullptr); ev.setProperty ("r", e.repeat, nullptr);
        ev.setProperty ("g", e.gate, nullptr); ev.setProperty ("v", e.gainDb, nullptr);
        ev.setProperty ("rev", e.reverse, nullptr); ev.setProperty ("lock", e.locked, nullptr);
        sq.appendChild (ev, nullptr);
    }
    t.appendChild (sq, nullptr);
    t.setProperty ("keys", joinInts (seqState.keyMap.data(), ss::kNumKeys), nullptr);
    for (int b = 0; b < 3; ++b) { const auto o = fxOrder (b); t.setProperty ("fxOrder" + juce::String (b), joinInts (o.data(), ss::kNumFx), nullptr); }
    return t;
}

void SLCRProcessor::treeToModel (const juce::ValueTree& t)
{
    const auto sq = t.getChildWithName ("SEQ");
    seqState.pattern.bars = juce::jlimit (1, 4, (int) sq.getProperty ("bars", 1));
    density = (float) sq.getProperty ("density", 0.5f);
    rhythmIndex = (int) sq.getProperty ("rhythm", 3);
    seqState.pattern.events.clear();
    for (const auto& ev : sq) {
        if (! ev.hasType ("E")) continue;
        ss::Event e;
        e.startTick = ev.getProperty ("t"); e.lengthTicks = ev.getProperty ("l", 24); e.slice = ev.getProperty ("s");
        e.bus = ev.getProperty ("b"); e.pitch = ev.getProperty ("p"); e.repeat = ev.getProperty ("r", 1);
        e.gate = ev.getProperty ("g", 1.0f); e.gainDb = ev.getProperty ("v"); e.reverse = ev.getProperty ("rev"); e.locked = ev.getProperty ("lock");
        e.startTick = juce::jlimit (0, seqState.pattern.lengthTicks() - 1, e.startTick);
        e.lengthTicks = juce::jlimit (4, seqState.pattern.lengthTicks(), e.lengthTicks);
        e.repeat = juce::jlimit (1, 8, e.repeat); e.gate = juce::jlimit (0.05f, 1.0f, e.gate); e.bus = juce::jlimit (0, 2, e.bus);
        if ((int) seqState.pattern.events.size() < ss::kMaxEvents) seqState.pattern.events.push_back (e);
    }
    seqState.pattern.sort();
    const auto keys = juce::StringArray::fromTokens (t.getProperty ("keys").toString(), ",", "");
    for (int k = 0; k < ss::kNumKeys; ++k) seqState.keyMap[(size_t) k] = k < keys.size() ? keys[k].getIntValue() : k;
    for (int b = 0; b < 3; ++b) {
        const auto o = juce::StringArray::fromTokens (t.getProperty ("fxOrder" + juce::String (b)).toString(), ",", "");
        std::array<int, ss::kNumFx> a {};
        for (int k = 0; k < ss::kNumFx; ++k) a[(size_t) k] = k < o.size() ? o[k].getIntValue() : k;
        if (o.size() != ss::kNumFx) for (int k = 0; k < ss::kNumFx; ++k) a[(size_t) k] = k;
        setFxOrder (b, a);
    }
}

void SLCRProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    const juce::ScopedLock l (stateLock);
    juce::ValueTree root ("SLCR");
    root.setProperty ("version", 1, nullptr);
    root.setProperty ("uiScale", editorScale.load(), nullptr);
    root.setProperty ("preset", presetName, nullptr);
    root.appendChild (apvts.copyState(), nullptr);
    root.appendChild (modelToTree(), nullptr);
    juce::ValueTree smp ("SAMPLES");
    for (auto& ls : samples) {
        juce::ValueTree s ("S");
        const auto& x = *ls.s;
        s.setProperty ("name", juce::String (x.name), nullptr);
        s.setProperty ("bpm", x.bpm, nullptr); s.setProperty ("pitch", x.pitchSemis, nullptr); s.setProperty ("gain", x.gainDb, nullptr);
        s.setProperty ("stretch", x.timestretch, nullptr); s.setProperty ("mute", x.muted, nullptr); s.setProperty ("solo", x.solo, nullptr);
        const auto& st = x.sliceSettings;
        s.setProperty ("mode", (int) st.mode, nullptr); s.setProperty ("sens", st.sensitivity, nullptr); s.setProperty ("gap", st.minGapMs, nullptr);
        s.setProperty ("rs", st.rangeStartSec, nullptr); s.setProperty ("re", st.rangeEndSec, nullptr);
        s.setProperty ("fmt", ls.isWav ? "wav" : "flac", nullptr);
        s.setProperty ("data", ls.flac.toBase64Encoding(), nullptr);
        smp.appendChild (s, nullptr);
    }
    root.appendChild (smp, nullptr);
    juce::MemoryOutputStream mos (dest, false);
    {
        juce::GZIPCompressorOutputStream gz (mos, 6);
        root.writeToStream (gz);
    }
}

void SLCRProcessor::setStateInformation (const void* data, int size)
{
    if (data == nullptr || size <= 0) return;
    juce::MemoryInputStream mis (data, (size_t) size, false);
    juce::GZIPDecompressorInputStream gz (mis);
    const auto root = juce::ValueTree::readFromStream (gz);
    if (! root.hasType ("SLCR")) return;

    // decode loops outside the lock (FLAC decoding can take a moment)
    std::vector<LoadedSample> loaded;
    for (const auto& s : root.getChildWithName ("SAMPLES")) {
        LoadedSample ls;
        if (! ls.flac.fromBase64Encoding (s.getProperty ("data").toString())) continue;
        ls.isWav = s.getProperty ("fmt").toString() == "wav";
        juce::FlacAudioFormat flac; juce::WavAudioFormat wav;
        juce::AudioFormat& fmt = ls.isWav ? static_cast<juce::AudioFormat&> (wav) : static_cast<juce::AudioFormat&> (flac);
        std::unique_ptr<juce::AudioFormatReader> r (fmt.createReaderFor (new juce::MemoryInputStream (ls.flac, false), true));
        if (r == nullptr || r->lengthInSamples <= 0) continue;
        juce::AudioBuffer<float> b ((int) std::max (1u, r->numChannels), (int) r->lengthInSamples);
        r->read (&b, 0, (int) r->lengthInSamples, 0, true, true);
        auto x = std::make_shared<ss::Sample>();
        x->name = s.getProperty ("name").toString().toStdString();
        x->sampleRate = r->sampleRate;
        x->L.assign (b.getReadPointer (0), b.getReadPointer (0) + b.getNumSamples());
        const float* rp = b.getReadPointer (b.getNumChannels() > 1 ? 1 : 0);
        x->R.assign (rp, rp + b.getNumSamples());
        x->bpm = s.getProperty ("bpm", 120.0); x->pitchSemis = s.getProperty ("pitch"); x->gainDb = s.getProperty ("gain");
        x->timestretch = s.getProperty ("stretch", true); x->muted = s.getProperty ("mute"); x->solo = s.getProperty ("solo");
        auto& st = x->sliceSettings;
        st.mode = (ss::SliceMode) juce::jlimit (0, (int) ss::SliceMode::NumModes - 1, (int) s.getProperty ("mode"));
        st.sensitivity = s.getProperty ("sens", 0.6f); st.minGapMs = s.getProperty ("gap");
        st.rangeStartSec = s.getProperty ("rs"); st.rangeEndSec = s.getProperty ("re", -1.0);
        ss::computeSlices (*x, (int) loaded.size());
        ls.s = x;
        if ((int) loaded.size() < ss::kMaxSamples) loaded.push_back (std::move (ls));
    }

    const juce::ScopedLock l (stateLock);
    editorScale = juce::jlimit (0.6f, 1.6f, (float) root.getProperty ("uiScale", editorScale.load()));
    presetName = root.getProperty ("preset").toString();
    const auto params = root.getChildWithName (apvts.state.getType());
    if (params.isValid()) apvts.replaceState (params);
    samples = std::move (loaded);
    undoStack.clear(); redoStack.clear();
    selectedSample = 0; selectedEvent = -1;
    rebuildContent();
    treeToModel (root.getChildWithName ("MODEL"));
    clampEventsToSlices();
    pushSeq();
}

// ================================================================ presets
const std::vector<SLCRProcessor::FactoryPreset>& SLCRProcessor::factoryPresets()
{
    using P = SLCRProcessor;
    static const std::vector<FactoryPreset> list = [] {
        std::vector<FactoryPreset> v;
        // rhythm index (see Pattern.h), density, bars, slice style, variant, swing %, then effect settings
        auto make = [&] (const char* cat, const char* name, int rhythm, float dens, int bars, ss::SliceStyle st, int variant, float swing,
                         std::function<void (P&)> fx, std::function<void (P&)> tweak = {}) {
            // level trims measured by the test app ("while playing" RMS), aiming at -12.5 dB
            static const std::map<juce::String, float> trims = {
                { "Straight Chop", 0.0f }, { "Boom Bap Groove", 1.6f }, { "Four on the Floor", -1.3f }, { "Spacious Halves", -1.5f },
                { "Half Step Chop", 4.1f }, { "Triplet Stomp", 4.5f }, { "Wobble Switch", 3.5f }, { "Color Cuts", 5.2f },
                { "Amen Rollout", 3.3f }, { "Sixteenth Drive", -2.8f }, { "Dusty Swing", -2.2f }, { "Lazy Shuffle", -0.5f },
                { "Stutter Machine", -1.0f }, { "Tape Stops", -1.5f }, { "Gated Chops", 0.7f }, { "Grain Cloud", 3.6f }, { "Echo Fragments", -1.6f } };
            const auto it = trims.find (name);
            const float trim = it != trims.end() ? it->second : 0.0f;
            v.push_back ({ cat, name, [=] (P& p) {
                p.setParam ("swing", swing);
                p.setParam ("presetLevel", trim);
                if (fx) fx (p);
                const juce::ScopedLock l (p.stateLock);
                p.density = dens;
                p.rhythmIndex = rhythm;
                p.seqState.pattern = ss::makeRhythm (rhythm, dens, bars, 77u + (juce::uint32) rhythm * 13u);
                if (p.numSlices() > 0) ss::applySliceStyle (p.seqState.pattern, st, variant, p.contentPtr->genContext(), 4242u + (juce::uint32) variant);
                if (tweak) tweak (p);
                p.clampEventsToSlices();
                p.pushSeq();
            } });
        };
        auto on = [] (P& p, int bus, ss::FxType f) { p.setParam (slcr::fxOnId (bus, (int) f), 1.0f); };
        auto set = [] (P& p, int bus, const char* sfx, float val) { p.setParam (juce::String (slcr::busPrefix (bus)) + sfx, val); };
        auto everyNth = [] (P& p, int n, std::function<void (ss::Event&)> f) { int i = 0; for (auto& e : p.seqState.pattern.events) if (i++ % n == n - 1) f (e); };

        make ("Basics", "Straight Chop", 1, 0.5f, 1, ss::SliceStyle::Eighths, 0, 0, {});
        make ("Basics", "Boom Bap Groove", 3, 0.5f, 1, ss::SliceStyle::Groovy, 1, 18, {});
        make ("Basics", "Four on the Floor", 0, 0.5f, 1, ss::SliceStyle::Quarters, 0, 0, {});
        make ("Basics", "Spacious Halves", 7, 0.4f, 2, ss::SliceStyle::Spacious, 2, 0, {});

        make ("Riddim", "Half Step Chop", 10, 0.5f, 2, ss::SliceStyle::Spacious, 1, 0,
              [=] (P& p) { on (p, 0, ss::FxType::Dynamics); set (p, 0, "dynAmt", 55); on (p, 0, ss::FxType::Distortion); set (p, 0, "distDrive", 10); });
        make ("Riddim", "Triplet Stomp", 19, 0.6f, 1, ss::SliceStyle::Tresillo, 2, 0,
              [=] (P& p) { on (p, 0, ss::FxType::Dynamics); set (p, 0, "dynAmt", 60); });

        make ("Dubstep", "Wobble Switch", 4, 0.6f, 2, ss::SliceStyle::Syncopated, 3, 0,
              [=] (P& p) { on (p, 1, ss::FxType::Filter); set (p, 1, "filtLfoDepth", 45); set (p, 1, "filtRes", 45); set (p, 1, "filtLfoRate", 7);
                           on (p, 0, ss::FxType::Dynamics); set (p, 0, "dynAmt", 50); },
              [=] (P& p) { everyNth (p, 2, [] (ss::Event& e) { e.bus = 1; }); });
        make ("Dubstep", "Color Cuts", 9, 0.7f, 1, ss::SliceStyle::Broken, 4, 0,
              [=] (P& p) { on (p, 0, ss::FxType::Dynamics); set (p, 0, "dynAmt", 65); on (p, 2, ss::FxType::Delay); set (p, 2, "dlyMix", 35); },
              [=] (P& p) { everyNth (p, 4, [] (ss::Event& e) { e.bus = 2; e.repeat = 2; }); });

        make ("DnB", "Amen Rollout", 5, 0.6f, 2, ss::SliceStyle::Groovy, 2, 8,
              [=] (P& p) { on (p, 0, ss::FxType::Dynamics); set (p, 0, "dynMode", 0); set (p, 0, "dynAmt", 45); },
              [=] (P& p) { everyNth (p, 7, [] (ss::Event& e) { e.repeat = 4; }); });
        make ("DnB", "Sixteenth Drive", 6, 0.6f, 1, ss::SliceStyle::Eighths, 3, 0,
              [=] (P& p) { on (p, 0, ss::FxType::Distortion); set (p, 0, "distType", 0); set (p, 0, "distDrive", 8); });

        make ("Hip-Hop", "Dusty Swing", 3, 0.45f, 2, ss::SliceStyle::Groovy, 0, 55,
              [=] (P& p) { on (p, 0, ss::FxType::Distortion); set (p, 0, "distType", 3); set (p, 0, "distDrive", 14); set (p, 0, "distMix", 45);
                           on (p, 0, ss::FxType::Filter); set (p, 0, "filtCut", 6500); });
        make ("Hip-Hop", "Lazy Shuffle", 17, 0.5f, 1, ss::SliceStyle::Dotted, 1, 0, {});

        make ("Glitch", "Stutter Machine", 11, 0.7f, 1, ss::SliceStyle::Broken, 5, 0,
              [=] (P& p) { on (p, 0, ss::FxType::Glitch); set (p, 0, "glChance", 45); },
              [=] (P& p) { everyNth (p, 3, [] (ss::Event& e) { e.repeat = 3; e.gate = 0.6f; }); everyNth (p, 5, [] (ss::Event& e) { e.reverse = true; }); });
        make ("Glitch", "Tape Stops", 2, 0.4f, 1, ss::SliceStyle::Free, 2, 0,
              [=] (P& p) { on (p, 0, ss::FxType::Glitch); set (p, 0, "glChance", 30); set (p, 0, "glTape", 60); set (p, 0, "glRev", 10); });
        make ("Glitch", "Gated Chops", 2, 0.5f, 1, ss::SliceStyle::Quarters, 2, 0,
              [=] (P& p) { on (p, 0, ss::FxType::Shaper); set (p, 0, "shRate", 4); set (p, 0, "shDepth", 90); });

        make ("Ambient", "Grain Cloud", 13, 0.4f, 2, ss::SliceStyle::Spacious, 0, 0,
              [=] (P& p) { on (p, 0, ss::FxType::Grains); set (p, 0, "grMix", 60); set (p, 0, "grRand", 25); set (p, 0, "grSize", 150);
                           on (p, 0, ss::FxType::Reverb); set (p, 0, "rvbMix", 35); set (p, 0, "rvbDecay", 5); });
        make ("Ambient", "Echo Fragments", 14, 0.5f, 2, ss::SliceStyle::Dotted, 3, 0,
              [=] (P& p) { on (p, 0, ss::FxType::Delay); set (p, 0, "dlyFb", 60); set (p, 0, "dlyMix", 40); on (p, 0, ss::FxType::Reverb); },
              [=] (P& p) { everyNth (p, 3, [] (ss::Event& e) { e.pitch = 12; }); });
        return v;
    }();
    return list;
}

void SLCRProcessor::applyFactoryPreset (int i)
{
    const auto& l = factoryPresets();
    if (i < 0 || i >= (int) l.size()) return;
    {
        const juce::ScopedLock lk (stateLock);
        pushUndo();
    }
    // reset effects and groove first, so presets don't stack
    for (auto& d : slcr::paramTable())
        if (d.id != "pitch" && d.id != "outGain" && d.id != "declick") setParam (d.id, d.def);
    for (int b = 0; b < 3; ++b) { std::array<int, ss::kNumFx> a {}; for (int k = 0; k < ss::kNumFx; ++k) a[(size_t) k] = k; setFxOrder (b, a); }
    l[(size_t) i].apply (*this);
    presetName = l[(size_t) i].category + " / " + l[(size_t) i].name;
    bump();
}

bool SLCRProcessor::saveUserPreset (const juce::String& nameIn)
{
    const auto name = juce::File::createLegalFileName (nameIn.trim()).replace ("&", "and");
    if (name.isEmpty()) return false;
    juce::ValueTree root ("SLCRPRESET");
    {
        const juce::ScopedLock l (stateLock);
        root.appendChild (apvts.copyState(), nullptr);
        root.appendChild (modelToTree(), nullptr);
    }
    auto f = SLCRSettings::presetsFolder().getChildFile (name + ".slcrpreset");
    if (auto xml = root.createXml()) {
        if (! xml->writeTo (f)) return false;
        presetName = "User / " + name;
        bump();
        return true;
    }
    return false;
}

bool SLCRProcessor::loadUserPreset (const juce::File& f)
{
    auto xml = juce::XmlDocument::parse (f);
    if (xml == nullptr) return false;
    const auto root = juce::ValueTree::fromXml (*xml);
    if (! root.hasType ("SLCRPRESET")) return false;
    const juce::ScopedLock l (stateLock);
    pushUndo();
    const auto params = root.getChildWithName (apvts.state.getType());
    if (params.isValid()) {
        // keep the plugin-wide pitch/output; take everything else
        const float keepPitch = getParam ("pitch"), keepOut = getParam ("outGain");
        apvts.replaceState (params);
        setParam ("pitch", keepPitch); setParam ("outGain", keepOut);
    }
    treeToModel (root.getChildWithName ("MODEL"));
    clampEventsToSlices();
    presetName = "User / " + f.getFileNameWithoutExtension();
    pushSeq();
    return true;
}

// ================================================================ drag to DAW
juce::File SLCRProcessor::renderPatternToFile()
{
    std::shared_ptr<ss::Content> c;
    ss::SeqState s;
    ss::GlobalParams gp;
    {
        const juce::ScopedLock l (stateLock);
        c = contentPtr; s = seqState; gp = snapshotParams();
    }
    if (! c || c->slices.empty() || s.pattern.events.empty()) return {};
    const double rate = sr > 0 ? sr : 44100.0, bpm = uiBpm.load() > 0 ? uiBpm.load() : 120.0;
    const int block = 512;
    auto e = std::make_unique<ss::Engine>();
    e->prepare (rate, block);
    e->setContent (c);
    for (size_t i = 0; i < c->samples.size() && i < (size_t) ss::kMaxSamples; ++i) {
        const auto& lv = engine.live[i];
        e->live[i].pitch = lv.pitch.load(); e->live[i].gainDb = lv.gainDb.load(); e->live[i].bpm = lv.bpm.load();
        e->live[i].stretch = lv.stretch.load(); e->live[i].mute = lv.mute.load(); e->live[i].solo = lv.solo.load();
    }
    e->setSeq (s);
    e->params = gp;
    const double beats = s.pattern.bars * 4.0;
    const int passFrames = (int) std::lround (beats * 60.0 / bpm * rate);
    juce::AudioBuffer<float> out (2, passFrames);
    std::vector<float> L ((size_t) block), R ((size_t) block);
    // one pass to fill effect tails, then the pass we keep: it loops seamlessly
    for (int pass = 0; pass < 2; ++pass) {
        for (int pos = 0; pos < passFrames; pos += block) {
            const int n = std::min (block, passFrames - pos);
            ss::Transport t; t.playing = true; t.bpm = bpm; t.ppq = (pass * passFrames + pos) * bpm / 60.0 / rate;
            e->process (L.data(), R.data(), n, t, nullptr, 0);
            if (pass == 1) { out.copyFrom (0, pos, L.data(), n); out.copyFrom (1, pos, R.data(), n); }
        }
    }
    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("SLCR");
    dir.createDirectory();
    auto f = dir.getChildFile ("SLCR " + juce::String (juce::roundToInt (bpm)) + " BPM " + juce::Time::getCurrentTime().formatted ("%H%M%S") + ".wav");
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os (std::make_unique<juce::FileOutputStream> (f).release());
    if (auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
        w->writeFromAudioSampleBuffer (out, 0, passFrames);
    else return {};
    return f;
}

juce::AudioProcessorEditor* SLCRProcessor::createEditor() { return new SLCREditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SLCRProcessor(); }
