#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "dsp/Render.h"
#include "dsp/Stems.h"
#include "dsp/OnnxStems.h"

using namespace juce;

// ---------------------------------------------------------------- background renderer
class SpudProcessor::Renderer : public Thread
{
public:
    explicit Renderer (SpudProcessor& p) : Thread ("Spud Sampler renderer"), proc (p) { startThread (Priority::low); }
    ~Renderer() override { stopThread (10000); }

    void setJob (std::shared_ptr<const spud::Audio> src, std::vector<Slice> s, double srcBpm)
    {
        const ScopedLock l (lock);
        job = { std::move (src), std::move (s), srcBpm };
        ++gen;
        notify();
    }

private:
    struct Job { std::shared_ptr<const spud::Audio> src; std::vector<Slice> slices; double srcBpm = 120; };
    struct Cached { const spud::Audio* src; int start, end; double ratio, semis; bool reverse; std::shared_ptr<const spud::Audio> audio; };

    void run() override
    {
        juce::uint64 doneGen = 0;
        double doneRatio = 0, doneSemis = 1e9;
        std::vector<Cached> cache;
        // Everything ever published stays here until nothing else holds it, so a whole song's buffer is
        // freed on this thread, never on the audio thread when a voice or the player lets go of it.
        std::vector<std::shared_ptr<const void>> pool;
        while (! threadShouldExit())
        {
            wait (30);
            pool.erase (std::remove_if (pool.begin(), pool.end(), [] (auto& x) { return x.use_count() == 1; }), pool.end());
            Job j;
            juce::uint64 g;
            { const ScopedLock l (lock); j = job; g = gen; }
            if (j.src == nullptr) continue;
            const double ratio = j.srcBpm / proc.targetBpm();
            const double semis = proc.apvts.getRawParameterValue (params::keyShift)->load()
                               + proc.apvts.getRawParameterValue (params::fine)->load() / 100.0;
            if (g == doneGen && std::abs (ratio - doneRatio) < 1e-4 && std::abs (semis - doneSemis) < 1e-4) continue;

            auto b = std::make_shared<Bank>();
            b->slices = j.slices;
            b->ratio = ratio;
            b->semis = semis;
            std::vector<Cached> next;
            for (size_t i = 0; i < j.slices.size() && ! threadShouldExit(); ++i)
            {
                const auto& s = j.slices[i];
                Cached c { j.src.get(), s.start, sliceEnd (j.slices, i, j.src->frames()), ratio, semis + s.semis + s.cents / 100.0, s.reverse, {} };
                for (auto& o : cache)   // reuse what didn't change
                    if (o.src == c.src && o.start == c.start && o.end == c.end && o.ratio == c.ratio && o.semis == c.semis && o.reverse == c.reverse)
                        c.audio = o.audio;
                if (c.audio == nullptr)
                    c.audio = std::make_shared<const spud::Audio> (spud::renderSlice (*j.src, c.start, c.end, c.ratio, c.semis, c.reverse));
                b->audio.push_back (c.audio);
                next.push_back (std::move (c));
            }
            if (threadShouldExit()) return;
            cache = std::move (next);
            pool.push_back (b);
            for (auto& a : b->audio) pool.push_back (a);
            proc.setBank (b);
            doneGen = g; doneRatio = ratio; doneSemis = semis;
        }
    }

    SpudProcessor& proc;
    CriticalSection lock;
    Job job;
    juce::uint64 gen = 0;
};

// ---------------------------------------------------------------- setup
static AudioProcessorValueTreeState::ParameterLayout layout()
{
    AudioProcessorValueTreeState::ParameterLayout l;
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { params::targetBpm, 1 }, "Target BPM", NormalisableRange<float> (40.0f, 250.0f, 0.01f), 120.0f));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { params::sync, 1 }, "Sync to host", true));
    l.add (std::make_unique<AudioParameterInt> (ParameterID { params::keyShift, 1 }, "Key shift", -24, 24, 0));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { params::fine, 1 }, "Fine tune", NormalisableRange<float> (-100.0f, 100.0f, 1.0f), 0.0f));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { params::gain, 1 }, "Output", NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f));
    return l;
}

SpudProcessor::SpudProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Params", layout())
{
    for (auto& p : playing) p = -1.0f;
    renderer = std::make_unique<Renderer> (*this);
}

SpudProcessor::~SpudProcessor() { cancelStems(); renderer = nullptr; *alive = false; }

bool SpudProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto out = l.getMainOutputChannelSet();
    return out == AudioChannelSet::stereo() || out == AudioChannelSet::mono();
}

