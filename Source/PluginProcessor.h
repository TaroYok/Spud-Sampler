#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include <juce_cryptography/juce_cryptography.h>
#include "Slices.h"
#include "dsp/Analysis.h"

// Spud Sampler: load one file, detect tempo and key, chop it into slices mapped to MIDI keys,
// and play them stretched and shifted to the project's tempo and key.
//
// Threads: the message thread owns the chop (slices, file, analysis). A background thread renders every
// slice at the current tempo and pitch and publishes a Bank; the audio thread only plays from the Bank.
class SpudProcessor : public juce::AudioProcessor
{
public:
    SpudProcessor();
    ~SpudProcessor() override;

    void prepareToPlay (double sampleRate, int blockSize) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Spud Sampler"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;
    juce::MidiKeyboardState keyboard;   // the editor's pads play through this

    // ---- message thread: loading and analysis
    void loadFile (const juce::File&, bool analyse = true);   // reads (and analyses) in the background, installs on the message thread
    bool isLoading() const { return loading; }
    juce::File file;
    juce::String status;                 // shown in the waveform window ("Analysing...", errors)
    std::shared_ptr<const spud::Audio> source;
    std::vector<float> mono;             // for zero-crossing snap
    std::vector<float> peaks;            // max |sample| per peakStep samples, for drawing
    static constexpr int peakStep = 128;
    spud::Tempo tempo;                   // detected
    spud::Key key;                       // detected
    double bpmOverride = 0.0;            // 0: use detected
    int keyOverride = -1;                // 0..23 (minor = +12), -1: use detected
    double sourceBpm() const { return bpmOverride > 0 ? bpmOverride : tempo.bpm; }
    int sourceKey() const { return keyOverride >= 0 ? keyOverride : key.tonic + (key.minor ? 12 : 0); }
    double targetBpm() const;            // host tempo when synced, else the knob
    int frames() const { return source ? source->frames() : 0; }
    std::function<void()> onChanged;     // editor refresh after a load or edit

    // ---- message thread: the chop
    std::vector<Slice> slices;
    KeyMap keyMap = KeyMap::allKeys;
    int startNote = 60;
    bool snapZero = true, snapGrid = true;
    std::atomic<bool> monoMode { false };
    int voicesPlaying() const { return (int) std::count_if (voices.begin(), voices.end(), [] (auto& v) { return v.active(); }); }    // one slice at a time: every new hit cuts whatever is playing
    bool sliceInView = false;            // auto-slice only the zoomed-in part (else the whole file, up to 128)
    void edited();                       // call after changing slices: re-renders and refreshes
    void pushUndo();                     // call before an edit
    void undo(), redo();
    bool canUndo() const { return ! undoStack.empty(); }
    bool canRedo() const { return ! redoStack.empty(); }
    int snap (int pos) const;            // grid then zero crossing, as switched on
    void addMarker (int pos);            // returns via slices; keeps them sorted and remapped
    // transients: 0 dull (phrases) .. 0.5 medium (words) .. 1 sharp (syllables). Only slices in [from, to)
    // are replaced; to < 0 means the end of the file.
    void autoSlice (float sensitivity, int from = 0, int to = -1);
    void gridSlice (double beats);
    void remap();                        // reassign keys with keyMap from startNote
    void autoAssign();                   // undoable remap: every slice back to its key in order
    void clearSlices();                  // undoable: back to one slice, the whole file
    int sliceAt (int pos) const;

