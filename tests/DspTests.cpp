// Offline checks for the analysis and rendering code (no JUCE). Run: spud_tests
#include "dsp/Analysis.h"
#include "dsp/Render.h"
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
static std::vector<float> chords (std::initializer_list<std::initializer_list<int>> prog, double cents = 0.0)
{
    std::vector<float> x;
    for (auto& ch : prog)
        for (int i = 0; i < (int) sr; ++i)
        {
            double v = 0;
            for (int n : ch)
            {
                const double f = 440.0 * std::pow (2.0, (n - 69 + cents / 100.0) / 12.0);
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
        const auto em = detectKey (chords ({ { 52, 55, 59 }, { 48, 52, 55 }, { 55, 59, 62 }, { 50, 54, 57 } }, 40.0), sr);  // Em C G D, 40 cents sharp
        CHECK (em.tonic == 4 && em.minor, "detuned E minor detected as %s", keyName (em.tonic, em.minor).c_str());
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

    std::printf (failures ? "%d check(s) failed\n" : "all checks passed\n", failures);
    return failures ? 1 : 0;
}