void SpudProcessor::prepareToPlay (double sr, int block)
{
    sampleRate = sr;
    for (auto& v : voices)
    {
        v.svf.prepare ({ sr, (uint32) jmax (1, block), 2 });
        v.audio = nullptr;
    }
}

double SpudProcessor::targetBpm() const
{
    const bool sync = apvts.getRawParameterValue (params::sync)->load() > 0.5f;
    const double h = hostBpm.load();
    return sync && h > 1.0 ? h : (double) apvts.getRawParameterValue (params::targetBpm)->load();
}

// ---------------------------------------------------------------- loading
void SpudProcessor::loadFile (const File& f, bool analyse)
{
    loading = true;
    status = "Analysing " + f.getFileName() + "...";
    if (onChanged) onChanged();
    std::weak_ptr<bool> weak = alive;
    Thread::launch ([this, f, analyse, weak]
    {
        AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (f));
        auto a = std::make_shared<spud::Audio>();
        String error;
        if (r == nullptr) error = "Couldn't open " + f.getFileName() + ". Try WAV, AIFF, FLAC, OGG or MP3.";
        else if (r->lengthInSamples > (int64) (r->sampleRate * 60 * 20)) error = f.getFileName() + " is longer than 20 minutes.";
        else
        {
            const int n = (int) r->lengthInSamples, chans = (int) jlimit (1u, 2u, r->numChannels);
            AudioBuffer<float> buf (chans, n);
            r->read (&buf, 0, n, 0, true, chans > 1);
            a->sr = r->sampleRate;
            for (int c = 0; c < chans; ++c) a->ch.emplace_back (buf.getReadPointer (c), buf.getReadPointer (c) + n);
        }
        std::vector<float> m;
        spud::Tempo t;
        spud::Key k;
        std::vector<int> starts;
        if (error.isEmpty())
        {
            m = spud::mixToMono (*a);
            if (analyse)
            {
                const auto on = spud::onsetEnvelope (m, a->sr);
                t = spud::detectTempo (on);
                k = spud::detectKey (m, a->sr);
                // a loop starts chopped; a whole song (over 30 s) starts as one slice, ready to play at the project's tempo and key
                starts = a->frames() > 30.0 * a->sr ? std::vector<int> { 0 } : spud::transientSlices (on, a->frames(), 0.5f);
                for (auto& s : starts) s = spud::nearestZeroCrossing (m, s, (int) (0.003 * a->sr));
            }
        }
        MessageManager::callAsync ([this, weak, f, a, m = std::move (m), t, k, starts = std::move (starts), error]() mutable
        {
            if (weak.expired()) return;
            loading = false;
            if (error.isNotEmpty()) { status = error; if (onChanged) onChanged(); return; }
            installLoaded (f, a, std::move (m), t, k, std::move (starts));
        });
    });
}

void SpudProcessor::installLoaded (const File& f, std::shared_ptr<const spud::Audio> a, std::vector<float> m, spud::Tempo t, spud::Key k,
                                   std::vector<int> starts)
{
    file = f;
    cancelStems();
    stems = {};
    stemError = {};
    for (auto& on : stemOn) on = true;
    original = a;
    source = std::move (a);
    mono = std::move (m);
    peaks.assign ((size_t) (frames() / peakStep + 1), 0.0f);
    for (size_t i = 0; i < mono.size(); ++i) peaks[i / peakStep] = jmax (peaks[i / peakStep], std::abs (mono[i]));
    status = {};
    undoStack.clear(); redoStack.clear();
    if (pendingState.isValid())
    {   // reopening a project: its analysis and chop were saved with it
        auto& s = pendingState;
        tempo = { (double) s.getProperty ("bpm", 120.0), (double) s.getProperty ("firstBeat", 0.0) };
        key = { (int) s.getProperty ("tonic", 0), (bool) s.getProperty ("minor", false), (float) s.getProperty ("keyConf", 0.0f) };
        bpmOverride = s.getProperty ("bpmOverride", 0.0);
        keyOverride = s.getProperty ("keyOverride", -1);
        slices.clear();
        for (auto c : s)
            if (c.hasType ("Slice"))
            {
                Slice x;
                x.start = c.getProperty ("start", 0); x.note = c.getProperty ("note", 60);
                x.gain = c.getProperty ("gain", 0.0f); x.filter = c.getProperty ("filter", 0.0f);
                x.attack = c.getProperty ("attack", 1.0f); x.release = c.getProperty ("release", 30.0f);
                x.semis = c.getProperty ("semis", 0.0f); x.cents = c.getProperty ("cents", 0.0f);
                x.reverse = c.getProperty ("reverse", false); x.oneShot = c.getProperty ("oneShot", true);
                x.poly = c.getProperty ("poly", false); x.cutGroup = c.getProperty ("cutGroup", 0);
                slices.push_back (x);
            }
        const auto on = s.getProperty ("stemOn", "1111").toString();
        for (int i = 0; i < numStems; ++i) stemOn[i] = on[i] != '0';
        pendingState = {};
    }
    else
    {
        tempo = t; key = k;
        bpmOverride = 0; keyOverride = -1;
        slices.clear();
        for (int s : starts) { Slice x; x.start = s; slices.push_back (x); }
        if (slices.empty()) slices.push_back ({});
        remap();
    }
    edited();
    startStemJob (true);   // stems separated before come straight back from the cache
}

