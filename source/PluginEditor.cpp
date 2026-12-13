#include "PluginEditor.h"

using namespace juce;

static const char* kAudioWildcard = "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg";

SLCREditor::SLCREditor (SLCRProcessor& p)
    : AudioProcessorEditor (p), proc (p),
      pitch (p.apvts, "pitch", "Pitch", true), out (p.apvts, "outGain", "Output", true)
{
    const float savedScale = jlimit (0.6f, 1.6f, proc.editorScale.load()); // read before setResizable() can resize us
    content.setLookAndFeel (&look);
    addAndMakeVisible (content);
    content.setBounds (0, 0, W, H);

    logo.setTooltip (slcrhelp::helpFor ("ui.logo"));
    logo.onClick = [this] { showLogoMenu(); };
    load.setTooltip (slcrhelp::helpFor ("ui.load"));
    load.onClick = [this] { openLoadDialog(); };
    library.setTooltip (slcrhelp::helpFor ("ui.library"));
    library.onClick = [this] { showLibraryMenu(); };
    presetBtn.setTooltip (slcrhelp::helpFor ("ui.preset"));
    presetBtn.onClick = [this] { showPresetMenu(); };
    savePreset.setTooltip (slcrhelp::helpFor ("ui.savePreset"));
    savePreset.onClick = [this] { askPresetName(); };
    undoBtn.setTooltip (slcrhelp::helpFor ("ui.undo"));
    redoBtn.setTooltip (slcrhelp::helpFor ("ui.redo"));
    undoBtn.onClick = [this] { proc.undo(); syncAll(); };
    redoBtn.onClick = [this] { proc.redo(); syncAll(); };
    randomize.setTooltip (slcrhelp::helpFor ("ui.randomize"));
    randomize.onClick = [this] { proc.randomizeAll(); syncAll(); };
    shSamples.setTooltip (slcrhelp::helpFor ("ui.shuffleSamples"));
    shSamples.onClick = [this] { proc.shuffleSamples(); syncAll(); };
    shSlices.setTooltip (slcrhelp::helpFor ("ui.shuffleSlices"));
    shSlices.onClick = [this] { proc.shuffleSlices(); syncAll(); };
    play.setTooltip (slcrhelp::helpFor ("ui.play"));
    play.onClick = [this] { proc.previewPlaying = ! proc.previewPlaying.load(); };
    help.setTooltip (slcrhelp::helpFor ("ui.help"));
    help.setClickingTogglesState (true);
    help.onClick = [this] { setHelp (help.getToggleState()); };
    logo.setColour (TextButton::textColourOffId, pal::accent);

    for (auto* c : std::initializer_list<Component*> { &logo, &load, &library, &presetBtn, &savePreset, &undoBtn, &redoBtn, &play, &randomize,
                                                       &shSamples, &shSlices, &drag, &pitch, &out, &help, &samplePanel, &wheel, &seqPage, &keyPage, &fxPage, &message })
        content.addAndMakeVisible (c);
    samplePanel.onLoadRequest = [this] { openLoadDialog(); };

    const char* pages[] = { "Sequence", "Keyboard", "Effects" };
    for (int i = 0; i < 3; ++i) {
        pageBtn[i].setButtonText (pages[i]);
        pageBtn[i].setClickingTogglesState (true);
        pageBtn[i].setRadioGroupId (5150);
        pageBtn[i].onClick = [this, i] { showPage (i); };
        content.addAndMakeVisible (pageBtn[i]);
    }
    message.setFont (pal::font (14.0f, true));
    message.setColour (Label::textColourId, pal::accent2);
    message.setJustificationType (Justification::centredRight);

    layout();
    pageBtn[0].setToggleState (true, dontSendNotification);
    showPage (0);
    help.setToggleState (SLCRSettings::helpTips(), dontSendNotification);
    setHelp (help.getToggleState());

    setResizable (true, true);
    getConstrainer()->setFixedAspectRatio ((double) W / H);
    setResizeLimits (W * 6 / 10, H * 6 / 10, W * 16 / 10, H * 16 / 10);
    setSize (roundToInt (W * savedScale), roundToInt (H * savedScale));
    sizeReady = true;
    setWantsKeyboardFocus (true);
    syncAll();
    startTimerHz (30);
}

