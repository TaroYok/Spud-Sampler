// Offline checks for the analysis and rendering code (no JUCE). Run: spud_tests
#include "dsp/Analysis.h"
#include "dsp/Render.h"
#include "dsp/Stems.h"
#include "dsp/OnnxStems.h"
#include <cstdlib>
#include <filesystem>
#include <cmath>
#include <cstdio>

using namespace spud;
static int failures = 0;
#define CHECK(cond, ...) do { if (! (cond)) { ++failures; std::printf ("FAIL %s:%d  ", __FILE__, __LINE__); std::printf (__VA_ARGS__); std::printf ("\n"); } } while (0)

static constexpr double pi = 3.14159265358979323846, sr = 44100.0;

// kick on every beat, a quieter hat on the off-beats, starting at `offset` seconds
static std::vector<float> drums (double bpm, int beats, double offset)
{
    const double beat = 60.0 / bpm;
    std::vector<float> x ((size_t) ((offset + beat * beats + 0.5) * sr), 0.0f);
    unsigned seed = 1;
    for (int b = 0; b < beats; ++b)
    {
        const int k = (int) ((offset + b * beat) * sr);
        for (int i = 0; i < (int) (0.15 * sr) && k + i < (int) x.size(); ++i)
        {
            const double t = i / sr;
            x[(size_t) (k + i)] += (float) (0.9 * std::exp (-t * 30) * std::sin (2 * pi * (50 + 100 * std::exp (-t * 40)) * t));
        }
        const int h = (int) ((offset + (b + 0.5) * beat) * sr);
        for (int i = 0; i < (int) (0.03 * sr) && h + i < (int) x.size(); ++i)
        {
            seed = seed * 1664525u + 1013904223u;
            x[(size_t) (h + i)] += (float) (0.2 * std::exp (-i / sr * 150) * ((seed >> 9) / 4194304.0 - 1.0));
        }
    }
    return x;
}

// triads with a few harmonics, 1 s each; notes as MIDI numbers
static std::vector<float> chords (std::initializer_list<std::initializer_list<int>> prog)
{
    std::vector<float> x;
    for (auto& ch : prog)
        for (int i = 0; i < (int) sr; ++i)
        {
            double v = 0;
            for (int n : ch)
            {
                const double f = 440.0 * std::pow (2.0, (n - 69) / 12.0);
                for (int h = 1; h <= 4; ++h) v += std::sin (2 * pi * f * h * i / sr) / (h * h);
            }
            x.push_back ((float) (0.12 * v));
        }
    return x;
}

static double freqOf (const std::vector<float>& x)
{   // zero crossings over the middle half
    int n = 0;
    const size_t a = x.size() / 4, b = x.size() * 3 / 4;
    for (size_t i = a + 1; i < b; ++i) if ((x[i - 1] < 0) != (x[i] < 0)) ++n;
    return n / 2.0 / ((double) (b - a) / sr);
}