// ---------------------------------------------------------------- the chop
void SpudProcessor::publish() { renderer->setJob (source, slices, sourceBpm()); }

void SpudProcessor::edited()
{
    if (source != nullptr) publish();
    if (onChanged) onChanged();
}

void SpudProcessor::pushUndo()
{
    undoStack.push_back (slices);
    if (undoStack.size() > 100) undoStack.erase (undoStack.begin());
    redoStack.clear();
}

void SpudProcessor::undo()
{
    if (undoStack.empty()) return;
    redoStack.push_back (slices);
    slices = undoStack.back(); undoStack.pop_back();
    edited();
}

void SpudProcessor::redo()
{
    if (redoStack.empty()) return;
    undoStack.push_back (slices);
    slices = redoStack.back(); redoStack.pop_back();
    edited();
}

int SpudProcessor::snap (int pos) const
{
    if (source == nullptr) return pos;
    if (snapGrid)
    {   // nearest 1/16 note
        const double step = 60.0 / sourceBpm() / 4.0 * source->sr, off = tempo.firstBeat * source->sr;
        pos = (int) std::lround (off + std::round ((pos - off) / step) * step);
    }
    pos = jlimit (0, frames() - 1, pos);
    return snapZero ? spud::nearestZeroCrossing (mono, pos, (int) (0.003 * source->sr)) : pos;
}

int SpudProcessor::sliceAt (int pos) const
{
    for (int i = (int) slices.size() - 1; i >= 0; --i)
        if (slices[(size_t) i].start <= pos) return i;
    return slices.empty() ? -1 : 0;
}

void SpudProcessor::addMarker (int pos)
{
    pos = snap (pos);
    for (auto& s : slices) if (std::abs (s.start - pos) < 64) return;
    pushUndo();
    Slice x;
    const int at = sliceAt (pos);
    if (at >= 0) { x = slices[(size_t) at]; x.reverse = false; }   // a new slice inherits its parent's settings
    x.start = pos;
    slices.push_back (x);
    sortSlices (slices);
    remap();
    edited();
}

void SpudProcessor::autoSlice (float sensitivity, int from, int to)
{
    if (source == nullptr) return;
    from = jlimit (0, frames(), from);
    to = to < 0 ? frames() : jlimit (from, frames(), to);
    if (to - from < 64) return;
    pushUndo();
    // markers outside the range stay as they are, with their settings
    slices.erase (std::remove_if (slices.begin(), slices.end(), [&] (const Slice& x) { return x.start >= from && x.start < to; }),
                  slices.end());
    const std::vector<float> part (mono.begin() + from, mono.begin() + to);
    for (int s : spud::transientSlices (spud::onsetEnvelope (part, source->sr), to - from, sensitivity))
    {
        if (s == 0 && from > 0) continue;   // no marker at the left edge of the view
        Slice x; x.start = spud::nearestZeroCrossing (mono, from + s, (int) (0.003 * source->sr));
        slices.push_back (x);
    }
    if (slices.empty() || std::none_of (slices.begin(), slices.end(), [] (const Slice& x) { return x.start == 0; }))
        slices.push_back (Slice {});
    sortSlices (slices);
    remap();
    edited();
}

void SpudProcessor::gridSlice (double beats)
{
    if (source == nullptr) return;
    pushUndo();
    slices.clear();
    spud::Tempo t = tempo;
    t.bpm = sourceBpm();
    for (int s : spud::gridSlices (frames(), source->sr, t, beats))
    {
        Slice x; x.start = snapZero ? spud::nearestZeroCrossing (mono, s, (int) (0.003 * source->sr)) : s;
        slices.push_back (x);
    }
    remap();
    edited();
}

void SpudProcessor::remap() { assignNotes (slices, keyMap, startNote); }

void SpudProcessor::autoAssign()
{
    if (slices.empty()) return;
    pushUndo();
    remap();
    edited();
}

void SpudProcessor::clearSlices()
{
    if (source == nullptr) return;
    pushUndo();
    slices.assign (1, Slice {});
    remap();
    edited();
}