SLCREditor::~SLCREditor()
{
    stopTimer();
    tips.reset();
    content.setLookAndFeel (nullptr);
}

void SLCREditor::layout()
{
    // ---- top bar
    auto bar = Rectangle<int> (12, 4, W - 24, 76);
    auto btn = [&] (Component& c, int w, int gap = 6) { c.setBounds (bar.removeFromLeft (w).withSizeKeepingCentre (w, 36)); bar.removeFromLeft (gap); };
    btn (logo, 70); btn (load, 66); btn (library, 78, 14);
    btn (presetBtn, 200); btn (savePreset, 58, 14);
    btn (undoBtn, 58); btn (redoBtn, 58, 14);
    play.setBounds (bar.removeFromLeft (56).withSizeKeepingCentre (56, 44)); bar.removeFromLeft (14);
    btn (randomize, 98); btn (shSamples, 80); btn (shSlices, 68, 14);
    help.setBounds (bar.removeFromRight (36).withSizeKeepingCentre (36, 36)); bar.removeFromRight (8);
    out.setBounds (bar.removeFromRight (80)); bar.removeFromRight (2);
    pitch.setBounds (bar.removeFromRight (80)); bar.removeFromRight (10);
    drag.setBounds (bar.withSizeKeepingCentre (bar.getWidth(), 36));

    // ---- loops + wheel
    samplePanel.setBounds (12, 86, 880, 400);
    wheel.setBounds (902, 86, W - 914, 400);

    // ---- pages
    for (int i = 0; i < 3; ++i) pageBtn[i].setBounds (12 + i * 128, 494, 122, 34);
    message.setBounds (420, 494, W - 432, 34);
    const auto pageArea = Rectangle<int> (12, 532, W - 24, H - 544);
    seqPage.setBounds (pageArea);
    keyPage.setBounds (pageArea);
    fxPage.setBounds (pageArea);
}

void SLCREditor::showPage (int p)
{
    page = jlimit (0, 2, p);
    for (int i = 0; i < 3; ++i) pageBtn[i].setToggleState (i == page, dontSendNotification);
    seqPage.setVisible (page == 0);
    keyPage.setVisible (page == 1);
    fxPage.setVisible (page == 2);
}

void SLCREditor::paint (Graphics& g)
{
    g.fillAll (pal::bg);
}

void SLCREditor::resized()
{
    const float scale = (float) getWidth() / (float) W;
    content.setTransform (AffineTransform::scale (scale));
    if (sizeReady) proc.editorScale = scale;
}

void SLCREditor::setHelp (bool on)
{
    if (on && tips == nullptr) tips = std::make_unique<TooltipWindow> (this, 450);
    if (! on) tips.reset();
    SLCRSettings::setHelpTips (on);
}

void SLCREditor::syncAll()
{
    samplePanel.sync();
    seqPage.sync();
    keyPage.repaint();
    wheel.repaint();
    presetBtn.setButtonText (proc.presetName.isNotEmpty() ? proc.presetName : String ("Presets"));
    undoBtn.setEnabled (proc.canUndo());
    redoBtn.setEnabled (proc.canRedo());
    shSamples.setEnabled (proc.numSamples() > 1);
}

void SLCREditor::flashMessage (const String& m)
{
    message.setText (m, dontSendNotification);
    messageTicks = 30 * 5;
}

void SLCREditor::timerCallback()
{
    const int v = proc.stateVersion.load();
    if (v != seenVersion) { seenVersion = v; syncAll(); }
    play.setToggleState (proc.uiPlaying.load(), dontSendNotification);
    samplePanel.tick();
    wheel.tick();
    if (page == 0) seqPage.tick();
    if (page == 1 && proc.uiPlaying.load()) keyPage.tick();
    if (page == 2) fxPage.tick();
    if (messageTicks > 0 && --messageTicks == 0) message.setText ({}, dontSendNotification);
}

