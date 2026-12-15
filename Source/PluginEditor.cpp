#include "PluginEditor.h"

using namespace juce;
namespace L = neon::layout;

static Colour sliceColour (int i) { return neon::bandColour (i); }
static constexpr int waveH = 270;   // waveform part of the main window; the slice strip fills the rest

String SpudEditor::noteName (int note)
{
    static const char* n[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return String (n[note % 12]) + String (note / 12);
}

static String keyText (int k) { return spud::keyName (k % 12, k >= 12); }

// ---------------------------------------------------------------- small controls
Knob::Knob (const String& n, double min, double max, double step, std::function<String (double)> t) : name (n), text (std::move (t))
{
    slider.setRange (min, max, step);
    slider.setDoubleClickReturnValue (true, jlimit (min, max, 0.0));
    slider.onValueChange = [this] { repaint(); };
    addAndMakeVisible (slider);
}

void Knob::resized() { slider.setBounds (getLocalBounds().reduced (0, 16)); }

void Knob::paint (Graphics& g)
{
    g.setFont (neon::font (10.5f, true));
    g.setColour (neon::textDim);
    g.drawText (name.toUpperCase(), getLocalBounds().removeFromTop (15), Justification::centred);
    g.setFont (neon::font (11.5f));
    g.setColour (isEnabled() ? neon::text : neon::textOff);
    g.drawText (text ? text (slider.getValue()) : String (slider.getValue()), getLocalBounds().removeFromBottom (16), Justification::centred);
}

void DragOut::paint (Graphics& g)
{
    neon::drawGlassButton (g, getLocalBounds().toFloat(), isEnabled() ? neon::ButtonLook::normal : neon::ButtonLook::dim, neon::violet,
                           isMouseOver(), isMouseButtonDown());
    auto r = getLocalBounds().reduced (8, 0);
    // three grip dots say "drag me"
    for (int i = 0; i < 3; ++i)
    {
        g.setColour (neon::textFaint);
        g.fillEllipse ((float) r.getX(), (float) (getHeight() / 2 - 6 + i * 5), 2.4f, 2.4f);
        g.fillEllipse ((float) r.getX() + 4, (float) (getHeight() / 2 - 6 + i * 5), 2.4f, 2.4f);
    }
    g.setFont (neon::font (12.0f, true));
    g.setColour (isEnabled() ? neon::textSoft : neon::textOff);
    g.drawText (text, r.withTrimmedLeft (10), Justification::centred);
}

void DragOut::mouseDrag (const MouseEvent& e)
{
    if (dragging || e.getDistanceFromDragStart() < 6) return;
    dragging = true;
    const auto f = makeFile();
    if (auto* ed = findParentComponentOfClass<SpudEditor>(); ed != nullptr && f.existsAsFile()) ed->dragOut (f, this);
}

void DragOut::mouseUp (const MouseEvent& e)
{
    if (! dragging && e.mouseWasClicked())
        if (const auto f = makeFile(); f.existsAsFile()) f.revealToUser();
}

// ---------------------------------------------------------------- editor
SpudEditor::SpudEditor (SpudProcessor& p)
    : AudioProcessorEditor (&p), proc (p),
      midiOut ("MIDI", [this] { return proc.exportMidi(); }),
      wavOut ("Print", [this] { return proc.exportWholeWav(); }),
      kGain ("Gain", -24, 12, 0.1, [] (double v) { return String (v, 1) + " dB"; }),
      kFilter ("Filter", -1, 1, 0.01, [] (double v) { return std::abs (v) < 0.01 ? String ("Off") : (v < 0 ? "LP " : "HP ") + String (roundToInt (std::abs (v) * 100)) + "%"; }),
      kAttack ("Attack", 0, 500, 0.1, [] (double v) { return String (v, v < 10 ? 1 : 0) + " ms"; }),
      kRelease ("Release", 1, 2000, 0.1, [] (double v) { return String (v, v < 10 ? 1 : 0) + " ms"; }),
      kSemis ("Pitch", -24, 24, 1, [] (double v) { return (v > 0 ? "+" : "") + String ((int) v) + " st"; }),
      kCents ("Fine", -100, 100, 1, [] (double v) { return (v > 0 ? "+" : "") + String ((int) v) + " ct"; }),
      kTarget ("Tempo", 40, 250, 0.01, nullptr),
      kShift ("Key shift", -24, 24, 1, [] (double v) { return (v > 0 ? "+" : "") + String ((int) v) + " st"; }),
      kOut ("Gain", -24, 12, 0.1, [] (double v) { return String (v, 1) + " dB"; }),
      aTarget (p.apvts, params::targetBpm, kTarget.slider), aShift (p.apvts, params::keyShift, kShift.slider),
      aOut (p.apvts, params::gain, kOut.slider), aSync (p.apvts, params::sync, syncBtn)
{
    setLookAndFeel (&lnf);
    kTarget.text = [this] (double v)
    {
        const bool synced = proc.apvts.getRawParameterValue (params::sync)->load() > 0.5f && std::abs (proc.targetBpm() - v) > 0.001;
        return String (synced ? proc.targetBpm() : v, 1) + (synced ? " host" : " BPM");
    };
    kGain.slider.setDoubleClickReturnValue (true, 0.0);
    kAttack.slider.setSkewFactorFromMidPoint (30.0);
    kRelease.slider.setSkewFactorFromMidPoint (100.0);
    kRelease.slider.setDoubleClickReturnValue (true, 30.0);
    kAttack.slider.setDoubleClickReturnValue (true, 1.0);
    kTarget.slider.setDoubleClickReturnValue (true, 120.0);

    addAndMakeVisible (glass);
    glass.addAndMakeVisible (header);
    for (auto* b : { &loadBtn, &sliceBtn, &clearBtn, &snapBtn, &keysBtn, &assignBtn, &undoBtn, &redoBtn, &settingsBtn, &stemsBtn }) glass.addAndMakeVisible (b);
    glass.addAndMakeVisible (syncBtn);
    glass.addAndMakeVisible (midiOut);
    glass.addAndMakeVisible (wavOut);
    midiOut.setTooltip ("Drag the chop into the piano roll: one note per slice, in the original order. Click to show the file.");
    wavOut.setTooltip ("Print the whole file at the current tempo and key to Documents/Spud Samples. Click to print and show it, or drag it straight into the DAW.");
    syncBtn.setTooltip ("Follow the DAW's tempo");
    stemsBtn.setTooltip ("Split the file into vocals, drums, bass and melody, then turn each on or off. Runs in the background.");
    glass.addAndMakeVisible (wave);
    glass.addAndMakeVisible (strip);
    for (auto* k : { &kGain, &kFilter, &kAttack, &kRelease, &kSemis, &kCents }) strip.addAndMakeVisible (k);
    for (auto* b : { &revBtn, &modeBtn, &polyBtn, &cutBtn, &noteBtn }) strip.addAndMakeVisible (b);
    glass.addAndMakeVisible (pads);
    glass.addAndMakeVisible (info);
    for (auto* b : { &halfBtn, &doubleBtn, &tapBtn, &bpmEditBtn, &keyBtn }) info.addAndMakeVisible (b);
    for (auto* k : { &kTarget, &kShift, &kOut }) info.addAndMakeVisible (k);

    loadBtn.onClick = [this]
    {
        chooser = std::make_unique<FileChooser> ("Load a sample", proc.file, "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3;*.m4a;*.aac;*.wma;*.caf");
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& fc)
        {
            if (fc.getResult().existsAsFile()) { proc.loadFile (fc.getResult()); wave.zoomAll(); selected = 0; }
        });
    };
    sliceBtn.onClick = [this] { showAutoSliceMenu(); };
    snapBtn.onClick = [this] { showSnapMenu(); };
    clearBtn.onClick = [this] { proc.clearSlices(); select (0); };
    assignBtn.onClick = [this] { proc.autoAssign(); };
    keysBtn.onClick = [this] { showKeysMenu(); };
    settingsBtn.onClick = [this] { showSettingsMenu(); };
    stemsBtn.onClick = [this] { stemsClicked(); };
    undoBtn.onClick = [this] { proc.undo(); };
    redoBtn.onClick = [this] { proc.redo(); };

    // slice strip
    auto bindKnob = [this] (Knob& k, std::function<void (Slice&, float)> set)
    {
        k.slider.onDragStart = [this] { proc.pushUndo(); };
        k.slider.onValueChange = [this, &k, set]
        {
            k.repaint();
            if (selected >= 0 && selected < (int) proc.slices.size())
                sliceEdited ([&] (Slice& s) { set (s, (float) k.slider.getValue()); });
        };
    };
    bindKnob (kGain, [] (Slice& s, float v) { s.gain = v; });
    bindKnob (kFilter, [] (Slice& s, float v) { s.filter = v; });
    bindKnob (kAttack, [] (Slice& s, float v) { s.attack = v; });
    bindKnob (kRelease, [] (Slice& s, float v) { s.release = v; });
    bindKnob (kSemis, [] (Slice& s, float v) { s.semis = v; });
    bindKnob (kCents, [] (Slice& s, float v) { s.cents = v; });
    revBtn.onClick = [this] { proc.pushUndo(); sliceEdited ([] (Slice& s) { s.reverse = ! s.reverse; }); };
    modeBtn.onClick = [this] { proc.pushUndo(); sliceEdited ([] (Slice& s) { s.oneShot = ! s.oneShot; }); };
    polyBtn.onClick = [this] { proc.pushUndo(); sliceEdited ([] (Slice& s) { s.poly = ! s.poly; }); };
    revBtn.setTooltip ("Play this slice backwards");
    modeBtn.setTooltip ("One-shot plays the whole slice; Gate plays while the key is held");
    polyBtn.setTooltip ("Poly lets hits overlap; off, a new hit cuts the last one");
    cutBtn.setTooltip ("Slices in the same cut group stop each other (like open and closed hats)");
    noteBtn.setTooltip ("The key that plays this slice. Click, then play a key to assign it");
    cutBtn.onClick = [this]
    {
        PopupMenu m;
        m.addItem (1, "Off", true, selected < (int) proc.slices.size() && proc.slices[(size_t) selected].cutGroup == 0);
        for (int i = 1; i <= 8; ++i) m.addItem (1 + i, "Group " + String (i), true, selected < (int) proc.slices.size() && proc.slices[(size_t) selected].cutGroup == i);
        m.addSeparator();
        m.addItem (20, "Put every slice in this slice's group");
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&cutBtn).withMinimumWidth (170), [this] (int r)
        {
            if (r <= 0 || selected >= (int) proc.slices.size()) return;
            proc.pushUndo();
            if (r == 20) { for (auto& s : proc.slices) s.cutGroup = proc.slices[(size_t) selected].cutGroup; proc.edited(); }
            else sliceEdited ([r] (Slice& s) { s.cutGroup = r - 1; });
        });
    };
    noteBtn.onClick = [this] { startLearn (selected, false); };

    // tempo and key
    halfBtn.onClick = [this] { proc.bpmOverride = proc.sourceBpm() * 0.5; proc.edited(); };
    doubleBtn.onClick = [this] { proc.bpmOverride = proc.sourceBpm() * 2.0; proc.edited(); };
    tapBtn.onClick = [this]
    {
        const double now = Time::getMillisecondCounterHiRes();
        if (! taps.empty() && now - taps.back() > 2000) taps.clear();
        taps.push_back (now);
        if (taps.size() > 5) taps.erase (taps.begin());
        if (taps.size() >= 3) { proc.bpmOverride = 60000.0 * (double) (taps.size() - 1) / (taps.back() - taps.front()); proc.edited(); }
    };
    bpmEditBtn.onClick = [this] { editBpm(); };
    keyBtn.onClick = [this] { showKeyMenu(); };
    halfBtn.setTooltip ("The file's tempo is half that");
    doubleBtn.setTooltip ("The file's tempo is double that");
    tapBtn.setTooltip ("Tap along to set the file's tempo");
    bpmEditBtn.setTooltip ("Type the file's tempo");
    keyBtn.setTooltip ("Set the file's key if the detected one is wrong");
    kShift.slider.onValueChange = [this] { kShift.repaint(); info.repaint(); };

    proc.onChanged = [this] { refresh(); };
    neon::passKeysToHost (*this);
    setWantsKeyboardFocus (false);
    lightsOn = proc.source != nullptr;
    light = lightsOn ? 1.0f : 0.0f;
    const float sc = (float) neon::globalSettings().getDoubleValue ("uiScale", 1.0);
    int idx = 2;
    for (int i = 0; i < (int) neon::scales.size(); ++i) if (std::abs (neon::scales[(size_t) i] - sc) < 0.01f) idx = i;
    setUiScaleIndex (idx);
    refresh();
    lastLearnCount = proc.lastNoteCount;
    lastTick = Time::getMillisecondCounter();
    startTimerHz (30);
}