// ---------------------------------------------------------------- audio
void SpudProcessor::setBank (std::shared_ptr<const Bank> b)
{
    const SpinLock::ScopedLockType l (bankLock);
    bank = std::move (b);
}

std::shared_ptr<const SpudProcessor::Bank> SpudProcessor::currentBank() const
{
    const SpinLock::ScopedLockType l (bankLock);
    return bank;
}

void SpudProcessor::noteOn (int note, float velocity)
{
    lastNote = note;
    ++lastNoteCount;
    if (playBank == nullptr) return;
    const auto& b = *playBank;
    for (size_t i = 0; i < b.slices.size(); ++i)
    {
        const auto& s = b.slices[i];
        if (s.note != note || b.audio[i] == nullptr) continue;
        const float fast = 1.0f / (float) (0.005 * sampleRate);
        for (auto& v : voices)
            if (v.active() && (monoMode || (s.cutGroup > 0 && v.cutGroup == s.cutGroup) || (! s.poly && v.slice == (int) i)))
            {
                v.releasing = true;
                v.releaseDec = jmax (v.releaseDec, fast);
            }
        auto* v = &voices[0];
        for (auto& c : voices)
        {
            if (! c.active()) { v = &c; break; }
            if (c.age < v->age) v = &c;   // steal the oldest
        }
        v->audio = b.audio[i];
        v->slice = (int) i; v->note = note; v->cutGroup = s.cutGroup;
        v->pos = 0; v->step = v->audio->sr / sampleRate;
        v->gain = Decibels::decibelsToGain (s.gain) * velocity;
        v->env = 0; v->releasing = false; v->oneShot = s.oneShot;
        v->attackInc = 1.0f / jmax (1.0f, (float) (s.attack * 0.001 * sampleRate));
        v->releaseDec = 1.0f / jmax (1.0f, (float) (s.release * 0.001 * sampleRate));
        v->filter = s.filter;
        v->svf.reset();
        if (s.filter < -0.01f) { v->svf.setType (dsp::StateVariableTPTFilterType::lowpass);  v->svf.setCutoffFrequency (jmin (20000.0f, (float) (sampleRate * 0.45)) * std::pow (0.01f, -s.filter)); }
        if (s.filter > 0.01f)  { v->svf.setType (dsp::StateVariableTPTFilterType::highpass); v->svf.setCutoffFrequency (20.0f * std::pow (250.0f, s.filter)); }
        v->age = ++voiceAge;
    }
}

void SpudProcessor::noteOff (int note)
{
    for (auto& v : voices)
        if (v.active() && v.note == note && ! v.oneShot) v.releasing = true;
}

void SpudProcessor::render (AudioBuffer<float>& out, int start, int num)
{
    const int outCh = out.getNumChannels();
    for (auto& v : voices)
    {
        if (! v.active()) continue;
        const auto& a = *v.audio;
        const int len = a.frames();
        const bool stereo = a.ch.size() > 1;
        for (int i = start; i < start + num; ++i)
        {
            const int p = (int) v.pos;
            if (p + 1 >= len) { v.audio = nullptr; break; }
            if (v.releasing) { v.env -= v.releaseDec; if (v.env <= 0) { v.audio = nullptr; break; } }
            else v.env = jmin (1.0f, v.env + v.attackInc);
            const float t = (float) (v.pos - p), g = v.gain * v.env;
            float l = a.ch[0][(size_t) p] + t * (a.ch[0][(size_t) p + 1] - a.ch[0][(size_t) p]);
            float r = stereo ? a.ch[1][(size_t) p] + t * (a.ch[1][(size_t) p + 1] - a.ch[1][(size_t) p]) : l;
            if (std::abs (v.filter) > 0.01f) { l = v.svf.processSample (0, l); r = v.svf.processSample (1, r); }
            if (outCh > 1) { out.addSample (0, i, l * g); out.addSample (1, i, r * g); }
            else out.addSample (0, i, 0.5f * (l + r) * g);
            v.pos += v.step;
        }
    }
}

void SpudProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    ScopedNoDenormals nd;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto bpm = pos->getBpm()) hostBpm = *bpm;
    {
        const SpinLock::ScopedTryLockType l (bankLock);
        if (l.isLocked() && playBank != bank) playBank = bank;   // the renderer's pool frees the old one
    }
    buffer.clear();
    const int n = buffer.getNumSamples();
    keyboard.processNextMidiBuffer (midi, 0, n, true);
    int done = 0;
    for (const auto m : midi)
    {
        const auto msg = m.getMessage();
        const int at = jlimit (done, n, m.samplePosition);
        render (buffer, done, at - done);
        done = at;
        if (msg.isNoteOn()) noteOn (msg.getNoteNumber(), msg.getFloatVelocity());
        else if (msg.isNoteOff()) noteOff (msg.getNoteNumber());
        else if (msg.isAllNotesOff() || msg.isAllSoundOff()) for (auto& v : voices) v.audio = nullptr;
    }
    render (buffer, done, n - done);
    buffer.applyGain (Decibels::decibelsToGain (apvts.getRawParameterValue (params::gain)->load()));
    outputPeak = jmax (outputPeak.load(), buffer.getMagnitude (0, n));

    for (auto& p : playing) p = -1.0f;
    for (auto& v : voices)
        if (v.active() && v.slice >= 0 && v.slice < 128)
            playing[v.slice] = (float) (v.pos / jmax (1, v.audio->frames()));
}

