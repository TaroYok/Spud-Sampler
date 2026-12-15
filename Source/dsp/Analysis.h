#pragma once
// Offline analysis of a loaded sample: tempo and beatgrid, musical key, transient and grid slicing.
// Plain C++ (no JUCE) so the test runner can check it directly.
#include <string>
#include <vector>

namespace spud
{
struct Audio
{
    std::vector<std::vector<float>> ch;   // one vector per channel, equal lengths
    double sr = 44100.0;
    int frames() const { return ch.empty() ? 0 : (int) ch[0].size(); }
};

std::vector<float> mixToMono (const Audio&);

// Spectral-flux onset strength, one value per hop.
struct Onsets
{
    std::vector<float> env;
    std::vector<float> low;   // flux below ~150 Hz (kick drums), used to place the beatgrid
    std::vector<float> energy;   // mean square per block of `block` samples, to start slices before the attack
    int hop = 512, block = 128;
    double sr = 44100.0;
};
Onsets onsetEnvelope (const std::vector<float>& mono, double sr);

struct Tempo
{
    double bpm = 120.0;
    double firstBeat = 0.0;   // seconds: where the beatgrid starts
};
Tempo detectTempo (const Onsets&);

struct Key
{
    int tonic = 0;            // 0 = C .. 11 = B
    bool minor = false;
    float confidence = 0.0f;  // 0..1
};
Key detectKey (const std::vector<float>& mono, double sr);
std::string keyName (int tonic, bool minor);   // "A minor"
std::string camelot (int tonic, bool minor);   // "8A"

// Slice start positions in samples, sorted, always starting with 0, at most maxSlices.
// sensitivity: 0 = dull (phrases) .. 0.5 = medium (words) .. 1 = sharp (syllables).
std::vector<int> transientSlices (const Onsets&, int frames, float sensitivity, int maxSlices = 128);
std::vector<int> gridSlices (int frames, double sr, const Tempo&, double beatsPerSlice);
int nearestZeroCrossing (const std::vector<float>& mono, int pos, int radius);
} // namespace spud