SpudEditor::~SpudEditor()
{
    stopTimer();
    proc.onChanged = nullptr;
    setLookAndFeel (nullptr);
}

void SpudEditor::setUiScaleIndex (int i)
{
    i = jlimit (0, (int) neon::scales.size() - 1, i);
    scale = neon::scales[(size_t) i];
    neon::globalSettings().setValue ("uiScale", (double) scale);
    neon::globalSettings().saveIfNeeded();
    setSize (roundToInt (L::width * scale), roundToInt (L::height * scale));
    resized();
}

void SpudEditor::resized()
{
    glass.setBounds (0, 0, L::width, L::height);
    glass.setTransform (AffineTransform::scale (scale));
    header.setBounds (0, L::headerCentre - 30, L::width, 60);
    // header buttons, right-aligned to the window edge
    int x = L::meter.getRight();
    const int y = L::headerCentre - 15;
    auto place = [&] (Component& c, int w) { x -= w; c.setBounds (x, y, w, 30); x -= 8; };
    place (settingsBtn, 76);
    place (wavOut, 66);
    place (midiOut, 64);
    place (stemsBtn, 70);
    place (syncBtn, 70);
    x -= 10;
    place (redoBtn, 54);
    place (undoBtn, 54);
    place (assignBtn, 90);
    place (keysBtn, 56);
    place (snapBtn, 56);
    place (clearBtn, 58);
    place (sliceBtn, 90);
    place (loadBtn, 60);

    wave.setBounds (L::analyzer.withHeight (waveH));
    strip.setBounds (L::analyzer.withTrimmedTop (waveH));
    layoutStrip();
    pads.setBounds (L::dock);
    info.setBounds (L::meter);
    halfBtn.setBounds (8, 84, 34, 24);
    doubleBtn.setBounds (46, 84, 34, 24);
    tapBtn.setBounds (84, 84, 38, 24);
    bpmEditBtn.setBounds (126, 84, 36, 24);
    keyBtn.setBounds (8, 190, 154, 26);
    kTarget.setBounds (4, 248, 80, 96);
    kShift.setBounds (86, 248, 80, 96);
    kOut.setBounds (62, 432, 100, 100);
}