// ---------------------------------------------------------------- stems
// HTDemucs v4 (Meta, code MIT; weights for research use), exported to ONNX by StemSplit. Downloaded on first use,
// never shipped in the installer or the repo.
static const char* const stemModelUrl = "https://huggingface.co/StemSplitio/htdemucs-onnx/resolve/main/htdemucs_fp16weights.onnx";
static const char* const stemModelSha256 = "d05c269d0178d2a72ad484b10b11dd370193fc923201c3b27a99f848745db70a";
constexpr double stemModelMB = 166.0;
constexpr double stemSecondsPerSecond = 0.65;   // measured 0.57-0.63 on an i7-9750H (Dec 2026), rounded up

static File spudDataFolder()
{
   #if JUCE_WINDOWS
    return File::getSpecialLocation (File::windowsLocalAppData).getChildFile ("Spud Sampler");
   #else
    return File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("Spud Sampler");
   #endif
}
static File stemModelFile() { return spudDataFolder().getChildFile ("Models").getChildFile ("htdemucs_fp16weights.onnx"); }

// one folder per file (path, size and date), so an edited file is separated again
static File stemCacheFolder (const File& f)
{
    const auto id = f.getFullPathName() + "|" + String (f.getSize()) + "|" + String (f.getLastModificationTime().toMilliseconds());
    // shortcut: the cache is never trimmed (about 60 MB per 3-minute song); add a size cap if it grows a problem
    return spudDataFolder().getChildFile ("Stems").getChildFile (String::toHexString (id.hashCode64()));
}

const char* SpudProcessor::stemName (int s)
{
    static const char* const names[numStems] = { "Drums", "Bass", "Melody", "Vocals" };
    return names[jlimit (0, numStems - 1, s)];
}

bool SpudProcessor::stemModelInstalled() { return stemModelFile().existsAsFile(); }

double SpudProcessor::stemSecondsEstimate() const
{
    return original == nullptr ? 0.0 : original->frames() / original->sr * stemSecondsPerSecond;
}

static String downloadStemModel (const File& dest, std::atomic<bool>& cancel, std::atomic<float>& progress)
{
    dest.getParentDirectory().createDirectory();
    const auto part = dest.getSiblingFile (dest.getFileName() + ".part");
    int status = 0;
    auto in = URL (stemModelUrl).createInputStream (URL::InputStreamOptions (URL::ParameterHandling::inAddress)
                                                       .withConnectionTimeoutMs (20000).withNumRedirectsToFollow (8).withStatusCode (&status));
    if (in == nullptr || status >= 400)
        return "Couldn't download the stem model (" + String (status) + "). Check the internet connection and press Stems again.";
    {
        part.deleteFile();
        FileOutputStream os (part);
        if (! os.openedOk()) return "Couldn't write " + part.getFullPathName();
        const auto total = in->getTotalLength();
        HeapBlock<char> buf (1 << 16);
        for (int64 got = 0;;)
        {
            if (cancel) return {};
            const int n = in->read (buf, 1 << 16);
            if (n <= 0) break;
            if (! os.write (buf, (size_t) n)) return "Ran out of disk space downloading the stem model.";
            got += n;
            if (total > 0) progress = (float) ((double) got / (double) total);
        }
    }
    if (SHA256 (part).toHexString() != stemModelSha256)
    {
        part.deleteFile();   // our own half-download, never a user file
        return "The stem model download was incomplete. Press Stems to try again.";
    }
    return part.moveFileTo (dest) ? String() : "Couldn't save the stem model to " + dest.getFullPathName();
}

