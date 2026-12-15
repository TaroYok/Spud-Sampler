// End-to-end check: load a generated loop, wait for analysis and rendering, play slices over MIDI,
// round-trip the state, and save a screenshot of the editor. Run: spud_harness out.png
#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace juce;
static int failures = 0;
static void check (bool ok, const String& what) { if (! ok) { ++failures; std::printf ("FAIL %s\n", what.toRawUTF8()); } else std::printf ("ok   %s\n", what.toRawUTF8()); }

// 4 bars at 96 BPM in A minor: kick, hats, and an Am - Dm - Em - Am pad
static File makeLoop (int beats = 16, const String& name = "spud test loop 96bpm.wav")
{
    const double sr = 44100, bpm = 96, beat = 60 / bpm;
    const int n = (int) (beats * beat * sr);
    AudioBuffer<float> b (2, n);
    b.clear();
    const int chords[4][3] = { { 57, 60, 64 }, { 50, 53, 57 }, { 52, 55, 59 }, { 57, 60, 64 } };
    Random rnd (7);
    for (int i = 0; i < n; ++i)
    {
        const double t = i / sr, inBeat = std::fmod (t, beat), inHalf = std::fmod (t + beat / 2, beat);
        double v = 0.8 * std::exp (-inBeat * 30) * std::sin (2 * MathConstants<double>::pi * (50 + 100 * std::exp (-inBeat * 40)) * inBeat);
        if (inHalf < 0.03) v += 0.15 * std::exp (-inHalf * 150) * (rnd.nextFloat() * 2 - 1);
        for (int note : chords[(int) (t / (4 * beat)) % 4])
            v += 0.05 * std::sin (2 * MathConstants<double>::pi * 440 * std::pow (2.0, (note - 69) / 12.0) * t);
        b.setSample (0, i, (float) v);
        b.setSample (1, i, (float) v);
    }
    auto f = File::getSpecialLocation (File::tempDirectory).getChildFile (name);
    f.deleteFile();
    WavAudioFormat wav;
    std::unique_ptr<OutputStream> os (f.createOutputStream());
    std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (os.get(), sr, 2, 24, {}, 0));
    os.release();
    w->writeFromAudioSampleBuffer (b, 0, n);
    return f;
}