void SpudEditor::layoutStrip()
{
    auto r = strip.getLocalBounds().reduced (12, 6);
    for (auto* k : { &kGain, &kFilter, &kAttack, &kRelease, &kSemis, &kCents }) k->setBounds (r.removeFromLeft (76));
    r.removeFromLeft (16);
    const int w = (r.getWidth() - 16) / 3;
    auto row1 = r.removeFromTop (r.getHeight() / 2).withSizeKeepingCentre (r.getWidth(), 30);
    auto row2 = r.withSizeKeepingCentre (r.getWidth(), 30);
    revBtn.setBounds (row1.removeFromLeft (w)); row1.removeFromLeft (8);
    modeBtn.setBounds (row1.removeFromLeft (w)); row1.removeFromLeft (8);
    polyBtn.setBounds (row1);
    cutBtn.setBounds (row2.removeFromLeft (w)); row2.removeFromLeft (8);
    noteBtn.setBounds (row2.removeFromLeft (w * 2 + 8));
}

void SpudEditor::paint (Graphics& g) { g.fillAll (neon::page); }

void SpudEditor::dragOut (const File& f, Component* from)
{
    // a slice dragged out and let go over the plugin would otherwise load that slice in place of the whole file
    draggingOut = true;
    DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, from,
                                                          [safe = SafePointer<SpudEditor> (this)] { if (safe) safe->draggingOut = false; });
}

void SpudEditor::filesDropped (const StringArray& files, int, int)
{
    if (files.isEmpty() || draggingOut) return;
    proc.loadFile (File (files[0]));
    wave.zoomAll();
    selected = 0;
}

void SpudEditor::select (int s)
{
    selected = jlimit (0, jmax (0, (int) proc.slices.size() - 1), s);
    pads.page = selected / PadRow::perPage;
    loadSlice();
    wave.repaint();
    pads.repaint();
    strip.repaint();
}

void SpudEditor::refresh()
{
    selected = jlimit (0, jmax (0, (int) proc.slices.size() - 1), selected);
    const int pagesNeeded = jmax (1, ((int) proc.slices.size() + PadRow::perPage - 1) / PadRow::perPage);
    pads.page = jlimit (0, pagesNeeded - 1, pads.page);
    loadSlice();
    undoBtn.setEnabled (proc.canUndo());
    redoBtn.setEnabled (proc.canRedo());
    const bool has = proc.source != nullptr;
    for (Component* c : std::initializer_list<Component*> { &sliceBtn, &clearBtn, &assignBtn, &midiOut, &wavOut, &stemsBtn, &halfBtn, &doubleBtn, &tapBtn, &bpmEditBtn, &keyBtn })
        c->setEnabled (has);
    glass.repaint();
}

void SpudEditor::loadSlice()
{
    const bool ok = selected >= 0 && selected < (int) proc.slices.size() && proc.source != nullptr;
    for (Component* c : std::initializer_list<Component*> { &kGain, &kFilter, &kAttack, &kRelease, &kSemis, &kCents, &revBtn, &modeBtn, &polyBtn, &cutBtn, &noteBtn })
        c->setEnabled (ok);
    if (! ok) return;
    const auto& s = proc.slices[(size_t) selected];
    auto set = [] (Knob& k, double v) { k.slider.setValue (v, dontSendNotification); k.repaint(); };
    set (kGain, s.gain); set (kFilter, s.filter); set (kAttack, s.attack); set (kRelease, s.release); set (kSemis, s.semis); set (kCents, s.cents);
    revBtn.setToggleState (s.reverse, dontSendNotification);
    modeBtn.setButtonText (s.oneShot ? "One-shot" : "Gate");
    polyBtn.setToggleState (s.poly, dontSendNotification);
    cutBtn.setButtonText (s.cutGroup == 0 ? String ("Cut: off") : "Cut group " + String (s.cutGroup));
    noteBtn.setButtonText (learning == selected ? String ("Play a key...") : "Key " + noteName (s.note) + "  (click to learn)");
    noteBtn.setToggleState (learning == selected, dontSendNotification);
}

void SpudEditor::sliceEdited (std::function<void (Slice&)> f)
{
    if (selected < 0 || selected >= (int) proc.slices.size()) return;
    f (proc.slices[(size_t) selected]);
    proc.edited();
}

void SpudEditor::startLearn (int s, bool all)
{
    if (s < 0 || s >= (int) proc.slices.size()) return;
    learning = s;
    learnAll = all;
    lastLearnCount = proc.lastNoteCount;
    select (s);
}

void SpudEditor::editBpm()
{
    auto* w = new AlertWindow ("File tempo", "The file's tempo in BPM:", MessageBoxIconType::NoIcon, this);
    w->setLookAndFeel (&lnf);
    w->addTextEditor ("bpm", String (proc.sourceBpm(), 2));
    w->addButton ("Set", 1, KeyPress (KeyPress::returnKey));
    w->addButton ("Use detected", 2);
    w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
    SafePointer<SpudEditor> safe (this);
    w->enterModalState (true, ModalCallbackFunction::create ([safe, w] (int r)
    {
        if (safe == nullptr || r == 0) return;
        const double v = w->getTextEditorContents ("bpm").getDoubleValue();
        safe->proc.bpmOverride = r == 2 ? 0.0 : (v >= 20 && v <= 400 ? v : safe->proc.bpmOverride);
        safe->proc.edited();
    }), true);
}

void SpudEditor::stemsClicked()
{
    if (proc.stemPhase() != SpudProcessor::StemPhase::idle) { proc.cancelStems(); return; }
    if (proc.stemsReady())
    {
        PopupMenu m;
        m.addItem (1, "Print stems (each one that's on)");
        m.addItem (2, "All stems on");
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&stemsBtn).withMinimumWidth (190), [this] (int r)
        {
            if (r == 1) if (const auto f = proc.printStems(); f.existsAsFile()) f.revealToUser();
            if (r == 2) for (int s = 0; s < SpudProcessor::numStems; ++s) proc.setStemOn (s, true);
        });
        return;
    }
    // warn about the wait (and the one-time download) before starting
    const double secs = proc.stemSecondsEstimate();
    const String wait = secs < 90 ? "about " + String (jmax (10, roundToInt (secs / 10) * 10)) + " seconds"
                                  : "about " + String (roundToInt (secs / 60)) + " minutes";
    String msg = "Splitting this file into vocals, drums, bass and melody takes " + wait
               + " on a laptop CPU. It runs in the background, so you can keep working, and it's saved so it only happens once per file.";
    if (! SpudProcessor::stemModelInstalled())
        msg << "\n\nThe first time, Spud Sampler also downloads the 166 MB stem model (HTDemucs).";
    auto* w = new AlertWindow ("Separate stems", msg, MessageBoxIconType::NoIcon, this);
    w->setLookAndFeel (&lnf);
    w->addButton ("Separate", 1, KeyPress (KeyPress::returnKey));
    w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
    SafePointer<SpudEditor> safe (this);
    w->enterModalState (true, ModalCallbackFunction::create ([safe] (int r)
    {
        if (safe != nullptr && r == 1) safe->proc.separateStems();
    }), true);
}