int main()
{
    for (double bpm : { 128.0, 93.0, 174.0 })
    {
        const auto t = detectTempo (onsetEnvelope (drums (bpm, 32, 0.25), sr));
        CHECK (std::abs (t.bpm - bpm) < 0.6, "tempo %.1f detected as %.2f", bpm, t.bpm);
        const double beat = 60.0 / bpm, ph = std::fmod (t.firstBeat - 0.25 + 10 * beat, beat);
        CHECK (std::min (ph, beat - ph) < 0.02, "beatgrid at %.1f BPM off by %.3f s (first beat %.3f)", bpm, std::min (ph, beat - ph), t.firstBeat);
    }

    {
        const auto am = detectKey (chords ({ { 57, 60, 64 }, { 50, 53, 57 }, { 52, 55, 59 }, { 57, 60, 64 } }), sr);   // Am Dm Em Am
        CHECK (am.tonic == 9 && am.minor, "A minor detected as %s", keyName (am.tonic, am.minor).c_str());
        const auto c = detectKey (chords ({ { 60, 64, 67 }, { 53, 57, 60 }, { 55, 59, 62 }, { 60, 64, 67 } }), sr);    // C F G C
        CHECK (c.tonic == 0 && ! c.minor, "C major detected as %s", keyName (c.tonic, c.minor).c_str());
        const auto fs = detectKey (chords ({ { 66, 70, 73 }, { 59, 63, 66 }, { 61, 65, 68 }, { 66, 70, 73 } }), sr);  // F# B C# F#
        CHECK (fs.tonic == 6 && ! fs.minor, "F# major detected as %s", keyName (fs.tonic, fs.minor).c_str());
    }
    CHECK (camelot (0, false) == "8B" && camelot (9, true) == "8A" && camelot (7, false) == "9B" && camelot (4, true) == "9A" && camelot (5, false) == "7B",
           "Camelot codes");

    {
        auto x = drums (120.0, 16, 0.0);
        const auto o = onsetEnvelope (x, sr);
        const auto dull = transientSlices (o, (int) x.size(), 0.0f), med = transientSlices (o, (int) x.size(), 0.5f),
                   sharp = transientSlices (o, (int) x.size(), 1.0f);
        CHECK (med.size() >= 16 && med.size() <= 33, "medium chop found %d slices (16 kicks, 16 hats)", (int) med.size());
        CHECK (dull.size() <= med.size() && med.size() <= sharp.size(), "dull %d <= medium %d <= sharp %d", (int) dull.size(), (int) med.size(), (int) sharp.size());
        // every kick has a slice within 15 ms before it
        int found = 0;
        for (int b = 1; b < 16; ++b)
            for (int s : med) if (std::abs (s - b * 0.5 * sr + 0.005 * sr) < 0.015 * sr) { ++found; break; }
        CHECK (found == 15, "slices on %d of 15 kicks", found);
        if (found != 15) for (int s : med) std::printf ("%d ", s);
        const auto grid = gridSlices ((int) x.size(), sr, { 120.0, 0.0 }, 1.0);
        CHECK (grid.size() == 17 || grid.size() == 16, "grid of 1-beat slices over 16 beats: %d", (int) grid.size());
        CHECK (std::abs (grid[1] - 22050) <= 1, "second grid slice at %d", grid[1]);
        const int z = nearestZeroCrossing (x, 12345, 2000);
        CHECK (z == 0 || (x[(size_t) z - 1] <= 0) != (x[(size_t) z] <= 0) || x[(size_t) z] == 0, "zero crossing");
    }

    {
        Audio a;
        a.sr = sr;
        a.ch.assign (2, std::vector<float> ((size_t) sr));
        for (int i = 0; i < (int) sr; ++i) a.ch[0][(size_t) i] = a.ch[1][(size_t) i] = (float) (0.5 * std::sin (2 * pi * 440 * i / sr));
        const auto slow = renderSlice (a, 0, (int) sr, 2.0, 0.0, false);
        CHECK (slow.frames() == (int) (2 * sr), "stretch x2 length %d", slow.frames());
        CHECK (std::abs (freqOf (slow.ch[0]) - 440) < 8, "stretch keeps pitch: %.1f Hz", freqOf (slow.ch[0]));
        const auto up = renderSlice (a, 0, (int) sr, 1.0, 12.0, false);
        CHECK (up.frames() == (int) sr, "shift keeps length %d", up.frames());
        CHECK (std::abs (freqOf (up.ch[0]) - 880) < 15, "+12 semitones: %.1f Hz", freqOf (up.ch[0]));
        const auto rev = renderSlice (a, 1000, 3000, 1.0, 0.0, true);
        CHECK (rev.frames() == 2000 && std::abs (rev.ch[0][1000] - a.ch[0][2000 - 1]) < 1e-6f, "reverse copies backwards");
    }

    {   // stems: a fake model that splits each chunk 10/20/30/40 % must give back the source exactly when summed,
        // through the resampling (48 kHz here) and the chunk crossfades, with stems at the source's rate and length
        Audio a;
        a.sr = 48000.0;
        a.ch.assign (2, std::vector<float> ((size_t) (3.3 * a.sr)));
        for (int i = 0; i < a.frames(); ++i)
        {
            a.ch[0][(size_t) i] = (float) (0.5 * std::sin (2 * pi * 220 * i / a.sr));
            a.ch[1][(size_t) i] = (float) (0.3 * std::sin (2 * pi * 330 * i / a.sr));
        }
        const int seg = 44100;   // 1 s chunks so the test crosses several joins
        StemModel split = [seg] (const float* in, float* out)
        {
            for (int s = 0; s < stemCount; ++s)
                for (int i = 0; i < 2 * seg; ++i) out[(size_t) s * 2 * seg + (size_t) i] = in[i] * 0.1f * (float) (s + 1);
            return true;
        };
        int calls = 0;
        const auto stems = separateStems (a, seg, split, [&] (float) { ++calls; return true; });
        CHECK (stems.size() == 4 && stems[3].frames() == a.frames() && stems[3].sr == a.sr, "4 stems at the source's length and rate");
        double err = 0;
        for (int c = 0; c < 2 && stems.size() == 4; ++c)
            for (int i = 500; i < a.frames() - 500; ++i)
            {
                float sum = 0;
                for (auto& st : stems) sum += st.ch[(size_t) c][(size_t) i];
                err = std::max (err, (double) std::abs (sum - a.ch[(size_t) c][(size_t) i]));
            }
        CHECK (err < 0.01, "stems sum back to the source (max error %.4f)", err);
        CHECK (stems.size() == 4 && std::abs (stems[1].ch[0][48000] - 0.2f * a.ch[0][48000]) < 0.01f, "each stem keeps its share");
        CHECK (calls >= 5, "progress reported per chunk (%d)", calls);
        CHECK (separateStems (a, seg, split, [] (float p) { return p < 0.5f; }).empty(), "cancel stops separation");
        CHECK (separateStems (a, seg, [] (const float*, float*) { return false; }, [] (float) { return true; }).empty(), "a failing model gives no stems");

        // the real model, when SPUD_STEM_MODEL points at htdemucs_fp16weights.onnx (it isn't in the repo)
        if (const char* m = std::getenv ("SPUD_STEM_MODEL"))
        {
            const auto lib = (std::filesystem::path (std::getenv ("SPUD_ORT_DIR") ? std::getenv ("SPUD_ORT_DIR") : ".") / SPUD_ORT_NAME).string();
            OnnxStemModel onnx (lib, m, 5);
            CHECK (onnx.error.empty(), "ONNX model loads: %s", onnx.error.c_str());
            Audio mix;   // a kick on every beat under a held vowel-like tone
            mix.sr = 44100.0;
            mix.ch.assign (2, std::vector<float> ((size_t) (8 * mix.sr)));
            for (int i = 0; i < mix.frames(); ++i)
            {
                const double t = i / mix.sr, b = std::fmod (t, 0.5);
                const float v = (float) (0.8 * std::exp (-b * 30) * std::sin (2 * pi * (50 + 100 * std::exp (-b * 40)) * b)
                                        + 0.1 * (std::sin (2 * pi * 220 * t) + 0.5 * std::sin (2 * pi * 660 * t) + 0.3 * std::sin (2 * pi * 1100 * t)));
                mix.ch[0][(size_t) i] = mix.ch[1][(size_t) i] = v;
            }
            const auto real = separateStems (mix, stemSegment, [&] (const float* i, float* o) { return onnx.run (i, o); }, [] (float) { return true; });
            CHECK (real.size() == 4, "real model separates: %s", onnx.error.c_str());
            if (real.size() == 4)
            {
                double e[4] = {}, eMix = 0, eSum = 0;
                for (int i = 0; i < mix.frames(); ++i)
                {
                    float sum = 0;
                    for (int s = 0; s < 4; ++s) { e[s] += real[(size_t) s].ch[0][(size_t) i] * real[(size_t) s].ch[0][(size_t) i]; sum += real[(size_t) s].ch[0][(size_t) i]; }
                    eMix += mix.ch[0][(size_t) i] * mix.ch[0][(size_t) i];
                    eSum += (sum - mix.ch[0][(size_t) i]) * (sum - mix.ch[0][(size_t) i]);
                }
                std::printf ("real stems energy: drums %.1f bass %.1f other %.1f vocals %.1f, residual %.1f dB\n", 10 * std::log10 (e[0] / eMix),
                             10 * std::log10 (e[1] / eMix), 10 * std::log10 (e[2] / eMix), 10 * std::log10 (e[3] / eMix), 10 * std::log10 (eSum / eMix));
                CHECK (e[0] > e[2] && e[0] > e[3], "the kicks land in the drums stem");
                CHECK (eSum < eMix * 0.1, "real stems add up to the mix within 10 dB");
            }
        }
    }

    std::printf (failures ? "%d check(s) failed\n" : "all checks passed\n", failures);
    return failures ? 1 : 0;
}
