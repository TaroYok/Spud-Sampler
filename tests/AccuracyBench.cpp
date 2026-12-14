// Tempo and key accuracy on synthetic loops in common styles (not part of ctest). Run: spud_bench [-v]
// Each case is drums + bass + chords in a known key and tempo, with swing, detuning, noise and different lengths.
#include "dsp/Analysis.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>

using namespace spud;
static constexpr double pi = 3.14159265358979323846;

struct Style
{
    const char* name;
    double bpm;
    const char *kick, *snare, *hat, *open;   // 16 steps per bar, 'x' = hit
    double swing;                            // delay of odd 16ths, as a fraction of a 16th
    bool drums = true;
};

static const Style styles[] = {
    { "house",     124, "x...x...x...x...", "....x.......x...", "x.x.x.x.x.x.x.x.", "..x...x...x...x.", 0.0 },
    { "techno",    132, "x...x...x...x...", "................", "xxxxxxxxxxxxxxxx", "..x...x...x...x.", 0.0 },
    { "boombap",    90, "x......x..x.....", "....x.......x...", "x.x.x.x.x.x.x.x.", "................", 0.55 },
    { "lofi",       76, "x.....x...x.....", "....x.......x...", "x.x.x.x.x.x.x.x.", "................", 0.6 },
    { "trap",      140, "x.........x..x..", "........x.......", "xxxxxxxxxxxxxxxx", "................", 0.0 },
    { "dnb",       174, "x.........x.....", "....x.......x...", "x.x.x.x.x.x.x.x.", "................", 0.0 },
    { "dembow",     96, "x...x...x...x...", "...x..x....x..x.", "x.x.x.x.x.x.x.x.", "................", 0.0 },
    { "funk",      108, "x..x..x...x..x..", "....x.......x...", "xxxxxxxxxxxxxxxx", "................", 0.2 },
    { "pop",       118, "x.......x.x.....", "....x.......x...", "x.x.x.x.x.x.x.x.", "................", 0.0 },
    { "rnb",        84, "x......x.x......", "....x.......x...", "x.x.x.x.x.x.x.x.", "................", 0.35 },
    { "ballad",     72, "", "", "", "", 0.0, false },
    { "chords",    100, "", "", "", "", 0.0, false },
};

// scale degrees (0..6) of each chord's root, and whether the progression is minor
struct Prog { int deg[4]; bool minor; };
static const Prog progs[] = {
    { { 0, 4, 5, 3 }, false },   // I V vi IV
    { { 1, 4, 0, 0 }, false },   // ii V I I
    { { 0, 3, 4, 0 }, false },   // I IV V I
    { { 0, 5, 2, 6 }, true },    // i VI III VII
    { { 0, 3, 4, 0 }, true },    // i iv v i
    { { 0, 6, 5, 6 }, true },    // i VII VI VII
};

static int scaleNote (int tonic, bool minor, int degree)
{
    static const int maj[7] = { 0, 2, 4, 5, 7, 9, 11 }, min[7] = { 0, 2, 3, 5, 7, 8, 10 };
    const int oct = degree / 7, d = degree % 7;
    return tonic + 12 * oct + (minor ? min : maj)[d];
}

static void addTone (std::vector<float>& x, double sr, double start, double len, double hz, double amp, int harmonics, double decay)
{
    const int a = (int) (start * sr), n = (int) (len * sr);
    for (int i = 0; i < n && a + i < (int) x.size(); ++i)
    {
        const double t = i / sr, env = std::min (1.0, t * 200) * std::exp (-t * decay) * std::min (1.0, (len - t) * 50);
        double v = 0;
        for (int h = 1; h <= harmonics; ++h) v += std::sin (2 * pi * hz * h * t) / h;
        x[(size_t) (a + i)] += (float) (amp * env * v);
    }
}