void SpudEditor::showKeyMenu()
{
    PopupMenu m;
    m.addItem (100, "Use detected (" + String (spud::keyName (proc.key.tonic, proc.key.minor)) + ")", true, proc.keyOverride < 0);
    PopupMenu maj, min;
    for (int k = 0; k < 12; ++k)
    {
        maj.addItem (1 + k, keyText (k), true, proc.keyOverride == k);
        min.addItem (13 + k, keyText (12 + k), true, proc.keyOverride == 12 + k);
    }
    m.addSubMenu ("Major", maj);
    m.addSubMenu ("Minor", min);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&keyBtn).withMinimumWidth (170), [this] (int r)
    {
        if (r == 100) proc.keyOverride = -1;
        else if (r > 0) proc.keyOverride = r - 1;
        info.repaint();
    });
}

void SpudEditor::showAutoSliceMenu()
{
    PopupMenu m;
    m.addSectionHeader ("By transients");
    m.addItem (1, "Dull (phrases)");
    m.addItem (2, "Medium (words)");
    m.addItem (3, "Sharp (syllables)");
    m.addItem (40, "Only the zoomed-in part", true, proc.sliceInView);
    m.addSectionHeader ("By grid");
    const double beats[] = { 0.25, 0.5, 1, 2, 4, 8, 16 };
    const char* names[] = { "1/16 note", "1/8 note", "1 beat", "2 beats", "1 bar", "2 bars", "4 bars" };
    for (int i = 0; i < 7; ++i) m.addItem (10 + i, names[i]);
    m.addSeparator();
    m.addItem (30, "One slice (clear markers)");
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&sliceBtn).withMinimumWidth (170), [this, beats] (int r)
    {
        if (r == 40) { proc.sliceInView = ! proc.sliceInView; return; }
        if (r >= 1 && r <= 3)
        {
            const auto view = proc.sliceInView && wave.zoomed() ? wave.visibleRange() : Range<int> (0, proc.frames());
            proc.autoSlice ((float) (r - 1) * 0.5f, view.getStart(), view.getEnd());
        }
        else if (r >= 10 && r < 17) proc.gridSlice (beats[r - 10]);
        else if (r == 30) proc.clearSlices();
        select (0);
    });
}

void SpudEditor::showSnapMenu()
{
    PopupMenu m;
    m.addItem (1, "Snap to zero crossings", true, proc.snapZero);
    m.addItem (2, "Snap to beat grid (1/16)", true, proc.snapGrid);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&snapBtn).withMinimumWidth (170), [this] (int r)
    {
        if (r == 1) proc.snapZero = ! proc.snapZero;
        if (r == 2) proc.snapGrid = ! proc.snapGrid;
    });
}

void SpudEditor::showKeysMenu()
{
    PopupMenu m;
    m.addSectionHeader ("Map slices to");
    m.addItem (1, "All keys", true, proc.keyMap == KeyMap::allKeys);
    m.addItem (2, "White keys", true, proc.keyMap == KeyMap::whiteKeys);
    m.addItem (3, "Black keys", true, proc.keyMap == KeyMap::blackKeys);
    PopupMenu start;
    for (int oct = 1; oct <= 8; ++oct) start.addItem (100 + oct * 12, "From " + noteName (oct * 12), true, proc.startNote == oct * 12);
    m.addSubMenu ("Starting key (" + noteName (proc.startNote) + ")", start);
    m.addSeparator();
    m.addItem (20, "Mono: one slice at a time", true, proc.monoMode.load());
    m.addItem (10, "Assign by playing: every slice in turn");
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&keysBtn).withMinimumWidth (170), [this] (int r)
    {
        if (r <= 0) return;
        if (r == 10) { startLearn (0, true); return; }
        if (r == 20) { proc.monoMode = ! proc.monoMode; return; }
        proc.pushUndo();
        if (r >= 100) proc.startNote = r - 100;
        else proc.keyMap = (KeyMap) (r - 1);
        proc.remap();
        proc.edited();
    });
}

void SpudEditor::showSettingsMenu()
{
    PopupMenu m, themes, sizes;
    for (int t = 0; t < neon::themeNames.size(); ++t) themes.addItem (1 + t, neon::themeNames[t], true, theme() == t);
    for (int i = 0; i < (int) neon::scales.size(); ++i) sizes.addItem (10 + i, neon::scaleNames[i], true, std::abs (neon::scales[(size_t) i] - scale) < 0.01f);
    m.addSubMenu ("Theme", themes);
    m.addSubMenu ("Size", sizes);
    m.addItem (20, "Neon pumps on loud peaks", true, neon::globalSettings().getBoolValue ("pump", true));
    m.addSeparator();
    m.addItem (30, "Open the Spud Samples folder");
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&settingsBtn).withMinimumWidth (170), [this] (int r)
    {
        auto& gs = neon::globalSettings();
        if (r >= 1 && r <= 2) { gs.setValue ("theme", r - 1); gs.saveIfNeeded(); glass.repaint(); }
        if (r >= 10 && r < 20) MessageManager::callAsync ([safe = SafePointer<SpudEditor> (this), r] { if (safe != nullptr) safe->setUiScaleIndex (r - 10); });
        if (r == 20) { gs.setValue ("pump", ! gs.getBoolValue ("pump", true)); gs.saveIfNeeded(); }
        if (r == 30) SpudProcessor::exportsFolder().startAsProcess();
    });
}

void SpudEditor::showSliceMenu (int s)
{
    if (s < 0 || s >= (int) proc.slices.size()) return;
    select (s);
    PopupMenu m;
    m.addItem (1, "Assign key by playing");
    m.addItem (2, "Reverse", true, proc.slices[(size_t) s].reverse);
    m.addItem (4, "Export this slice as WAV");
    m.addSeparator();
    m.addItem (3, "Delete marker", s > 0);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&wave).withMousePosition().withMinimumWidth (170), [this, s] (int r)
    {
        if (s >= (int) proc.slices.size()) return;
        if (r == 1) startLearn (s, false);
        if (r == 2) { proc.pushUndo(); proc.slices[(size_t) s].reverse = ! proc.slices[(size_t) s].reverse; proc.edited(); }
        if (r == 4) { if (auto f = proc.exportSliceWav (s); f.existsAsFile()) f.revealToUser(); }
        if (r == 3 && s > 0)
        {
            proc.pushUndo();
            proc.slices.erase (proc.slices.begin() + s);
            proc.remap();
            proc.edited();
            select (s - 1);
        }
    });
}