    // ---- stems: vocals, drums, bass and melody, separated in the background (HTDemucs on ONNX Runtime), cached on disk.
    // Indices are the model's order: 0 drums, 1 bass, 2 other (melody), 3 vocals. Turning stems off re-renders the slices
    // from the mix of the ones left on, so playing, Print and drag-out all follow it.
    static constexpr int numStems = 4;
    static const char* stemName (int s);           // "Drums", "Bass", "Melody", "Vocals"
    enum class StemPhase { idle, downloading, separating, loading };
    StemPhase stemPhase() const { return stemJob != nullptr && ! stemJob->done ? (StemPhase) stemJob->phase.load() : StemPhase::idle; }
    float stemProgress() const { return stemJob != nullptr ? stemJob->progress.load() : 0.0f; }
    bool stemsReady() const { return stems[0] != nullptr; }
    bool stemOn[numStems] { true, true, true, true };
    juce::String stemError;                        // the last failure, shown under the waveform
    void separateStems();                          // downloads the model on first use, then separates (or loads the cache)
    void cancelStems();
    void setStemOn (int stem, bool on);
    void soloStem (int stem);                      // that one only, or all back on if it already was the only one
    double stemSecondsEstimate() const;            // how long separating this file should take on a laptop CPU
    static bool stemModelInstalled();
    void installStems (std::array<std::shared_ptr<const spud::Audio>, numStems>);   // the job (and the tests) hand stems in here
    juce::File printStems();                       // each stem that's on, at the target tempo and key, to Spud Samples

    // ---- rendering and export
    struct Bank
    {
        std::vector<Slice> slices;
        std::vector<std::shared_ptr<const spud::Audio>> audio;   // one per slice, at the target tempo and pitch
        double ratio = 1, semis = 0;                              // what it was rendered at
    };
    std::shared_ptr<const Bank> currentBank() const;
    juce::File exportSliceWav (int index);           // rendered slice to the exports folder
    juce::File exportWholeWav();                     // "Print": whole file at the target tempo and key, to Spud Samples
    juce::File exportMidi();                         // the slices in original order, one note each
    static juce::File exportsFolder();               // Documents/Spud Samples

    // ---- read by the editor
    std::atomic<int> lastNote { -1 }, lastNoteCount { 0 };   // for learn mode
    std::atomic<float> outputPeak { 0.0f };
    std::atomic<float> playing[128] {};                       // per slice index: playhead 0..1, or -1
    float takeOutputPeak() { return outputPeak.exchange (0.0f); }

private:
    class Renderer;
    std::unique_ptr<Renderer> renderer;
    void installLoaded (const juce::File&, std::shared_ptr<const spud::Audio>, std::vector<float> mono, spud::Tempo, spud::Key,
                        std::vector<int> starts);
    void publish();                      // hands the current chop to the renderer
    void setSource (std::shared_ptr<const spud::Audio>);   // what slices render from: the file, or its stems mixed
    void mixStems();

    std::shared_ptr<const spud::Audio> original;           // the file as loaded
    std::array<std::shared_ptr<const spud::Audio>, numStems> stems;
    struct StemJob { std::atomic<bool> cancel { false }, done { false }; std::atomic<int> phase { 0 }; std::atomic<float> progress { 0 }; };
    std::shared_ptr<StemJob> stemJob;
    void startStemJob (bool cacheOnly);

    mutable juce::SpinLock bankLock;
    std::shared_ptr<const Bank> bank;
    void setBank (std::shared_ptr<const Bank>);

    std::vector<std::vector<Slice>> undoStack, redoStack;
    bool loading = false;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);   // background loads check this before installing
    std::atomic<double> hostBpm { 0.0 };
    double sampleRate = 44100.0;
    juce::ValueTree pendingState;        // state that arrived before its file finished loading

    // ---- audio thread
    struct Voice
    {
        std::shared_ptr<const spud::Audio> audio;
        int slice = -1, note = -1, cutGroup = 0;
        double pos = 0, step = 1;
        float gain = 1, env = 0, attackInc = 1, releaseDec = 1;
        bool releasing = false, oneShot = true;
        float filter = 0;
        juce::dsp::StateVariableTPTFilter<float> svf;
        juce::uint32 age = 0;
        bool active() const { return audio != nullptr; }
    };
    std::array<Voice, 32> voices;
    juce::uint32 voiceAge = 0;
    std::shared_ptr<const Bank> playBank;
    void noteOn (int note, float velocity);
    void noteOff (int note);
    void render (juce::AudioBuffer<float>&, int start, int num);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SpudProcessor)
};

namespace params
{
inline const juce::String targetBpm ("targetBpm"), sync ("sync"), keyShift ("keyShift"), fine ("fine"), gain ("gain");
}
