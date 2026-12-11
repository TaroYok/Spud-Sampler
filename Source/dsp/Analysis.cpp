#include "Analysis.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <numeric>

namespace spud
{
namespace
{
constexpr double pi = 3.14159265358979323846;

// In-place radix-2 FFT (n must be a power of two). Analysis is offline, so plain and simple is fine.
void fft (std::vector<std::complex<float>>& a)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap (a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const auto w = std::polar (1.0f, (float) (-2.0 * pi / (double) len));
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<float> wk (1.0f, 0.0f);
            for (size_t k = 0; k < len / 2; ++k, wk *= w)
            {
                const auto u = a[i + k], v = a[i + k + len / 2] * wk;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
            }
        }
    }
}

// Magnitude spectra of Hann-windowed frames; calls f(frameIndex, magnitudes) for each.
template <class F>
void spectra (const std::vector<float>& x, int size, int hop, F&& f)
{
    std::vector<float> win ((size_t) size);
    for (int i = 0; i < size; ++i) win[(size_t) i] = 0.5f - 0.5f * (float) std::cos (2.0 * pi * i / size);
    std::vector<std::complex<float>> buf ((size_t) size);
    std::vector<float> mag ((size_t) size / 2);
    const int n = (int) x.size();
    for (int frame = 0, start = 0; start < n; ++frame, start += hop)
    {
        for (int i = 0; i < size; ++i)
            buf[(size_t) i] = start + i < n ? x[(size_t) (start + i)] * win[(size_t) i] : 0.0f;
        fft (buf);
        for (int i = 0; i < size / 2; ++i) mag[(size_t) i] = std::abs (buf[(size_t) i]);
        f (frame, mag);
    }
}

float interp (const std::vector<float>& v, double pos)
{
    const auto i = (size_t) pos;
    if (i + 1 >= v.size()) return 0.0f;
    const float t = (float) (pos - (double) i);
    return v[i] + t * (v[i + 1] - v[i]);
}
} // namespace

std::vector<float> mixToMono (const Audio& a)
{
    std::vector<float> m ((size_t) a.frames(), 0.0f);
    if (a.ch.empty()) return m;
    const float k = 1.0f / (float) a.ch.size();
    for (auto& c : a.ch)
        for (size_t i = 0; i < m.size(); ++i) m[i] += c[i] * k;
    return m;
}

Onsets onsetEnvelope (const std::vector<float>& mono, double sr)
{
    Onsets o;
    o.sr = sr;
    o.hop = sr > 60000.0 ? 1024 : 512;
    std::vector<float> prev;
    spectra (mono, o.hop * 2, o.hop, [&] (int, const std::vector<float>& mag)
    {
        float flux = 0.0f, low = 0.0f;
        const size_t lowBins = (size_t) (150.0 * (o.hop * 2) / sr) + 1;
        if (! prev.empty())
            for (size_t i = 1; i < mag.size(); ++i)
            {
                flux += std::max (0.0f, std::log1p (100.0f * mag[i]) - std::log1p (100.0f * prev[i]));
                if (i <= lowBins) low += std::max (0.0f, mag[i] - prev[i]);
            }
        o.env.push_back (flux);
        o.low.push_back (low);
        prev = mag;
    });
    return o;
}

Tempo detectTempo (const Onsets& o)
{
    Tempo t;
    if (o.env.size() < 16) return t;
    // remove the slowly moving floor so only the beats correlate
    std::vector<float> e (o.env.size());
    for (size_t i = 0; i < e.size(); ++i)
    {
        const size_t a = i < 8 ? 0 : i - 8, b = std::min (e.size(), i + 9);
        const float mean = std::accumulate (o.env.begin() + (long) a, o.env.begin() + (long) b, 0.0f) / (float) (b - a);
        e[i] = std::max (0.0f, o.env[i] - mean);
    }
    const double fps = o.sr / o.hop;
    double best = -1.0;
    for (double bpm = 70.0; bpm <= 180.0; bpm += 0.05)
    {
        const double lag = fps * 60.0 / bpm;
        double ac = 0.0;
        for (size_t i = 0; i + (size_t) lag + 1 < e.size(); ++i) ac += e[i] * interp (e, (double) i + lag);
        // the comb also rewards two and four beats later, which picks the right beat length out of near misses
        for (int m = 2; m <= 4; m += 2)
            for (size_t i = 0; i + (size_t) (m * lag) + 1 < e.size(); ++i) ac += 0.5 * e[i] * interp (e, (double) i + m * lag);
        const double w = std::exp (-0.5 * std::pow (std::log2 (bpm / 120.0) / 0.9, 2.0));   // mild preference near 120
        if (ac * w > best) { best = ac * w; t.bpm = bpm; }
    }
    // beatgrid: the tempo (within 1 BPM of the estimate) and offset whose grid lands on the most low-end (kick)
    // energy, plus some of the overall onsets. Over a whole loop this pins the tempo far finer than the lag search.
    const float lowMax = std::max (1e-9f, *std::max_element (o.low.begin(), o.low.end()));
    const float eMax = std::max (1e-9f, *std::max_element (e.begin(), e.end()));
    std::vector<float> g (e.size());
    for (size_t i = 0; i < g.size(); ++i) g[i] = o.low[i] / lowMax + 0.25f * e[i] / eMax;
    const double coarse = t.bpm;
    double bestPhase = 0.0, bestScore = -1.0;
    for (double bpm = coarse - 1.0; bpm <= coarse + 1.0; bpm += 0.02)
    {
        const double period = fps * 60.0 / bpm;
        for (double ph = 0.0; ph < period; ph += 0.25)
        {
            double s = 0.0;
            for (double p = ph; p + 1 < (double) g.size(); p += period) s += interp (g, p);
            if (s > bestScore + 1e-9) { bestScore = s; bestPhase = ph; t.bpm = bpm; }
        }
    }
    if (std::abs (t.bpm - std::round (t.bpm)) < 0.15) t.bpm = std::round (t.bpm);   // loops are almost always whole BPM
    // frame i's window is centred on (i + 1) hops, where an attack makes its flux peak
    t.firstBeat = std::max (0.0, (bestPhase + 1.0) * o.hop / o.sr);
    return t;
}