void SpudProcessor::startStemJob (bool cacheOnly)
{
    if (original == nullptr || file == File()) return;
    const auto cache = stemCacheFolder (file);
    auto cached = [cache] (int s) { return cache.getChildFile (String (spud::stemNames[s]) + ".flac"); };
    bool haveCache = true;
    for (int s = 0; s < numStems; ++s) haveCache = haveCache && cached (s).existsAsFile();
    if (cacheOnly && ! haveCache) return;

    cancelStems();
    stemError = {};
    auto job = std::make_shared<StemJob>();
    stemJob = job;
    std::weak_ptr<bool> weak = alive;
    const auto src = original;
    const auto lib = File::getSpecialLocation (File::currentApplicationFile).getSiblingFile (SPUD_ORT_NAME);
    Thread::launch ([this, job, weak, src, cache, cached, haveCache, lib]
    {
        std::array<std::shared_ptr<const spud::Audio>, numStems> out;
        String error;
        if (haveCache)
        {
            job->phase = (int) StemPhase::loading;
            AudioFormatManager fm;
            fm.registerBasicFormats();
            for (int s = 0; s < numStems && error.isEmpty(); ++s)
            {
                std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (cached (s)));
                if (r == nullptr || (int) r->lengthInSamples != src->frames()) { error = "The saved stems don't match this file. Press Stems to separate it again."; break; }
                AudioBuffer<float> b ((int) r->numChannels, (int) r->lengthInSamples);
                r->read (&b, 0, b.getNumSamples(), 0, true, true);
                auto a = std::make_shared<spud::Audio>();
                a->sr = src->sr;
                for (int c = 0; c < b.getNumChannels(); ++c) a->ch.emplace_back (b.getReadPointer (c), b.getReadPointer (c) + b.getNumSamples());
                out[(size_t) s] = a;
                job->progress = (float) (s + 1) / numStems;
            }
        }
        else
        {
            const auto model = stemModelFile();
            if (! model.existsAsFile())
            {
                job->phase = (int) StemPhase::downloading;
                error = downloadStemModel (model, job->cancel, job->progress);
            }
            if (error.isEmpty() && ! job->cancel)
            {
                job->phase = (int) StemPhase::separating;
                job->progress = 0;
                spud::OnnxStemModel onnx (lib.getFullPathName().toStdString(), model.getFullPathName().toStdString(),
                                          jlimit (1, 5, SystemStats::getNumCpus() - 1));   // 5 ran as fast as 12; leave the DAW a core
                auto split = onnx.error.empty() ? spud::separateStems (*src, spud::stemSegment, [&] (const float* i, float* o) { return onnx.run (i, o); },
                                                                        [&] (float p) { job->progress = p; return ! job->cancel.load(); })
                                                : std::vector<spud::Audio>();
                if (! onnx.error.empty()) error = "Stems failed: " + String (onnx.error);
                if (split.size() == numStems)
                {
                    cache.createDirectory();
                    for (int s = 0; s < numStems; ++s)
                    {
                        FlacAudioFormat flac;
                        auto f = cached (s);
                        f.deleteFile();
                        std::unique_ptr<OutputStream> os (f.createOutputStream());
                        if (os != nullptr)
                            if (std::unique_ptr<AudioFormatWriter> w (flac.createWriterFor (os.get(), src->sr, 2, 16, {}, 0)); w != nullptr)
                            {
                                os.release();
                                const float* ptrs[] = { split[(size_t) s].ch[0].data(), split[(size_t) s].ch[1].data() };
                                w->writeFromFloatArrays (ptrs, 2, split[(size_t) s].frames());
                            }
                        out[(size_t) s] = std::make_shared<const spud::Audio> (std::move (split[(size_t) s]));
                    }
                }
            }
        }
        const bool ok = out[numStems - 1] != nullptr && ! job->cancel;
        MessageManager::callAsync ([this, weak, job, out, ok, error]
        {
            job->done = true;
            if (weak.expired() || job != stemJob) return;
            if (ok) installStems (out);
            else if (! job->cancel) stemError = error.isNotEmpty() ? error : String ("Stems failed.");
            if (onChanged) onChanged();
        });
    });
}

void SpudProcessor::separateStems() { startStemJob (false); }

void SpudProcessor::cancelStems()
{
    if (stemJob != nullptr) stemJob->cancel = true;
    stemJob = nullptr;
}

void SpudProcessor::installStems (std::array<std::shared_ptr<const spud::Audio>, numStems> s)
{
    stems = std::move (s);
    mixStems();
}

void SpudProcessor::setStemOn (int stem, bool on)
{
    if (stem < 0 || stem >= numStems) return;
    stemOn[stem] = on;
    mixStems();
}

void SpudProcessor::soloStem (int stem)
{
    if (stem < 0 || stem >= numStems) return;
    bool only = stemOn[stem];
    for (int i = 0; i < numStems; ++i) only = only && (i == stem || ! stemOn[i]);
    for (int i = 0; i < numStems; ++i) stemOn[i] = only || i == stem;
    mixStems();
}