void SpudEditor::timerCallback()
{
    const auto now = Time::getMillisecondCounter();
    const float dt = jlimit (0.001f, 0.2f, (float) (now - lastTick) / 1000.0f);
    lastTick = now;

    // learn: the next key played goes to the slice being learned
    if (learning >= 0 && proc.lastNoteCount != lastLearnCount)
    {
        lastLearnCount = proc.lastNoteCount;
        if (learning < (int) proc.slices.size())
        {
            proc.pushUndo();
            proc.slices[(size_t) learning].note = proc.lastNote;
            const int next = learnAll && learning + 1 < (int) proc.slices.size() ? learning + 1 : -1;
            learning = next;
            if (next >= 0) select (next);
            proc.edited();
        }
        else learning = -1;
    }

    // lights follow the file: off with none, a short flicker when one loads
    const bool any = proc.source != nullptr;
    if (any != lightsOn) { lightsOn = any; lightTime = 0.0; }
    const float before = light;
    if (lightTime < 1.0)
    {
        lightTime += dt;
        const float t = (float) lightTime;
        if (lightsOn)
        {
            if (t < 0.14f) light = 0.55f * t / 0.14f;
            else if (t < 0.17f) light = 0.55f - (0.17f * (t - 0.14f) / 0.03f);
            else if (t < 0.40f) light = 0.38f + 0.62f * (t - 0.17f) / 0.23f;
            else { light = 1.0f; lightTime = 1.0; }
        }
        else { light = jmax (0.0f, 1.0f - t / 0.25f); if (t >= 0.25f) lightTime = 1.0; }
    }
    else light = lightsOn ? 1.0f : 0.0f;

    const float pk = proc.takeOutputPeak();
    const float k = jlimit (0.0f, 1.0f, (Decibels::gainToDecibels (pk, -100.0f) + 6.0f) / 6.0f);
    env = jmax (k, env * std::exp (-dt / 0.3f));
    pump = neon::globalSettings().getBoolValue ("pump", true) ? env * 0.7f : 0.0f;
    info.meter = jmax (pk, info.meter * std::exp (-dt / 0.25f));

    if (std::abs (light - before) > 0.0005f || std::abs (pump - lastPump) > 0.01f) { glass.repaint(); lastPump = pump; }
    else { info.repaint(); }
    stemsBtn.setButtonText (proc.stemPhase() != SpudProcessor::StemPhase::idle ? "Cancel" : "Stems");
    wave.repaint();
    pads.repaint();
    kTarget.repaint();
}