Key detectKey (const std::vector<float>& mono, double sr)
{
    // Krumhansl-Kessler key profiles
    static const double major[12] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
    static const double minor[12] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
    double chroma[12] = {};
    const int size = sr > 60000.0 ? 16384 : 8192;
    spectra (mono, size, size / 2, [&] (int, const std::vector<float>& mag)
    {
        for (size_t i = 1; i < mag.size(); ++i)
        {
            const double f = (double) i * sr / size;
            if (f < 60.0 || f > 2000.0) continue;
            const int pc = (((int) std::lround (12.0 * std::log2 (f / 440.0)) + 9) % 12 + 12) % 12;   // 0 = C
            chroma[pc] += std::sqrt ((double) mag[i]);
        }
    });
    auto corr = [&] (const double* prof, int tonic)
    {
        double mx = 0, my = 0;
        for (int i = 0; i < 12; ++i) { mx += chroma[(i + tonic) % 12]; my += prof[i]; }
        mx /= 12; my /= 12;
        double sxy = 0, sxx = 0, syy = 0;
        for (int i = 0; i < 12; ++i)
        {
            const double x = chroma[(i + tonic) % 12] - mx, y = prof[i] - my;
            sxy += x * y; sxx += x * x; syy += y * y;
        }
        return sxx > 0 ? sxy / std::sqrt (sxx * syy) : 0.0;
    };
    Key k;
    double best = -2, second = -2;
    for (int m = 0; m < 2; ++m)
        for (int t = 0; t < 12; ++t)
        {
            const double r = corr (m ? minor : major, t);
            if (r > best) { second = best; best = r; k.tonic = t; k.minor = m == 1; }
            else if (r > second) second = r;
        }
    k.confidence = (float) std::clamp ((best - second) * 8.0 + std::max (0.0, best) * 0.4, 0.0, 1.0);
    return k;
}

std::string keyName (int tonic, bool minor)
{
    static const char* names[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    return std::string (names[((tonic % 12) + 12) % 12]) + (minor ? " minor" : " major");
}

std::string camelot (int tonic, bool minor)
{
    // C major = 8B, A minor = 8A; each fifth up adds one
    const int t = ((tonic % 12) + 12) % 12;
    const int fromC = (t * 7) % 12;                            // steps of a fifth from C (or A for minor)
    const int fromA = (((t - 9) * 7) % 12 + 12) % 12;
    const int n = ((minor ? fromA : fromC) + 7) % 12 + 1;
    return std::to_string (n) + (minor ? "A" : "B");
}

std::vector<int> transientSlices (const Onsets& o, int frames, float sensitivity)
{
    std::vector<int> out { 0 };
    if (o.env.size() < 3) return out;
    // broadband onsets (snares, hats, notes) plus low-end onsets (kicks), each scaled to its own peak
    const float eMax = std::max (1e-9f, *std::max_element (o.env.begin(), o.env.end()));
    const float lMax = std::max (1e-9f, *std::max_element (o.low.begin(), o.low.end()));
    std::vector<float> e (o.env.size());
    for (size_t i = 0; i < e.size(); ++i) e[i] = o.env[i] / eMax + o.low[i] / lMax;
    double mean = 0, var = 0;
    for (float v : e) mean += v;
    mean /= (double) e.size();
    for (float v : e) var += (v - mean) * (v - mean);
    const double sd = std::sqrt (var / (double) e.size());
    const double k = 2.0 - 1.8 * std::clamp ((double) sensitivity, 0.0, 1.0);   // dull 2 sd .. sharp 0.2 sd
    const int gap = std::max (1, (int) (0.09 * o.sr / o.hop));                   // at least 90 ms apart
    int last = -gap;
    for (int i = 1; i + 1 < (int) e.size(); ++i)
    {
        const bool peak = e[(size_t) i] >= e[(size_t) i - 1] && e[(size_t) i] > e[(size_t) i + 1];
        if (! peak || e[(size_t) i] < mean + k * sd || i - last < gap) continue;
        const int pos = i * o.hop + o.hop / 2;   // a few ms ahead of the attack
        if (pos > o.hop && pos < frames) out.push_back (pos);
        last = i;
    }
    return out;
}

std::vector<int> gridSlices (int frames, double sr, const Tempo& t, double beatsPerSlice)
{
    std::vector<int> out { 0 };
    const double step = 60.0 / t.bpm * beatsPerSlice * sr;
    if (step < 16) return out;
    double p = std::fmod (t.firstBeat * sr, step);
    for (; p < frames; p += step)
        if (p > 0.02 * sr) out.push_back ((int) std::lround (p));   // no sliver of a slice before the first grid line
    return out;
}

int nearestZeroCrossing (const std::vector<float>& x, int pos, int radius)
{
    const int n = (int) x.size();
    if (pos <= 0 || pos >= n) return std::clamp (pos, 0, n);
    for (int d = 0; d <= radius; ++d)
        for (int p : { pos - d, pos + d })
            if (p > 0 && p < n && (x[(size_t) p - 1] <= 0.0f) != (x[(size_t) p] <= 0.0f)) return p;
    return pos;
}
} // namespace spud