bool SLCREditor::keyPressed (const KeyPress& k)
{
    const auto mods = k.getModifiers();
    if (! mods.isCommandDown()) return false;
    const int c = k.getKeyCode();
    if ((c == 'Z' || c == 'z') && mods.isShiftDown()) { proc.redo(); syncAll(); return true; }
    if (c == 'Z' || c == 'z') { proc.undo(); syncAll(); return true; }
    if (c == 'Y' || c == 'y') { proc.redo(); syncAll(); return true; }
    return false;
}

// ---------------------------------------------------------------- loading
bool SLCREditor::isInterestedInFileDrag (const StringArray& files)
{
    for (auto& f : files) if (File (f).hasFileExtension (kAudioWildcard)) return true;
    return false;
}

void SLCREditor::filesDropped (const StringArray& files, int, int) { loadFiles (files); }

void SLCREditor::loadFiles (const StringArray& files)
{
    StringArray errors;
    for (auto& f : files) {
        const File file (f);
        if (! file.hasFileExtension (kAudioWildcard)) continue;
        const auto err = proc.loadSample (file);
        if (err.isNotEmpty()) errors.add (err);
    }
    if (! errors.isEmpty()) flashMessage (errors.joinIntoString ("  -  "));
    syncAll();
}

void SLCREditor::openLoadDialog()
{
    chooser = std::make_unique<FileChooser> ("Load loops", SLCRSettings::samplesFolder(), kAudioWildcard);
    Component::SafePointer<SLCREditor> sp (this);
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::canSelectMultipleItems,
                          [sp] (const FileChooser& fc) {
                              if (sp == nullptr) return;
                              StringArray names;
                              for (auto& f : fc.getResults()) names.add (f.getFullPathName());
                              sp->loadFiles (names);
                          });
}

void SLCREditor::showLibraryMenu()
{
    const auto root = SLCRSettings::samplesFolder();
    libraryFiles = root.findChildFiles (File::findFiles, true, kAudioWildcard);
    libraryFiles.sort();
    if (libraryFiles.size() > 400) libraryFiles.removeRange (400, libraryFiles.size());
    PopupMenu m;
    std::map<String, PopupMenu> folders;
    for (int i = 0; i < libraryFiles.size(); ++i) {
        const auto& f = libraryFiles.getReference (i);
        const auto folder = f.getParentDirectory() == root ? String() : f.getParentDirectory().getRelativePathFrom (root);
        if (folder.isEmpty()) m.addItem (1 + i, f.getFileNameWithoutExtension(), proc.numSamples() < ss::kMaxSamples);
        else folders[folder].addItem (1 + i, f.getFileNameWithoutExtension(), proc.numSamples() < ss::kMaxSamples);
    }
    for (auto& kv : folders) m.addSubMenu (kv.first, kv.second);
    if (libraryFiles.isEmpty()) m.addItem (-1, "No loops yet: put audio files in Documents/SLCR/Samples", false);
    m.addSeparator();
    m.addItem (100000, "Open the Samples folder");
    Component::SafePointer<SLCREditor> sp (this);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&library), [sp] (int r) { if (sp != nullptr) sp->libraryMenuResult (r); });
}

void SLCREditor::libraryMenuResult (int r)
{
    if (r == 100000) { SLCRSettings::samplesFolder().startAsProcess(); return; }
    if (r > 0 && r <= libraryFiles.size()) loadFiles ({ libraryFiles[r - 1].getFullPathName() });
}

