#pragma once
// Stem separation (vocals, drums, bass, melody) around any 4-stem model that takes fixed 44.1 kHz stereo chunks,
// as HTDemucs does. Resamples to 44.1 kHz, runs overlapping chunks, crossfades them, and resamples each stem back,
// so the stems line up sample for sample with the source. Plain C++ (no JUCE, no ONNX) so the tests can check it.
#include "Analysis.h"
#include <cmath>
#include <functional>

namespace spud
{
constexpr int stemCount = 4;
inline const char* const stemNames[stemCount] = { "drums", "bass", "other", "vocals" };   // the model's output order
constexpr double stemRate = 44100.0;
constexpr int stemSegment = 343980;   // 7.8 s, what HTDemucs was exported with

// in: 2 x segment samples (left then right). out: 4 stems x 2 channels x segment. false = failed.
using StemModel = std::function<bool (const float* in, float* out)>;

// Hann-windowed sinc, for whole files (offline).
inline std::vector<float> resample (const std::vector<float>& x, double from, double to, int frames = -1)
{
    if (std::abs (from - to) < 1e-6) return frames < 0 ? x : std::vector<float> (x.begin(), x.begin() + std::min ((int) x.size(), frames));
    const double ratio = to / from, fc = std::min (1.0, ratio), pi = 3.14159265358979323846;
    constexpr int taps = 16;
    const int n = frames >= 0 ? frames : (int) std::floor (x.size() * ratio);
    std::vector<float> y ((size_t) n, 0.0f);
    for (int i = 0; i < n; ++i)
    {
        const double t = i / ratio;
        const int c = (int) std::floor (t);
        double s = 0, ws = 0;
        for (int k = std::max (0, c - taps + 1); k <= std::min ((int) x.size() - 1, c + taps); ++k)
        {
            const double d = t - k, a = pi * d * fc;
            const double h = (d == 0 ? 1.0 : std::sin (a) / a) * (0.5 + 0.5 * std::cos (pi * d / taps));
            s += x[(size_t) k] * h;
            ws += h;
        }
        y[(size_t) i] = ws != 0 ? (float) (s / ws) : 0.0f;
    }
    return y;
}

// Returns stemCount stems at the source's rate and length, or nothing if the model failed or progress returned false (cancel).
inline std::vector<Audio> separateStems (const Audio& src, int segment, const StemModel& model, const std::function<bool (float)>& progress)
{
    if (src.frames() == 0 || src.ch.empty()) return {};
    const auto& l0 = src.ch[0];
    const auto& r0 = src.ch.size() > 1 ? src.ch[1] : src.ch[0];
    const std::vector<float> in[2] = { resample (l0, src.sr, stemRate), resample (r0, src.sr, stemRate) };
    const int total = (int) in[0].size(), overlap = segment / 4, stride = segment - overlap;
    const int chunks = std::max (1, (total + stride - 1) / stride);

    std::vector<float> win ((size_t) segment, 1.0f), weight ((size_t) total, 0.0f);
    for (int i = 0; i < overlap; ++i) win[(size_t) i] = win[(size_t) (segment - 1 - i)] = (float) (i + 1) / (float) (overlap + 1);
    std::vector<std::vector<float>> out ((size_t) stemCount * 2, std::vector<float> ((size_t) total, 0.0f));
    std::vector<float> x ((size_t) segment * 2), y ((size_t) segment * 2 * stemCount);

    for (int c = 0; c < chunks; ++c)
    {
        if (! progress ((float) c / (float) chunks)) return {};
        const int start = c * stride, len = std::min (segment, total - start);
        std::fill (x.begin(), x.end(), 0.0f);
        for (int ch = 0; ch < 2; ++ch) std::copy_n (in[ch].begin() + start, len, x.begin() + (ptrdiff_t) ch * segment);
        if (! model (x.data(), y.data())) return {};
        for (int s = 0; s < stemCount * 2; ++s)
            for (int i = 0; i < len; ++i) out[(size_t) s][(size_t) (start + i)] += y[(size_t) s * segment + (size_t) i] * win[(size_t) i];
        for (int i = 0; i < len; ++i) weight[(size_t) (start + i)] += win[(size_t) i];
    }
    if (! progress (1.0f)) return {};

    std::vector<Audio> stems ((size_t) stemCount);
    for (int s = 0; s < stemCount; ++s)
    {
        stems[(size_t) s].sr = src.sr;
        for (int ch = 0; ch < 2; ++ch)
        {
            auto& o = out[(size_t) (s * 2 + ch)];
            for (int i = 0; i < total; ++i) o[(size_t) i] /= std::max (weight[(size_t) i], 1e-6f);
            stems[(size_t) s].ch.push_back (resample (o, stemRate, src.sr, src.frames()));
            std::vector<float>().swap (o);
        }
    }
    return stems;
}
} // namespace spud
