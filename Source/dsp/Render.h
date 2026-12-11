#pragma once
// Renders one slice of the source at the target tempo and pitch (offline, with Signalsmith Stretch).
// Slices are rendered in the background whenever tempo, key or the slice changes, so playback is a plain copy.
#include "Analysis.h"
#include <algorithm>
#include <cmath>
#include <signalsmith-stretch/signalsmith-stretch.h>

namespace spud
{
// timeRatio: output length / input length (2 = twice as long). semitones: pitch shift, tempo kept.
inline Audio renderSlice (const Audio& src, int start, int end, double timeRatio, double semitones, bool reverse)
{
    Audio out;
    out.sr = src.sr;
    start = std::clamp (start, 0, src.frames());
    end = std::clamp (end, start, src.frames());
    const int inLen = end - start;
    const int outLen = std::max (1, (int) std::lround (inLen * timeRatio));
    const int chans = (int) src.ch.size();
    out.ch.assign ((size_t) chans, std::vector<float> ((size_t) outLen, 0.0f));
    if (inLen <= 0) return out;

    if (std::abs (timeRatio - 1.0) < 1e-6 && std::abs (semitones) < 1e-6)
        for (int c = 0; c < chans; ++c) std::copy_n (src.ch[(size_t) c].begin() + start, inLen, out.ch[(size_t) c].begin());
    else
    {
        signalsmith::stretch::SignalsmithStretch<float> st;
        st.presetDefault (chans, (float) src.sr);
        st.setTransposeSemitones ((float) semitones);
        std::vector<const float*> in ((size_t) chans);
        std::vector<float*> o ((size_t) chans);
        for (int c = 0; c < chans; ++c) { in[(size_t) c] = src.ch[(size_t) c].data() + start; o[(size_t) c] = out.ch[(size_t) c].data(); }
        st.exact (in.data(), inLen, o.data(), outLen);
    }

    for (auto& c : out.ch)
    {
        if (reverse) std::reverse (c.begin(), c.end());
        // anti-click fades: 2 ms in and out
        const int f = std::min (outLen / 2, (int) (0.002 * src.sr));
        for (int i = 0; i < f; ++i)
        {
            const float g = (float) i / (float) f;
            c[(size_t) i] *= g;
            c[(size_t) (outLen - 1 - i)] *= g;
        }
    }
    return out;
}
} // namespace spud