// ---------------------------------------------------------------- glass
const SpudEditor::Glass::Cache& SpudEditor::Glass::sized (Graphics& g)
{
    const float ps = jlimit (0.25f, 4.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    const int t = jlimit (0, 1, ed.theme());
    if (std::abs (ps - cache.ps) > 0.001f || t != cache.theme)
    {
        cache.ps = ps; cache.theme = t;
        const int w = roundToInt (L::width * ps), h = roundToInt (L::height * ps);
        auto fit = [w, h] (const Image& src) { return src.rescaled (w, h, Graphics::highResamplingQuality); };
        cache.off = fit (neon::panelImage (t, 0));
        cache.rest = fit (neon::panelImage (t, 1));
        cache.peak = fit (neon::panelImage (t, 2));
        if (cache.ovOff.getWidth() != w) { cache.ovOff = fit (neon::overlayImage (false)); cache.ovOn = fit (neon::overlayImage (true)); }
    }
    return cache;
}

void SpudEditor::Glass::blit (Graphics& g, const Image& img, float alpha) const
{
    if (alpha <= 0.002f || ! img.isValid()) return;
    g.setOpacity (jlimit (0.0f, 1.0f, alpha));
    g.drawImageTransformed (img, AffineTransform::scale (1.0f / cache.ps));
    g.setOpacity (1.0f);
}

void SpudEditor::Glass::paint (Graphics& g)
{
    const auto& c = sized (g);
    g.setOpacity (1.0f);
    g.drawImageTransformed (c.off, AffineTransform::scale (1.0f / c.ps));
    blit (g, c.rest, ed.light * 0.88f);
    blit (g, c.peak, ed.light * ed.pump * 0.88f);
}

void SpudEditor::Glass::paintOverChildren (Graphics& g)
{
    const auto& c = sized (g);
    blit (g, c.ovOff, 1.0f - ed.light);
    blit (g, c.ovOn, ed.light);
}

void SpudEditor::Header::paint (Graphics& g)
{
    // logo: brushed metal letters pressed into the glass (shadow on the upper lip, light catching the lower one),
    // with the neon tube's violet reflected along the bottom of the metal
    GlyphArrangement ga;
    ga.addLineOfText (neon::font (27.0f, true), "Spud Sampler", 104.0f, getHeight() * 0.5f + 10.0f);
    Path logo;
    ga.createPath (logo);
    const auto b = logo.getBounds();
    g.setColour (Colours::black.withAlpha (0.28f));                       // the recess cut into the glass
    g.strokePath (logo, PathStrokeType (4.0f, PathStrokeType::curved, PathStrokeType::rounded));
    g.setColour (Colours::white.withAlpha (0.30f));                       // lower lip catches the light
    g.fillPath (logo, AffineTransform::translation (0.6f, 1.8f));
    g.setColour (Colours::black.withAlpha (0.85f));                       // upper lip in shadow
    g.fillPath (logo, AffineTransform::translation (-0.4f, -1.5f));
    const float glow = ed.light * (0.55f + 0.45f * ed.pump);
    ColourGradient metal (Colour (0xfff7f5ff), 0, b.getY(), Colour (0xff5d5870).interpolatedWith (neon::violet, 0.55f * glow), 0, b.getBottom(), false);
    metal.addColour (0.42, Colour (0xffc9c4d8));
    metal.addColour (0.50, Colour (0xff77728a));                         // the horizon line of polished metal
    metal.addColour (0.58, Colour (0xffdcd6ea).interpolatedWith (neon::core, 0.25f * glow));
    g.setGradientFill (metal);
    g.fillPath (logo);
    // fine brushed grain across the letters
    {
        Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (logo);
        g.setColour (Colours::white.withAlpha (0.07f));
        for (float y = b.getY(); y < b.getBottom(); y += 1.5f) g.drawHorizontalLine ((int) y, b.getX(), b.getRight());
        g.setColour (Colours::black.withAlpha (0.10f));
        for (float y = b.getY() + 0.75f; y < b.getBottom(); y += 3.0f) g.drawHorizontalLine ((int) y, b.getX(), b.getRight());
    }
    g.setColour (Colours::black.withAlpha (0.45f));
    g.strokePath (logo, PathStrokeType (0.6f));

    g.setFont (neon::font (12.0f));
    g.setColour (neon::textFaint);
    g.drawText (ed.proc.file.getFileName(), (int) b.getRight() + 20, 0, jmax (0, ed.loadBtn.getX() - 12 - ((int) b.getRight() + 20)), getHeight(), Justification::centredLeft, true);
}

// ---------------------------------------------------------------- tempo, key and output column
void SpudEditor::Info::paint (Graphics& g)
{
    auto& p = ed.proc;
    const bool has = p.source != nullptr;
    auto label = [&] (const String& t, int y)
    {
        g.setFont (neon::font (10.5f, true));
        g.setColour (neon::textDim);
        g.drawText (t, 10, y, 150, 14, Justification::centredLeft);
    };
    label ("FILE TEMPO", 10);
    g.setFont (neon::font (34.0f, true));
    g.setColour (has ? neon::text : neon::textOff);
    g.drawText (has ? String (p.sourceBpm(), 1) : String ("--"), 10, 24, 150, 40, Justification::centredLeft);
    g.setFont (neon::font (11.0f));
    g.setColour (neon::textFaint);
    g.drawText (! has ? String ("BPM") : (p.bpmOverride > 0 ? String ("BPM, set by you") : String ("BPM, detected")), 10, 62, 150, 16, Justification::centredLeft);

    label ("FILE KEY", 122);
    g.setFont (neon::font (20.0f, true));
    g.setColour (has ? neon::text : neon::textOff);
    g.drawText (has ? keyText (p.sourceKey()) : String ("--"), 10, 136, 150, 28, Justification::centredLeft);
    g.setFont (neon::font (11.0f));
    g.setColour (neon::textFaint);
    if (has)
        g.drawText (String (spud::camelot (p.sourceKey() % 12, p.sourceKey() >= 12)) + "  \xc2\xb7  "
                        + (p.keyOverride >= 0 ? String ("set by you") : String (roundToInt (p.key.confidence * 100)) + "% sure"),
                    10, 164, 150, 16, Justification::centredLeft);

    label ("PLAY AT", 228);
    if (has)
    {
        const int shift = (int) p.apvts.getRawParameterValue (params::keyShift)->load();
        const int k = p.sourceKey();
        g.setFont (neon::font (11.5f));
        g.setColour (neon::textMid);
        g.drawText ("in " + keyText ((k % 12 + shift % 12 + 24) % 12 + (k >= 12 ? 12 : 0)), 86, 344, 80, 16, Justification::centred);
        g.drawText (String (p.slices.size()) + (p.slices.size() == 1 ? " slice" : " slices"), 4, 344, 80, 16, Justification::centred);
    }

    label ("OUTPUT", 392);
    // vertical meter, -48..+6 dB, rose and hatched above 0 dB (as in Potato EQ)
    auto bar = Rectangle<float> (22, 414, 14, 122);
    g.setColour (Colours::white.withAlpha (0.06f));
    g.fillRoundedRectangle (bar, 4);
    const float db = Decibels::gainToDecibels (meter, -100.0f);
    const float frac = jlimit (0.0f, 1.0f, (db + 48.0f) / 54.0f);
    auto lvl = bar.withTop (bar.getBottom() - bar.getHeight() * frac);
    const float zeroY = bar.getBottom() - bar.getHeight() * (48.0f / 54.0f);
    g.setColour (neon::violet);
    g.fillRoundedRectangle (lvl.withTop (jmax (lvl.getY(), zeroY)), 3);
    if (lvl.getY() < zeroY)
    {
        auto over = lvl.withBottom (zeroY);
        g.setColour (neon::rose);
        g.fillRect (over);
        g.setColour (Colours::black.withAlpha (0.35f));
        for (float y = over.getY(); y < over.getBottom(); y += 4) g.drawLine (over.getX(), y + 3, over.getRight(), y, 1.0f);
    }
    g.setColour (neon::hairline);
    g.drawHorizontalLine ((int) zeroY, bar.getX() - 3, bar.getRight() + 3);
}

// ---------------------------------------------------------------- waveform
float WaveView::toX (double s) const
{
    const double len = viewLen > 0 ? viewLen : (double) jmax (1, ed.proc.frames());
    return (float) ((s - viewStart) / len * getWidth());
}

double WaveView::toSample (float x) const
{
    const double len = viewLen > 0 ? viewLen : (double) jmax (1, ed.proc.frames());
    return jlimit (0.0, (double) ed.proc.frames(), viewStart + x / (double) getWidth() * len);
}

Range<int> WaveView::visibleRange() const
{
    return { (int) toSample (0.0f), (int) std::ceil (toSample ((float) getWidth())) };
}

int WaveView::markerNear (float x, float y) const
{
    if (y > 22) return -1;   // markers are grabbed by their handles along the top
    const auto& s = ed.proc.slices;
    for (int i = 1; i < (int) s.size(); ++i)
        if (std::abs (toX (s[(size_t) i].start) - x) < 7) return i;
    return -1;
}

static constexpr float scrollH = 14.0f;

// stem pills, left to right: vocals, drums, bass, melody (the model's indices are 3, 0, 1, 2)
static int stemFor (int pill) { static const int s[] = { 3, 0, 1, 2 }; return s[pill]; }
static const char* const stemLabel[] = { "VOX", "DRUMS", "BASS", "MELODY" };
static Colour stemColour (int pill) { static const int band[] = { 3, 1, 4, 2 }; return neon::bandColour (band[pill]); }   // rose, cyan, lime, amber

Rectangle<float> WaveView::stemPill (int i) const
{
    const auto r = getLocalBounds().toFloat().withTrimmedBottom (scrollH);
    const float w = 58, h = 18, gap = 6;
    return { r.getRight() - 8 - (4 - i) * (w + gap) + gap, r.getBottom() - h - 2, w, h };
}

Rectangle<float> WaveView::scrollTrack() const { return getLocalBounds().toFloat().removeFromBottom (scrollH).reduced (6, 3); }

Rectangle<float> WaveView::scrollThumb() const
{
    const auto t = scrollTrack();
    const double frames = jmax (1, ed.proc.frames()), len = viewLen > 0 ? viewLen : frames;
    const float w = jmax (28.0f, (float) (len / frames) * t.getWidth());
    return { t.getX() + (float) (viewStart / jmax (1.0, frames - len)) * (t.getWidth() - w), t.getY(), w, t.getHeight() };
}

void WaveView::scrollTo (float thumbX)
{
    const auto t = scrollTrack();
    const double frames = ed.proc.frames(), len = viewLen > 0 ? viewLen : frames;
    const float free = t.getWidth() - scrollThumb().getWidth();
    viewStart = free > 0 ? jlimit (0.0, jmax (0.0, frames - len), (double) ((thumbX - t.getX()) / free) * (frames - len)) : 0.0;
    repaint();
}

void WaveView::paint (Graphics& g)
{
    auto& p = ed.proc;
    const auto r = getLocalBounds().toFloat().withTrimmedBottom (scrollH);
    if (p.source == nullptr || p.isLoading())
    {
        g.setFont (neon::font (15.0f));
        g.setColour (neon::textMid);
        g.drawText (p.status.isNotEmpty() ? p.status : String ("Drop an audio file here, or click Load"), getLocalBounds(), Justification::centred);
        return;
    }
    const int frames = p.frames();
    const double sr = p.source->sr;
    const auto& s = p.slices;

    // slice regions
    for (size_t i = 0; i < s.size(); ++i)
    {
        const float x0 = toX (s[i].start), x1 = toX (sliceEnd (s, i, frames));
        if (x1 < 0 || x0 > r.getRight()) continue;
        g.setColour (sliceColour ((int) i).withAlpha ((int) i == ed.selected ? 0.20f : 0.07f));
        g.fillRect (Rectangle<float> (x0, 22, x1 - x0, r.getHeight() - 22));
    }
    // beat grid: bars brighter than beats
    const double beat = 60.0 / p.sourceBpm() * sr;
    if (toX (beat) - toX (0) > 6)
        for (double b = std::fmod (p.tempo.firstBeat * sr, beat), n = 0; b < frames; b += beat, ++n)
        {
            const float x = toX (b);
            if (x < 0 || x > r.getRight()) continue;
            g.setColour (neon::hairline.withMultipliedAlpha ((int) n % 4 == 0 ? 1.6f : 0.7f));
            g.drawVerticalLine ((int) x, 22, r.getBottom());
        }
    // waveform
    const float mid = 22 + (r.getHeight() - 22) * 0.5f, amp = (r.getHeight() - 30) * 0.5f;
    Path wavePath;
    const int w = getWidth();
    std::vector<float> col ((size_t) w);
    for (int x = 0; x < w; ++x)
    {
        const int a = (int) (toSample ((float) x) / SpudProcessor::peakStep), b = jmax (a + 1, (int) (toSample ((float) x + 1) / SpudProcessor::peakStep));
        float m = 0;
        for (int i = a; i < b && i < (int) p.peaks.size(); ++i) m = jmax (m, p.peaks[(size_t) i]);
        col[(size_t) x] = jmin (1.0f, m);
    }
    wavePath.startNewSubPath (0, mid);
    for (int x = 0; x < w; ++x) wavePath.lineTo ((float) x, mid - col[(size_t) x] * amp);
    for (int x = w - 1; x >= 0; --x) wavePath.lineTo ((float) x, mid + col[(size_t) x] * amp);
    wavePath.closeSubPath();
    g.setColour (neon::specLine.withAlpha (0.18f));
    g.strokePath (wavePath, PathStrokeType (3.0f));
    g.setGradientFill (ColourGradient (neon::specLine.withAlpha (0.85f), 0, mid - amp, neon::violet.withAlpha (0.55f), 0, mid, true));
    g.fillPath (wavePath);

    // markers with their keys, and playheads
    for (size_t i = 0; i < s.size(); ++i)
    {
        const float x = toX (s[i].start);
        if (x < -40 || x > r.getRight()) continue;
        const auto c = sliceColour ((int) i);
        g.setColour (c.withAlpha (0.9f));
        g.drawVerticalLine ((int) x, 4, r.getBottom());
        auto tag = Rectangle<float> (x, 4, 34, 16);
        g.setColour (c.withAlpha ((int) i == ed.selected ? 0.95f : 0.55f));
        g.fillRoundedRectangle (tag, 3);
        g.setColour (Colour (0xff100a1c));
        g.setFont (neon::font (10.5f, true));
        g.drawText (ed.learning == (int) i ? String ("...") : SpudEditor::noteName (s[i].note), tag, Justification::centred);
        if (i < 128)
            if (const float ph = p.playing[i].load(); ph >= 0)
            {
                const float px = x + (toX (sliceEnd (s, i, frames)) - x) * (s[i].reverse ? 1.0f - ph : ph);
                g.setColour (Colours::white);
                g.drawVerticalLine ((int) px, 22, r.getBottom());
            }
    }
    // hint line, or what the stems are doing
    const auto phase = p.stemPhase();
    auto hint = r.toNearestInt().removeFromBottom (18).withTrimmedLeft (8);
    g.setFont (neon::font (11.0f));
    if (phase != SpudProcessor::StemPhase::idle)
    {
        const int pct = roundToInt (p.stemProgress() * 100);
        const String what = phase == SpudProcessor::StemPhase::downloading ? "Downloading the stem model" : phase == SpudProcessor::StemPhase::loading ? "Loading saved stems" : "Separating stems";
        auto bar = hint.toFloat().withTrimmedRight (8).removeFromBottom (3);
        g.setColour (Colours::white.withAlpha (0.06f));
        g.fillRoundedRectangle (bar, 1.5f);
        g.setColour (neon::violet);
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * p.stemProgress()), 1.5f);
        g.setColour (neon::textMid);
        g.drawText (what + "  " + String (pct) + "%   (Cancel stops it)", hint.withTrimmedBottom (4), Justification::centredLeft);
    }
    else if (p.stemError.isNotEmpty())
    {
        g.setColour (neon::rose);
        g.drawText (p.stemError, hint, Justification::centredLeft);
    }
    else
    {
        g.setColour (neon::textFaint);
        g.drawText (p.stemsReady() ? "Click a stem to turn it on or off, right-click to solo it." :
                                     "Double-click to add a marker, drag its tab to move it, right-click for more. Scroll to zoom, drag the bar below to move.",
                    hint, Justification::centredLeft);
    }
    if (p.stemsReady())
        for (int i = 0; i < 4; ++i)
        {
            const int st = stemFor (i);
            const auto pill = stemPill (i);
            const auto c = stemColour (i);
            const bool on = p.stemOn[st];
            g.setColour (on ? c.withAlpha (0.22f) : Colours::white.withAlpha (0.04f));
            g.fillRoundedRectangle (pill, pill.getHeight() * 0.5f);
            g.setColour (on ? c.withAlpha (0.95f) : neon::hairline);
            g.drawRoundedRectangle (pill, pill.getHeight() * 0.5f, on ? 1.4f : 0.8f);
            g.setFont (neon::font (10.5f, true));
            g.setColour (on ? neon::text : neon::textOff);
            g.drawText (stemLabel[i], pill, Justification::centred);
        }

    // scrollbar: a glass track with a violet thumb showing the part in view
    const auto t = scrollTrack(), th = scrollThumb();
    g.setColour (Colours::white.withAlpha (0.05f));
    g.fillRoundedRectangle (t, t.getHeight() * 0.5f);
    g.setColour (neon::hairline);
    g.drawRoundedRectangle (t, t.getHeight() * 0.5f, 0.8f);
    const bool zoomed = viewLen > 0;
    g.setColour (neon::violet.withAlpha (grabX >= 0 ? 0.95f : zoomed ? 0.7f : 0.3f));
    g.fillRoundedRectangle (th, th.getHeight() * 0.5f);
    if (zoomed)
    {
        g.setColour (neon::violet.withAlpha (0.25f));
        g.drawRoundedRectangle (th.expanded (1.5f), th.getHeight() * 0.5f + 1.5f, 2.0f);
    }
}