static std::vector<float> render (const Style& s, int tonic, bool minor, const Prog& p, int bars, double cents, double noise, double sr, unsigned seed, int rot)
{
    const double beat = 60.0 / s.bpm, step = beat / 4, lead = 0.1;
    std::vector<float> x ((size_t) ((lead + bars * 4 * beat + 1.0) * sr), 0.0f);
    std::mt19937 rng (seed);
    std::uniform_real_distribution<float> u (-1.0f, 1.0f);
    const double tune = std::pow (2.0, cents / 1200.0);
    auto hz = [&] (int midi) { return 440.0 * tune * std::pow (2.0, (midi - 69) / 12.0); };
    for (int bar = 0; bar < bars; ++bar)
    {
        const double b0 = lead + bar * 4 * beat;
        if (s.drums)
            for (int st = 0; st < 16; ++st)
            {
                const double t = b0 + st * step + (st % 2 ? s.swing * step : 0.0);
                const int k = (int) (t * sr);
                if (s.kick[st] == 'x')
                    for (int i = 0; i < (int) (0.2 * sr) && k + i < (int) x.size(); ++i)
                    {
                        const double tt = i / sr;
                        x[(size_t) (k + i)] += (float) (0.8 * std::exp (-tt * 18) * std::sin (2 * pi * (45 * tt + 110 / 35.0 * (1 - std::exp (-tt * 35)))));
                    }
                if (s.snare[st] == 'x')
                    for (int i = 0; i < (int) (0.18 * sr) && k + i < (int) x.size(); ++i)
                    {
                        const double tt = i / sr;
                        x[(size_t) (k + i)] += (float) (0.5 * std::exp (-tt * 25) * u (rng) + 0.3 * std::exp (-tt * 40) * std::sin (2 * pi * 190 * tt));
                    }
                const bool open = s.open[st] == 'x';
                if (s.hat[st] == 'x' || open)
                {
                    float prev = 0;
                    const double amp = (st % 4 == 0 ? 0.18 : 0.12) * (0.8 + 0.2 * u (rng));
                    for (int i = 0; i < (int) ((open ? 0.15 : 0.04) * sr) && k + i < (int) x.size(); ++i)
                    {
                        const float w = u (rng), hp = w - prev;   // crude high-pass
                        prev = w;
                        x[(size_t) (k + i)] += (float) (amp * std::exp (-i / sr * (open ? 20 : 120)) * hp);
                    }
                }
            }
        // one chord per bar: bass on the root (pulsing 8ths with drums, held without), chord pad, a few melody notes
        const int deg = p.deg[(bar + rot) % 4];
        const int root = scaleNote (tonic, minor, deg) + 36;
        if (s.drums)
            for (int e = 0; e < 8; e += (e % 3 == 0 ? 3 : 2))
                addTone (x, sr, b0 + e * beat / 2, beat * 0.45, hz (root), 0.25, 3, 6);
        else
            addTone (x, sr, b0, 4 * beat, hz (root), 0.2, 3, 0.8);
        for (int v = 0; v < 3; ++v)
        {
            const int n = scaleNote (tonic, minor, deg + 2 * v) + 60;
            if (s.drums) addTone (x, sr, b0, 4 * beat, hz (n), 0.06, 6, 0.6);
            else for (int q = 0; q < 4; ++q) addTone (x, sr, b0 + q * beat, beat, hz (n), 0.08, 6, 3);   // repeated piano-ish chords
        }
        for (int q = 0; q < 4; ++q)
        {
            const int d = deg + (int) (rng() % 5);
            addTone (x, sr, b0 + q * beat + (rng() % 2) * beat / 2, beat / 2, hz (scaleNote (tonic, minor, d) + 72), 0.05, 4, 5);
        }
    }
    for (auto& v : x) v += (float) (noise * u (rng));
    return x;
}

int main (int argc, char** argv)
{
    const bool verbose = argc > 1 && std::strcmp (argv[1], "-v") == 0;
    const bool keyOnly = std::getenv ("KEYONLY") != nullptr;
    int n = 0, tOk = 0, tOct = 0, kOk = 0, kRel = 0, kFifth = 0, kPar = 0;
    unsigned seed = 7;
    for (const auto& s : styles)
        for (int variant = 0; variant < 6; ++variant)
        {
            std::mt19937 rng (seed++);
            const auto& p = progs[rng() % 6];
            const int tonic = (int) (rng() % 12);
            const int bars = variant == 5 ? 48 : (variant % 2 ? 8 : 4);   // 4 / 8 bar loops and one longer section
            const double cents = variant == 3 ? 35.0 : variant == 4 ? -20.0 : 0.0;
            const double noise = variant == 2 ? 0.03 : 0.002;
            const double sr = variant == 1 ? 48000.0 : 44100.0;
            const double bpm = s.bpm + (variant == 4 ? 3 : 0);
            const int rot = std::getenv ("ROT") && variant % 2 == 0 ? 1 : 0;   // loop starts on the second chord
            Style st = s;
            st.bpm = bpm;
            const auto x = render (st, tonic, p.minor, p, bars, cents, noise, sr, seed * 31, rot);
            const auto t = keyOnly ? Tempo { bpm, 0 } : detectTempo (onsetEnvelope (x, sr));
            const auto k = detectKey (x, sr);
            ++n;
            const bool tempoOk = std::abs (t.bpm - bpm) < 0.5;
            const double r = t.bpm / bpm;
            const bool oct = ! tempoOk && (std::abs (r - 2) < 0.02 || std::abs (r - 0.5) < 0.01 || std::abs (r - 1.5) < 0.02 || std::abs (r - 2.0 / 3) < 0.01);
            tOk += tempoOk;
            tOct += oct;
            const int rel = p.minor ? (tonic + 3) % 12 : (tonic + 9) % 12;
            const bool keyOk = k.tonic == tonic && k.minor == p.minor;
            const bool relOk = k.tonic == rel && k.minor != p.minor;
            const bool fifth = k.minor == p.minor && ((k.tonic - tonic + 12) % 12 == 7 || (k.tonic - tonic + 12) % 12 == 5);
            const bool par = k.tonic == tonic && k.minor != p.minor;
            kOk += keyOk; kRel += relOk; kFifth += fifth; kPar += par;
            if (verbose || ! tempoOk || (! keyOk && ! keyOnly))
                std::printf ("%-8s v%d %5.1f -> %6.2f %s   %-9s -> %-9s %s\n", s.name, variant, bpm, t.bpm, tempoOk ? "  " : oct ? "x2" : "!!",
                             keyName (tonic, p.minor).c_str(), keyName (k.tonic, k.minor).c_str(),
                             keyOk ? "" : relOk ? "relative" : fifth ? "fifth" : par ? "parallel" : "!!");
        }
    std::printf ("\nTEMPO  %d/%d exact (%.0f%%), %d octave/half errors\n", tOk, n, 100.0 * tOk / n, tOct);
    std::printf ("KEY    %d/%d exact (%.0f%%), %d relative, %d fifth, %d parallel\n", kOk, n, 100.0 * kOk / n, kRel, kFifth, kPar);
}