void SpudProcessor::mixStems()
{
    bool all = true;
    for (bool b : stemOn) all = all && b;
    if (! stemsReady() || all) { setSource (original); return; }
    auto m = std::make_shared<spud::Audio>();
    m->sr = original->sr;
    m->ch.assign (stems[0]->ch.size(), std::vector<float> ((size_t) original->frames(), 0.0f));
    for (int s = 0; s < numStems; ++s)
        if (stemOn[s])
            for (size_t c = 0; c < m->ch.size(); ++c)
                FloatVectorOperations::add (m->ch[c].data(), stems[(size_t) s]->ch[c].data(), (int) m->ch[c].size());
    setSource (m);
}

void SpudProcessor::setSource (std::shared_ptr<const spud::Audio> a)
{
    if (a == nullptr) return;
    source = std::move (a);
    mono = spud::mixToMono (*source);
    peaks.assign ((size_t) (frames() / peakStep + 1), 0.0f);
    for (size_t i = 0; i < mono.size(); ++i) peaks[i / peakStep] = jmax (peaks[i / peakStep], std::abs (mono[i]));
    edited();
}

// ---------------------------------------------------------------- export
File SpudProcessor::exportsFolder()
{
    // shortcut: made on first use, not by an installer (there isn't one yet)
    auto d = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Spud Samples");
    d.createDirectory();
    return d;
}

static File writeWav (const File& f, const spud::Audio& a)
{
    f.deleteFile();
    std::unique_ptr<OutputStream> os (f.createOutputStream());
    if (os == nullptr) return {};
    WavAudioFormat wav;
    std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (os.get(), a.sr, (unsigned) a.ch.size(), 24, {}, 0));
    if (w == nullptr) return {};
    os.release();
    std::vector<const float*> ptrs;
    for (auto& c : a.ch) ptrs.push_back (c.data());
    w->writeFromFloatArrays (ptrs.data(), (int) ptrs.size(), a.frames());
    return f;
}

juce::File SpudProcessor::exportSliceWav (int index)
{
    auto b = currentBank();
    if (b == nullptr || index < 0 || index >= (int) b->audio.size()) return {};
    const auto name = file.getFileNameWithoutExtension() + " slice " + String (index + 1) + " " + String (targetBpm(), 1) + " BPM.wav";
    return writeWav (exportsFolder().getChildFile (File::createLegalFileName (name)), *b->audio[(size_t) index]);
}

juce::File SpudProcessor::exportWholeWav()
{   // "Print": the whole file at the target tempo and key, kept in Spud Samples (never overwrites an earlier print)
    if (source == nullptr) return {};
    const int shift = (int) apvts.getRawParameterValue (params::keyShift)->load();
    const double semis = shift + apvts.getRawParameterValue (params::fine)->load() / 100.0, ratio = sourceBpm() / targetBpm();
    // one untouched slice over the whole file is already rendered at this tempo and key: write it straight out
    const auto b = currentBank();
    const bool ready = b != nullptr && b->slices.size() == 1 && b->slices[0].start == 0 && b->slices[0].semis == 0 && b->slices[0].cents == 0
                    && ! b->slices[0].reverse && std::abs (b->ratio - ratio) < 1e-4 && std::abs (b->semis - semis) < 1e-4;
    // shortcut: otherwise renders on the message thread (seconds for a full song); move to the renderer if that gets in the way
    const auto a = ready ? *b->audio[0] : spud::renderSlice (*source, 0, frames(), ratio, semis, false);
    const int k = sourceKey();
    const auto name = file.getFileNameWithoutExtension() + " " + String (targetBpm(), 1) + " BPM "
                    + String (spud::keyName (((k % 12) + shift % 12 + 24) % 12, k >= 12)) + ".wav";
    return writeWav (exportsFolder().getChildFile (File::createLegalFileName (name)).getNonexistentSibling (false), a);
}

juce::File SpudProcessor::printStems()
{
    if (! stemsReady()) return {};
    const int shift = (int) apvts.getRawParameterValue (params::keyShift)->load();
    const double semis = shift + apvts.getRawParameterValue (params::fine)->load() / 100.0, ratio = sourceBpm() / targetBpm();
    File last;
    // shortcut: renders on the message thread like Print (seconds per stem for a full song); move to the renderer if that gets in the way
    for (int s = 0; s < numStems; ++s)
        if (stemOn[s])
        {
            const auto name = file.getFileNameWithoutExtension() + " " + stemName (s) + " " + String (targetBpm(), 1) + " BPM.wav";
            last = writeWav (exportsFolder().getChildFile (File::createLegalFileName (name)).getNonexistentSibling (false),
                             spud::renderSlice (*stems[(size_t) s], 0, stems[(size_t) s]->frames(), ratio, semis, false));
        }
    return last;
}