void WaveView::mouseMove (const MouseEvent& e)
{
    if (e.position.y >= getHeight() - scrollH) { setMouseCursor (MouseCursor::NormalCursor); return; }
    setMouseCursor (markerNear ((float) e.x, (float) e.y) > 0 ? MouseCursor::LeftRightResizeCursor : MouseCursor::NormalCursor);
}

void WaveView::mouseDown (const MouseEvent& e)
{
    auto& p = ed.proc;
    if (p.source == nullptr) return;
    if (e.position.y >= getHeight() - scrollH)
    {   // scrollbar: grab the thumb, or jump so the thumb centres on the click
        const auto th = scrollThumb();
        grabX = th.contains (e.position.x, th.getCentreY()) ? e.position.x - th.getX() : th.getWidth() * 0.5f;
        scrollTo (e.position.x - grabX);
        return;
    }
    if (p.stemsReady())
        for (int i = 0; i < 4; ++i)
            if (stemPill (i).contains (e.position))
            {
                if (e.mods.isPopupMenu()) p.soloStem (stemFor (i));
                else p.setStemOn (stemFor (i), ! p.stemOn[stemFor (i)]);
                return;
            }
    const int s = p.sliceAt ((int) toSample ((float) e.x));
    if (e.mods.isPopupMenu()) { const int m = markerNear ((float) e.x, (float) e.y); ed.showSliceMenu (m > 0 ? m : s); return; }
    dragMarker = markerNear ((float) e.x, (float) e.y);
    if (dragMarker > 0) { p.pushUndo(); ed.select (dragMarker); return; }
    ed.select (s);
    if (s >= 0) { previewNote = p.slices[(size_t) s].note; p.keyboard.noteOn (1, previewNote, 0.85f); }
}