// ---------------------------------------------------------------- presets
void SLCREditor::showPresetMenu()
{
    PopupMenu m;
    const auto& fp = SLCRProcessor::factoryPresets();
    std::vector<String> cats;
    for (auto& p : fp) if (std::find (cats.begin(), cats.end(), p.category) == cats.end()) cats.push_back (p.category);
    for (auto& c : cats) {
        PopupMenu sub;
        for (int i = 0; i < (int) fp.size(); ++i) if (fp[(size_t) i].category == c) sub.addItem (1 + i, fp[(size_t) i].name, proc.numSlices() > 0);
        m.addSubMenu (c, sub);
    }
    userPresetFiles = SLCRSettings::presetsFolder().findChildFiles (File::findFiles, false, "*.slcrpreset");
    userPresetFiles.sort();
    PopupMenu user;
    for (int i = 0; i < userPresetFiles.size(); ++i) user.addItem (1000 + i, userPresetFiles[i].getFileNameWithoutExtension());
    if (userPresetFiles.isEmpty()) user.addItem (-1, "None saved yet", false);
    m.addSubMenu ("User", user);
    m.addSeparator();
    m.addItem (5000, "Save current as preset...");
    if (proc.numSlices() == 0) m.addSectionHeader ("Load a loop first: presets build the sequence from its slices");
    Component::SafePointer<SLCREditor> sp (this);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&presetBtn), [sp] (int r) { if (sp != nullptr) sp->presetMenuResult (r); });
}

void SLCREditor::presetMenuResult (int r)
{
    if (r <= 0) return;
    if (r == 5000) { askPresetName(); return; }
    if (r >= 1000 && r - 1000 < userPresetFiles.size()) proc.loadUserPreset (userPresetFiles[r - 1000]);
    else if (r < 1000) proc.applyFactoryPreset (r - 1);
    syncAll();
}

void SLCREditor::askPresetName()
{
    nameWindow = std::make_unique<AlertWindow> ("Save preset", "Name (letters, numbers, spaces):", MessageBoxIconType::NoIcon, this);
    nameWindow->setLookAndFeel (&look);
    nameWindow->addTextEditor ("name", proc.presetName.fromLastOccurrenceOf ("/ ", false, false));
    nameWindow->addButton ("Save", 1, KeyPress (KeyPress::returnKey));
    nameWindow->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
    Component::SafePointer<SLCREditor> sp (this);
    nameWindow->enterModalState (true, ModalCallbackFunction::create ([sp] (int r) {
        if (sp == nullptr || sp->nameWindow == nullptr) return;
        const auto name = sp->nameWindow->getTextEditorContents ("name").removeCharacters ("/\\&:*?\"<>|");
        if (r == 1 && name.trim().isNotEmpty()) {
            if (sp->proc.saveUserPreset (name)) sp->flashMessage ("Saved preset " + name.trim());
            else sp->flashMessage ("Couldn't save the preset");
        }
        sp->nameWindow.reset();
        sp->syncAll();
    }), false);
}

// ---------------------------------------------------------------- logo menu
void SLCREditor::showLogoMenu()
{
    PopupMenu m, size;
    for (int pct : { 70, 85, 100, 120, 140 }) size.addItem (100 + pct, String (pct) + "%");
    m.addSubMenu ("Window size", size);
    m.addItem (2, "Use this size for new windows");
    m.addItem (3, "Hover help", true, help.getToggleState());
    m.addSeparator();
    m.addItem (4, "Open the SLCR folder");
    Component::SafePointer<SLCREditor> sp (this);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&logo), [sp] (int r) { if (sp != nullptr) sp->logoMenuResult (r); });
}

void SLCREditor::logoMenuResult (int r)
{
    if (r > 100) setSize (roundToInt (W * (r - 100) / 100.0f), roundToInt (H * (r - 100) / 100.0f));
    else if (r == 2) { SLCRSettings::setDefaultScale ((float) getWidth() / (float) W); flashMessage ("New windows will open at this size"); }
    else if (r == 3) { help.setToggleState (! help.getToggleState(), dontSendNotification); setHelp (help.getToggleState()); }
    else if (r == 4) { SLCRSettings::folder().createDirectory(); SLCRSettings::folder().startAsProcess(); }
}