static bool waitFor (std::function<bool()> cond, int ms)
{
    for (int t = 0; t < ms && ! cond(); t += 20) MessageManager::getInstance()->runDispatchLoopUntil (20);
    return cond();
}

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui;
    const File out (argc > 1 ? File::getCurrentWorkingDirectory().getChildFile (argv[1]) : File::getCurrentWorkingDirectory().getChildFile ("spud.png"));
    const auto loop = makeLoop();
    {
        SpudProcessor p;
        p.setPlayConfigDetails (0, 2, 48000, 512);
        p.prepareToPlay (48000, 512);
        p.loadFile (loop);
        check (waitFor ([&] { return ! p.isLoading() && p.source != nullptr; }, 20000), "file loads");
        check (std::abs (p.tempo.bpm - 96) < 0.6, "tempo 96 detected as " + String (p.tempo.bpm, 2));
        check (p.key.tonic == 9 && p.key.minor, "key A minor detected as " + String (spud::keyName (p.key.tonic, p.key.minor)));
        check (p.slices.size() >= 8, String ((int) p.slices.size()) + " slices from the medium auto-slice");
        check (p.slices[0].note == 60 && p.slices[1].note == 61, "slices map up from middle C");
        check (waitFor ([&] { auto b = p.currentBank(); return b != nullptr && b->audio.size() == p.slices.size(); }, 20000), "slices rendered");

        // no host playhead here, so the Tempo knob (default 120) sets the target: 96 -> 120 BPM is 0.8 x as long
        const int len0 = sliceEnd (p.slices, 0, p.frames()) - p.slices[0].start;
        check (waitFor ([&] { auto b = p.currentBank(); return b && std::abs (b->audio[0]->frames() - len0 * p.sourceBpm() / 120.0) < 2; }, 20000), "slice 1 rendered at 120 BPM");
        p.apvts.getParameter (params::targetBpm)->setValueNotifyingHost (p.apvts.getParameterRange (params::targetBpm).convertTo0to1 (192.0f));
        check (waitFor ([&] { auto b = p.currentBank(); return b && std::abs (b->audio[0]->frames() - len0 * p.sourceBpm() / 192.0) < 2; }, 20000), "re-renders at 192 BPM");

        AudioBuffer<float> buf (2, 512);
        MidiBuffer midi;
        midi.addEvent (MidiMessage::noteOn (1, 60, (uint8) 110), 0);
        float peak = 0;
        for (int i = 0; i < 20; ++i) { p.processBlock (buf, midi); midi.clear(); peak = jmax (peak, buf.getMagnitude (0, 512)); }
        check (peak > 0.05f, "note 60 plays slice 1 (peak " + String (peak, 3) + ")");
        for (int i = 0; i < 400; ++i) p.processBlock (buf, midi);   // let everything ring out
        midi.addEvent (MidiMessage::noteOn (1, p.slices[1].note, (uint8) 110), 0);
        midi.addEvent (MidiMessage::noteOn (1, p.slices[2].note, (uint8) 110), 100);
        p.processBlock (buf, midi); midi.clear();
        const int poly = p.voicesPlaying();
        for (int i = 0; i < 400; ++i) p.processBlock (buf, midi);
        p.monoMode = true;
        midi.addEvent (MidiMessage::noteOn (1, p.slices[1].note, (uint8) 110), 0);
        midi.addEvent (MidiMessage::noteOn (1, p.slices[2].note, (uint8) 110), 100);
        p.processBlock (buf, midi); midi.clear();
        for (int i = 0; i < 2; ++i) p.processBlock (buf, midi);
        check (poly == 2 && p.voicesPlaying() == 1, "mono mode: a new hit cuts the last (" + String (poly) + " voices, then "
                                                     + String (p.voicesPlaying()) + ")");
        p.monoMode = false;

        p.gridSlice (1.0);
        check (p.slices.size() == 16, "grid of 1 beat gives " + String ((int) p.slices.size()) + " slices");
        p.keyMap = KeyMap::whiteKeys; p.remap();
        check (p.slices[1].note == 62 && p.slices[2].note == 64, "white-key mapping");
        p.undo();
        check (p.slices.size() > 17, "undo brings back the transient chop");
        p.redo();

        // re-slicing replaces every old marker; Clear and Auto-assign
        const auto chop = p.slices;
        p.autoSlice (1.0f);
        const auto sharp = p.slices;
        p.addMarker (p.frames() / 3 + 777);
        p.slices[1].note = 100;
        p.autoSlice (1.0f);
        bool same = p.slices.size() == sharp.size();
        for (size_t i = 0; same && i < sharp.size(); ++i) same = p.slices[i].start == sharp[i].start && p.slices[i].note == sharp[i].note;
        check (same, "re-slicing replaces hand-placed markers and keys (" + String ((int) p.slices.size()) + " slices)");
        // slicing only the zoomed-in part keeps every marker outside it
        {
            const int a = p.frames() / 4, b = p.frames() / 2;
            std::vector<int> outside;
            for (auto& x : sharp) if (x.start < a || x.start >= b) outside.push_back (x.start);
            p.autoSlice (0.0f, a, b);
            std::vector<int> nowOutside;
            int inside = 0;
            for (auto& x : p.slices) (x.start < a || x.start >= b ? nowOutside.push_back (x.start) : (void) ++inside);
            check (nowOutside == outside && inside > 0, "slicing the zoomed part keeps " + String ((int) outside.size())
                                                         + " markers outside it, " + String (inside) + " inside");
            p.undo();
        }
        p.autoSlice (0.0f);
        const auto dull = p.slices.size();
        check (dull < sharp.size(), "dull after sharp gives fewer slices: " + String ((int) dull));
        p.clearSlices();
        check (p.slices.size() == 1 && p.slices[0].start == 0, "Clear leaves one slice, the whole file");
        p.undo();
        check (p.slices.size() == dull, "undo brings back the slices Clear removed");
        auto expect = p.slices;
        assignNotes (expect, p.keyMap, p.startNote);
        p.slices[1].note = 100; p.slices[2].note = 30;
        p.autoAssign();
        check (p.slices[1].note == expect[1].note && p.slices[2].note == expect[2].note, "Auto-assign puts learned keys back in order");
        p.slices = chop;
        p.edited();

        const auto mid = p.exportMidi();
        MidiFile mf;
        FileInputStream in (mid);
        check (mid.existsAsFile() && mf.readFrom (in) && mf.getTrack (0)->getNumEvents() >= (int) p.slices.size() * 2, "MIDI drag-out file");
        check (p.exportSliceWav (1).existsAsFile(), "slice WAV export");
        const auto printed = p.exportWholeWav(), printed2 = p.exportWholeWav();
        check (printed.existsAsFile() && printed2.existsAsFile() && printed != printed2 && printed.getParentDirectory().getFileName() == "Spud Samples",
               "print to Spud Samples, no overwrite: " + printed.getFileName());
        printed.deleteFile(); printed2.deleteFile();

        MemoryBlock state;
        p.getStateInformation (state);
        SpudProcessor q;
        q.prepareToPlay (48000, 512);
        q.setStateInformation (state.getData(), (int) state.getSize());
        check (waitFor ([&] { return ! q.isLoading() && q.source != nullptr; }, 20000) && q.slices.size() == p.slices.size()
                   && q.slices[3].start == p.slices[3].start && q.keyMap == KeyMap::whiteKeys, "state round-trip");

        {   // stems: hand in fake ones (70 % drums, 10 % each of the rest), turn them on and off, solo, save, print
            auto part = [&] (float k)
            {
                auto a = std::make_shared<spud::Audio> (*p.source);
                for (auto& c : a->ch) for (auto& x : c) x *= k;
                return std::shared_ptr<const spud::Audio> (a);
            };
            const auto full = p.source;
            const float fullPeak = FloatVectorOperations::findMaximum (full->ch[0].data(), full->frames());
            p.installStems ({ part (0.7f), part (0.1f), part (0.1f), part (0.1f) });
            check (p.stemsReady() && p.source == full, "all stems on plays the file itself");
            p.setStemOn (0, false);
            const float noDrums = FloatVectorOperations::findMaximum (p.source->ch[0].data(), p.frames());
            check (std::abs (noDrums - 0.3f * fullPeak) < 0.01f, "drums off leaves 30 % (" + String (noDrums / fullPeak, 3) + ")");
            check (waitFor ([&] { auto b = p.currentBank(); return b && b->audio.size() == p.slices.size()
                                         && FloatVectorOperations::findMaximum (b->audio[0]->ch[0].data(), b->audio[0]->frames()) < 0.4f * fullPeak; }, 20000),
                   "slices re-render from the stem mix");
            p.soloStem (3);
            check (! p.stemOn[0] && ! p.stemOn[1] && ! p.stemOn[2] && p.stemOn[3], "right-click solos vocals");
            MemoryBlock st;
            p.getStateInformation (st);
            check (String::fromUTF8 ((const char*) st.getData() + 8, (int) st.getSize() - 8).contains ("stemOn=\"0001\""), "stems on/off saved with the project");
            const auto ps = p.printStems();
            check (ps.existsAsFile() && ps.getFileName().contains ("Vocals"), "Print stems writes the vocals: " + ps.getFileName());
            ps.deleteFile();
            p.soloStem (3);
            check (p.stemOn[0] && p.stemOn[1] && p.stemOn[2] && p.stemOn[3] && p.source == full, "solo again turns everything back on");
            check (p.stemSecondsEstimate() > 5 && p.stemSecondsEstimate() < 9, "time warning estimate " + String (p.stemSecondsEstimate(), 1) + " s for a 10 s file");

            // the whole job with the real model, when SPUD_STEM_MODEL points at it: separate, cache, and reload from the cache
            if (const char* m = std::getenv ("SPUD_STEM_MODEL"))
            {
                const auto models = File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("Spud Sampler/Models");
                models.createDirectory();
                File (m).copyFileTo (models.getChildFile ("htdemucs_fp16weights.onnx"));
                SpudProcessor r;
                r.loadFile (loop);
                waitFor ([&] { return ! r.isLoading() && r.source != nullptr; }, 20000);
                r.separateStems();
                check (waitFor ([&] { return r.stemsReady() || r.stemError.isNotEmpty(); }, 300000) && r.stemsReady(), "real separation: " + r.stemError);
                r.setStemOn (0, false);   // drums off: the kicks go, so the mix gets much quieter
                const float rest = FloatVectorOperations::findMaximum (r.source->ch[0].data(), r.frames());
                check (rest < 0.6f * fullPeak, "drums off removes the kicks (" + String (rest / fullPeak, 2) + " of the peak left)");
                SpudProcessor again;
                again.loadFile (loop);
                check (waitFor ([&] { return again.stemsReady(); }, 30000), "reloading the file brings its stems back from the cache");
            }
        }

        {   // a whole song: 4 minutes loads as one slice, plays at the project tempo, and prints straight from the render
            const auto song = makeLoop (384, "spud test song 96bpm.wav");
            SpudProcessor sp;
            sp.prepareToPlay (48000, 512);
            sp.loadFile (song);
            check (waitFor ([&] { return ! sp.isLoading() && sp.source != nullptr; }, 60000), "4-minute song loads");
            check (sp.slices.size() == 1 && std::abs (sp.tempo.bpm - 96) < 0.6, "song is one slice at " + String (sp.tempo.bpm, 2) + " BPM");
            check (waitFor ([&] { auto b = sp.currentBank(); return b && std::abs (b->audio[0]->frames() - sp.frames() * 96.0 / 120.0) < 4; }, 120000),
                   "song rendered at 120 BPM");
            const auto t0 = Time::getMillisecondCounter();
            const auto pf = sp.exportWholeWav();
            check (pf.existsAsFile() && Time::getMillisecondCounter() - t0 < 3000, "song prints in " + String (Time::getMillisecondCounter() - t0) + " ms");
            pf.deleteFile();
            song.deleteFile();
        }

        // screenshot: lights on, a slice selected (stems shown separately below)
        const auto keepStems = p.stemsReady();
        std::unique_ptr<AudioProcessorEditor> ed (p.createEditor());
        auto* e = dynamic_cast<SpudEditor*> (ed.get());
        {   // a slice dragged out and let go over the plugin must not load in place of the whole file
            const auto before = p.file;
            const auto n = p.slices.size();
            const auto f = p.exportSliceWav (2);
            e->draggingOut = true;
            e->filesDropped ({ f.getFullPathName() }, 10, 10);
            e->draggingOut = false;
            waitFor ([] { return false; }, 1500);   // a load would have landed by now
            check (p.file == before && p.slices.size() == n, "dropping our own dragged-out slice is ignored");
        }
        e->select (5);
        waitFor ([] { return false; }, 700);
        MidiBuffer hit;
        hit.addEvent (MidiMessage::noteOn (1, p.slices[5].note, (uint8) 110), 0);
        p.processBlock (buf, hit);
        e->repaint();
        waitFor ([] { return false; }, 100);
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
        out.deleteFile();
        FileOutputStream os (out);
        PNGImageFormat().writeImageToStream (img, os);
        check (out.getSize() > 10000, "screenshot " + out.getFullPathName());

        // more screenshots: the other theme, zoomed in on a few slices, and an empty plugin with the lights off
        auto shoot = [] (Component& c, const String& suffix, const File& base)
        {
            const auto f = base.getSiblingFile (base.getFileNameWithoutExtension() + "-" + suffix + ".png");
            f.deleteFile();
            FileOutputStream s (f);
            PNGImageFormat().writeImageToStream (c.createComponentSnapshot (c.getLocalBounds(), true, 2.0f), s);
        };
        const int theme = neon::globalSettings().getIntValue ("theme", 0);
        neon::globalSettings().setValue ("theme", 1);
        ed->repaint();
        waitFor ([] { return false; }, 100);
        shoot (*ed, "pearl", out);
        neon::globalSettings().setValue ("theme", theme);
        e->waveView().zoom (0, p.frames() / 4.0);   // the first bar
        e->select (3);
        waitFor ([] { return false; }, 100);
        shoot (*ed, "zoomed", out);
        auto& wv = e->waveView();
        wv.scrollTo (wv.scrollTrack().getRight());
        check (std::abs (wv.viewFirstSample() - p.frames() * 0.75) < 2, "scrollbar to the right end shows the last bar");
        wv.scrollTo (wv.scrollTrack().getX() + (wv.scrollTrack().getWidth() * 0.75f) * 0.5f);
        check (std::abs (wv.viewFirstSample() - p.frames() * 0.375) < p.frames() * 0.01, "scrollbar halfway shows the middle");
        waitFor ([] { return false; }, 100);
        shoot (*ed, "scrolled", out);
        // a dropdown drawn with the plugin's look, as JUCE draws a menu window
        {
            auto& lf = ed->getLookAndFeel();
            struct It { const char* text; bool sep, header, ticked, hasSub, hi, on; };
            const It items[] = { { "By transients", false, true, false, false, false, true },
                                 { "Dull (phrases)", false, false, false, false, false, true },
                                 { "Medium (words)", false, false, false, false, true, true },
                                 { "Sharp (syllables)", false, false, false, false, false, true },
                                 { "Only the zoomed-in part", false, false, true, false, false, true },
                                 { "", true, false, false, false, false, true },
                                 { "Grid", false, false, false, true, false, true },
                                 { "Delete marker", false, false, false, false, false, false } };
            const int w = 220, bdr = lf.getPopupMenuBorderSize();
            int h = 2 * bdr;
            for (auto& it : items) { int iw = 0, ih = 0; lf.getIdealPopupMenuItemSize (it.text, it.sep, 24, iw, ih); h += ih; }
            Image img (Image::ARGB, w * 2, h * 2, true);
            Graphics g (img);
            g.addTransform (AffineTransform::scale (2.0f));
            lf.drawPopupMenuBackground (g, w, h);
            int y = bdr;
            for (auto& it : items)
            {
                int iw = 0, ih = 0; lf.getIdealPopupMenuItemSize (it.text, it.sep, 24, iw, ih);
                const Rectangle<int> r (bdr, y, w - 2 * bdr, ih);
                if (it.header) lf.drawPopupMenuSectionHeader (g, r, it.text);
                else lf.drawPopupMenuItem (g, r, it.sep, it.on, it.hi, it.ticked, it.hasSub, it.text, {}, nullptr, nullptr);
                y += ih;
            }
            const auto f = out.getSiblingFile (out.getFileNameWithoutExtension() + "-menu.png");
            f.deleteFile();
            FileOutputStream ms (f);
            PNGImageFormat().writeImageToStream (img, ms);
            check (f.getSize() > 1000, "menu drawing " + f.getFileName());
        }
        {   // stems split, with drums off
            auto part = [&] (float k)
            {
                auto a = std::make_shared<spud::Audio> (*p.source);
                for (auto& c : a->ch) for (auto& x : c) x *= k;
                return std::shared_ptr<const spud::Audio> (a);
            };
            if (! keepStems) p.installStems ({ part (0.7f), part (0.1f), part (0.1f), part (0.1f) });
            e->waveView().zoomAll();
            p.setStemOn (0, false);
            waitFor ([] { return false; }, 300);
            shoot (*ed, "stems", out);
            p.setStemOn (0, true);
        }
        SpudProcessor empty;
        std::unique_ptr<AudioProcessorEditor> ed2 (empty.createEditor());
        waitFor ([] { return false; }, 100);
        shoot (*ed2, "empty", out);
    }
    std::printf (failures ? "%d check(s) failed\n" : "all checks passed\n", failures);
    return failures ? 1 : 0;
}
