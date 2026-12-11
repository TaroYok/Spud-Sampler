#pragma once
// The chop: slice markers over the source, each with its MIDI key and playback settings.
// A slice runs from its marker to the next one (Slicex style), so markers alone define the regions.
#include <algorithm>
#include <vector>

struct Slice
{
    int start = 0;          // sample position in the source
    int note = 60;          // MIDI key that plays it
    float gain = 0.0f;      // dB
    float filter = 0.0f;    // -1 low-pass .. 0 off .. +1 high-pass
    float attack = 1.0f;    // ms
    float release = 30.0f;  // ms
    float semis = 0.0f, cents = 0.0f;
    bool reverse = false;
    bool oneShot = true;    // false: plays while the key is held (gate)
    bool poly = false;      // false: a new hit cuts this slice's previous one
    int cutGroup = 0;       // 0 none; slices in the same group stop each other

    bool sameSound (const Slice& o) const { return start == o.start && semis == o.semis && cents == o.cents && reverse == o.reverse; }
};

enum class KeyMap { allKeys, whiteKeys, blackKeys };

inline bool isBlackKey (int note) { const int n = note % 12; return n == 1 || n == 3 || n == 6 || n == 8 || n == 10; }

// Slicex "Assign to all": slices take consecutive keys of the chosen kind, upward from startNote.
inline void assignNotes (std::vector<Slice>& slices, KeyMap map, int startNote)
{
    int n = startNote;
    for (auto& s : slices)
    {
        while (n < 127 && ((map == KeyMap::whiteKeys && isBlackKey (n)) || (map == KeyMap::blackKeys && ! isBlackKey (n)))) ++n;
        s.note = std::min (n, 127);
        ++n;
    }
}

// Slice end = next marker (or the end of the source).
inline int sliceEnd (const std::vector<Slice>& slices, size_t i, int frames)
{
    return i + 1 < slices.size() ? slices[i + 1].start : frames;
}

inline void sortSlices (std::vector<Slice>& slices)
{
    std::stable_sort (slices.begin(), slices.end(), [] (const Slice& a, const Slice& b) { return a.start < b.start; });
}
