#pragma once
#include "PluginProcessor.h"
#include "ui/Neon.h"

// Potato EQ's glass sheet and neon tube, with sampler windows: the waveform and the selected slice's controls
// (where Potato EQ has its analyzer), a row of slice pads (its dock) and tempo, key and output (its meter column).

// A knob with its name above and its value below.
class Knob : public juce::Component
{
public:
    Knob (const juce::String& name, double min, double max, double step, std::function<juce::String (double)> text);
    void paint (juce::Graphics&) override;
    void resized() override;
    juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
    juce::String name;
    std::function<juce::String (double)> text;
};

// Glass button that hands a freshly written file to the host when dragged (click reveals it).
class DragOut : public juce::Component, public juce::SettableTooltipClient
{
public:
    DragOut (const juce::String& label, std::function<juce::File()> make) : text (label), makeFile (std::move (make)) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { dragging = false; }
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    juce::String text;
    std::function<juce::File()> makeFile;
    bool dragging = false;
};

class SpudEditor;

class WaveView : public juce::Component
{
public:
    explicit WaveView (SpudEditor& e) : ed (e) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void zoomAll() { viewStart = 0; viewLen = 0; }
    void zoom (double start, double len) { viewStart = start; viewLen = len; repaint(); }
    bool zoomed() const { return viewLen > 0; }
    juce::Range<int> visibleRange() const;     // samples on screen
    double viewFirstSample() const { return viewStart; }
    juce::Rectangle<float> scrollTrack() const;   // the slim left-right scrollbar along the bottom
    juce::Rectangle<float> stemPill (int i) const;   // i: 0 vocals, 1 drums, 2 bass, 3 melody; bottom right, once stems exist
    void scrollTo (float thumbX);                 // thumb's left edge, in pixels
private:
    double toSample (float x) const;
    float toX (double s) const;
    int markerNear (float x, float y) const;   // -1 if none
    juce::Rectangle<float> scrollThumb() const;
    SpudEditor& ed;
    double viewStart = 0, viewLen = 0;          // samples; 0 = whole file
    int dragMarker = -1, previewNote = -1;
    float grabX = -1;                           // where the scrollbar thumb was grabbed, or -1
};

class PadRow : public juce::Component
{
public:
    explicit PadRow (SpudEditor& e) : ed (e) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    int page = 0;
    static constexpr int perPage = 16;
private:
    int padAt (juce::Point<int>) const;   // slice index, -2 prev page, -3 next page, -1 none
    juce::Rectangle<float> padBounds (int slot) const;
    SpudEditor& ed;
    int down = -1, downNote = -1;
    bool dragged = false;
};

class SpudEditor : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    explicit SpudEditor (SpudProcessor&);
    ~SpudEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    bool isInterestedInFileDrag (const juce::StringArray&) override { return ! draggingOut; }
    void filesDropped (const juce::StringArray& files, int, int) override;
    void dragOut (const juce::File&, juce::Component* from);   // hands a file to the host (slice WAV, MIDI)
    bool draggingOut = false;         // our own drag-out must never land back on us as a new file

    SpudProcessor& proc;
    int selected = 0;                 // slice shown in the strip
    int learning = -1;                // slice waiting for a key; learnAll walks through every slice
    bool learnAll = false;
    void select (int slice);
    void startLearn (int slice, bool all);
    void showSliceMenu (int slice);
    void refresh();                   // after any change to the chop
    static juce::String noteName (int note);   // FL Studio naming: middle C (60) = C5
    WaveView& waveView() { return wave; }

private:
    class Glass : public juce::Component
    {
    public:
        explicit Glass (SpudEditor& e) : ed (e) { setOpaque (true); }
        void paint (juce::Graphics&) override;
        void paintOverChildren (juce::Graphics&) override;
        SpudEditor& ed;
    private:
        struct Cache { float ps = 0; int theme = -1; juce::Image off, rest, peak, ovOff, ovOn; };
        Cache cache;
        const Cache& sized (juce::Graphics&);
        void blit (juce::Graphics&, const juce::Image&, float alpha) const;
    };
    class Header : public juce::Component
    {
    public:
        explicit Header (SpudEditor& e) : ed (e) {}
        void paint (juce::Graphics&) override;
        SpudEditor& ed;
    };
    class Info : public juce::Component
    {
    public:
        explicit Info (SpudEditor& e) : ed (e) {}
        void paint (juce::Graphics&) override;
        SpudEditor& ed;
        float meter = 0;
    };

    void timerCallback() override;
    void layoutStrip();
    void loadSlice();                 // strip controls <- selected slice
    void sliceEdited (std::function<void (Slice&)>);
    void showAutoSliceMenu();
    void showSnapMenu();
    void showKeysMenu();
    void showSettingsMenu();
    void stemsClicked();
    void showKeyMenu();
    void editBpm();
    void setUiScaleIndex (int);
    int theme() const { return neon::globalSettings().getIntValue ("theme", 0); }

    juce::SharedResourcePointer<neon::Faces> faces;
    neon::LookAndFeel lnf;
    juce::TooltipWindow tooltips { this, 600 };
    Glass glass { *this };
    Header header { *this };
    WaveView wave { *this };
    juce::Component strip;
    PadRow pads { *this };
    Info info { *this };

    juce::TextButton loadBtn { "Load" }, sliceBtn { "Auto-slice" }, clearBtn { "Clear" }, assignBtn { "Auto-assign" }, snapBtn { "Snap" }, keysBtn { "Keys" },
                     undoBtn { "Undo" }, redoBtn { "Redo" }, settingsBtn { "Settings" },
                     stemsBtn { "Stems" };
    juce::ToggleButton syncBtn { "Sync" };
    DragOut midiOut, wavOut;

    Knob kGain, kFilter, kAttack, kRelease, kSemis, kCents;
    juce::TextButton revBtn { "Reverse" }, modeBtn { "One-shot" }, polyBtn { "Poly" }, cutBtn { "Cut: off" }, noteBtn { "Key" };

    juce::TextButton halfBtn { "1/2" }, doubleBtn { "x2" }, tapBtn { "Tap" }, bpmEditBtn { "Edit" }, keyBtn { "Change key" };
    Knob kTarget, kShift, kOut;
    juce::AudioProcessorValueTreeState::SliderAttachment aTarget, aShift, aOut;
    juce::AudioProcessorValueTreeState::ButtonAttachment aSync;
    std::unique_ptr<juce::FileChooser> chooser;
    std::vector<double> taps;
    int lastLearnCount = 0;
    float scale = 1.0f;

    // lights: off with no file, a short flicker when one loads; pump follows loud peaks
    float light = 0, pump = 0, env = 0, lastPump = -1;
    double lightTime = 1.0;
    bool lightsOn = false;
    juce::uint32 lastTick = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SpudEditor)
};