void WaveView::mouseDrag (const MouseEvent& e)
{
    auto& p = ed.proc;
    if (grabX >= 0) { scrollTo (e.position.x - grabX); return; }
    if (dragMarker <= 0 || dragMarker >= (int) p.slices.size()) return;
    const int lo = p.slices[(size_t) dragMarker - 1].start + 64;
    const int hi = dragMarker + 1 < (int) p.slices.size() ? p.slices[(size_t) dragMarker + 1].start - 64 : p.frames() - 64;
    p.slices[(size_t) dragMarker].start = jlimit (lo, jmax (lo, hi), p.snap ((int) toSample ((float) e.x)));
    repaint();
}

void WaveView::mouseUp (const MouseEvent&)
{
    if (grabX >= 0) { grabX = -1; repaint(); }
    if (dragMarker > 0) ed.proc.edited();
    dragMarker = -1;
    if (previewNote >= 0) ed.proc.keyboard.noteOff (1, previewNote, 0.0f);
    previewNote = -1;
}

void WaveView::mouseDoubleClick (const MouseEvent& e)
{
    if (ed.proc.source == nullptr || e.y < 22 || e.position.y >= getHeight() - scrollH) return;
    ed.proc.addMarker ((int) toSample ((float) e.x));
    ed.select (ed.proc.sliceAt (ed.proc.snap ((int) toSample ((float) e.x))));
}

void WaveView::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
{
    const int frames = ed.proc.frames();
    if (frames <= 0) return;
    const double len = viewLen > 0 ? viewLen : frames;
    if (std::abs (w.deltaX) > std::abs (w.deltaY) || e.mods.isShiftDown())
    {   // scroll sideways
        const double d = (std::abs (w.deltaX) > 0 ? -w.deltaX : -w.deltaY) * len * 0.5;
        viewStart = jlimit (0.0, jmax (0.0, frames - len), viewStart + d);
    }
    else
    {   // zoom around the mouse
        const double at = toSample ((float) e.x);
        const double newLen = jlimit (ed.proc.source->sr * 0.05, (double) frames, len * std::pow (0.5, w.deltaY * 2.0));
        viewStart = jlimit (0.0, jmax (0.0, frames - newLen), at - (at - viewStart) * newLen / len);
        viewLen = newLen >= frames ? 0 : newLen;
        if (viewLen == 0) viewStart = 0;
    }
    repaint();
}

// ---------------------------------------------------------------- pads
Rectangle<float> PadRow::padBounds (int slot) const
{
    auto r = getLocalBounds().toFloat().reduced (8, 10);
    r.removeFromLeft (26); r.removeFromRight (26);
    const float w = (r.getWidth() - 5.0f * (perPage - 1)) / perPage;
    return { r.getX() + (float) slot * (w + 5.0f), r.getY(), w, r.getHeight() };
}

int PadRow::padAt (Point<int> pt) const
{
    if (pt.x < 30) return -2;
    if (pt.x > getWidth() - 30) return -3;
    for (int i = 0; i < perPage; ++i)
        if (padBounds (i).contains (pt.toFloat()))
            return page * perPage + i < (int) ed.proc.slices.size() ? page * perPage + i : -1;
    return -1;
}

void PadRow::paint (Graphics& g)
{
    auto& p = ed.proc;
    const int n = (int) p.slices.size();
    const int pages = jmax (1, (n + perPage - 1) / perPage);
    for (int slot = 0; slot < perPage; ++slot)
    {
        const int i = page * perPage + slot;
        auto b = padBounds (slot);
        const bool used = i < n && p.source != nullptr;
        const auto c = sliceColour (i);
        const float ph = used && i < 128 ? p.playing[i].load() : -1.0f;
        neon::drawGlassButton (g, b, ! used ? neon::ButtonLook::dim : (i == ed.selected ? neon::ButtonLook::open : neon::ButtonLook::normal), c, false, false, 8.0f);
        if (! used) continue;
        if (ph >= 0)
        {   // lit while it plays
            g.setColour (c.withAlpha (0.45f * (1.0f - 0.6f * ph)));
            g.fillRoundedRectangle (b.reduced (2), 7);
        }
        g.setColour (c);
        g.fillRoundedRectangle (b.withHeight (4).reduced (6, 0).translated (0, 6), 2);
        g.setFont (neon::font (15.0f, true));
        g.setColour (neon::text);
        g.drawText (String (i + 1), b.withTrimmedTop (10).withHeight (30), Justification::centred);
        g.setFont (neon::font (11.0f));
        g.setColour (ed.learning == i ? c : neon::textDim);
        g.drawText (ed.learning == i ? String ("play...") : SpudEditor::noteName (p.slices[(size_t) i].note), b.withTrimmedBottom (8).removeFromBottom (18), Justification::centred);
    }
    g.setFont (neon::font (10.5f));
    g.setColour (neon::textFaint);
    g.drawText (String (page + 1) + "/" + String (pages), getWidth() - 30, getHeight() - 20, 26, 14, Justification::centred);
    g.setFont (neon::font (16.0f, true));
    g.setColour (page > 0 ? neon::textSoft : neon::textOff);
    g.drawText ("<", 4, 0, 26, getHeight(), Justification::centred);
    g.setColour (page + 1 < pages ? neon::textSoft : neon::textOff);
    g.drawText (">", getWidth() - 30, 0, 26, getHeight(), Justification::centred);
}

void PadRow::mouseDown (const MouseEvent& e)
{
    auto& p = ed.proc;
    down = padAt (e.getPosition());
    dragged = false;
    const int pages = jmax (1, ((int) p.slices.size() + perPage - 1) / perPage);
    if (down == -2) { page = jmax (0, page - 1); repaint(); return; }
    if (down == -3) { page = jmin (pages - 1, page + 1); repaint(); return; }
    if (down < 0) return;
    if (e.mods.isPopupMenu()) { ed.showSliceMenu (down); down = -1; return; }
    ed.select (down);
    downNote = p.slices[(size_t) down].note;
    p.keyboard.noteOn (1, downNote, 0.85f);
}

void PadRow::mouseDrag (const MouseEvent& e)
{   // dragging a pad out hands its slice to the host as a WAV
    if (down < 0 || dragged || e.getDistanceFromDragStart() < 8) return;
    dragged = true;
    if (const auto f = ed.proc.exportSliceWav (down); f.existsAsFile())
        ed.dragOut (f, this);
}

void PadRow::mouseUp (const MouseEvent&)
{
    if (downNote >= 0) ed.proc.keyboard.noteOff (1, downNote, 0.0f);
    downNote = -1;
    down = -1;
}