juce::File SpudProcessor::exportMidi()
{
    if (source == nullptr || slices.empty()) return {};
    constexpr int ppq = 960;
    MidiMessageSequence seq;
    seq.addEvent (MidiMessage::tempoMetaEvent ((int) (60000000.0 / targetBpm())), 0);
    const double ticksPerSample = sourceBpm() / 60.0 / source->sr * ppq;
    for (size_t i = 0; i < slices.size(); ++i)
    {
        const double on = (slices[i].start - slices[0].start) * ticksPerSample;
        const double off = (sliceEnd (slices, i, frames()) - slices[0].start) * ticksPerSample;
        seq.addEvent (MidiMessage::noteOn (1, slices[i].note, (uint8) 100), std::round (on));
        seq.addEvent (MidiMessage::noteOff (1, slices[i].note), std::max (std::round (on) + 1, std::round (off) - 1));
    }
    seq.updateMatchedPairs();
    MidiFile mf;
    mf.setTicksPerQuarterNote (ppq);
    mf.addTrack (seq);
    auto f = exportsFolder().getChildFile (File::createLegalFileName (file.getFileNameWithoutExtension() + " slices.mid"));
    f.deleteFile();
    FileOutputStream os (f);
    if (! os.openedOk() || ! mf.writeTo (os)) return {};
    return f;
}

// ---------------------------------------------------------------- state
void SpudProcessor::getStateInformation (MemoryBlock& dest)
{
    ValueTree s ("Spud");
    s.setProperty ("version", 1, nullptr);
    s.setProperty ("file", file.getFullPathName(), nullptr);
    s.setProperty ("bpm", tempo.bpm, nullptr);
    s.setProperty ("firstBeat", tempo.firstBeat, nullptr);
    s.setProperty ("tonic", key.tonic, nullptr);
    s.setProperty ("minor", key.minor, nullptr);
    s.setProperty ("keyConf", key.confidence, nullptr);
    s.setProperty ("bpmOverride", bpmOverride, nullptr);
    s.setProperty ("keyOverride", keyOverride, nullptr);
    s.setProperty ("keyMap", (int) keyMap, nullptr);
    s.setProperty ("startNote", startNote, nullptr);
    s.setProperty ("snapZero", snapZero, nullptr);
    s.setProperty ("snapGrid", snapGrid, nullptr);
    s.setProperty ("sliceInView", sliceInView, nullptr);
    String on;
    for (bool b : stemOn) on << (b ? "1" : "0");
    s.setProperty ("stemOn", on, nullptr);
    s.setProperty ("monoMode", monoMode.load(), nullptr);
    for (auto& x : slices)
    {
        ValueTree c ("Slice");
        c.setProperty ("start", x.start, nullptr); c.setProperty ("note", x.note, nullptr);
        c.setProperty ("gain", x.gain, nullptr); c.setProperty ("filter", x.filter, nullptr);
        c.setProperty ("attack", x.attack, nullptr); c.setProperty ("release", x.release, nullptr);
        c.setProperty ("semis", x.semis, nullptr); c.setProperty ("cents", x.cents, nullptr);
        c.setProperty ("reverse", x.reverse, nullptr); c.setProperty ("oneShot", x.oneShot, nullptr);
        c.setProperty ("poly", x.poly, nullptr); c.setProperty ("cutGroup", x.cutGroup, nullptr);
        s.appendChild (c, nullptr);
    }
    s.appendChild (apvts.copyState(), nullptr);
    if (auto xml = s.createXml()) copyXmlToBinary (*xml, dest);
}

void SpudProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr) return;
    auto s = ValueTree::fromXml (*xml);
    if (! s.hasType ("Spud")) return;
    if (auto p = s.getChildWithName (apvts.state.getType()); p.isValid()) apvts.replaceState (p);
    keyMap = (KeyMap) jlimit (0, 2, (int) s.getProperty ("keyMap", 0));
    startNote = s.getProperty ("startNote", 60);
    snapZero = s.getProperty ("snapZero", true);
    snapGrid = s.getProperty ("snapGrid", true);
    sliceInView = s.getProperty ("sliceInView", false);
    monoMode = (bool) s.getProperty ("monoMode", false);
    const File f (s.getProperty ("file").toString());
    if (f.existsAsFile())
    {
        pendingState = s;
        loadFile (f, false);
    }
    else if (f.getFullPathName().isNotEmpty())
    {
        status = "Can't find " + f.getFullPathName() + ". Load it again from its new place.";
        if (onChanged) onChanged();
    }
}

AudioProcessorEditor* SpudProcessor::createEditor() { return new SpudEditor (*this); }

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SpudProcessor(); }
