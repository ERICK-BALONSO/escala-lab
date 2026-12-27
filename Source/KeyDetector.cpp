#include "KeyDetector.h"
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <cmath>

namespace
{
    // [mayor / menor][graves, medios, agudos][distancia a la tónica en semitonos]
    constexpr float weights[2][3][12] = {
        {
            { 4.012f, -2.226f, 0.484f, -2.087f, 0.762f, -0.273f, -0.835f, 2.818f, -1.371f, -0.459f, -2.617f, -1.486f },
            { 7.107f, -2.464f, 0.091f, -1.828f, 3.140f, 0.104f, -4.116f, 4.486f, -2.204f, -0.899f, -4.768f, 0.119f },
            { 2.303f, -2.017f, 1.024f, -1.688f, 2.687f, -0.704f, -1.166f, 1.874f, -0.632f, -0.103f, -1.968f, 1.484f },
        },
        {
            { 4.593f, 0.198f, -0.610f, -0.113f, -0.936f, -0.392f, -0.388f, 3.047f, 0.015f, -1.382f, -0.216f, -0.639f },
            { 5.389f, -2.218f, -0.387f, 4.415f, -0.914f, -1.586f, -0.830f, 4.366f, -2.880f, -4.045f, 0.023f, -0.859f },
            { 1.395f, -2.640f, -0.737f, 1.150f, -0.568f, -0.471f, 0.380f, 2.604f, -1.877f, -1.038f, 1.502f, -0.756f },
        },
    };

    struct Peak { float freq, mag; };
}

KeyDetector::Result KeyDetector::detect (const std::vector<float>& mono, const std::function<void (float)>& progress, const std::function<bool()>& shouldStop)
{
    Result res;
    constexpr int order = 13, N = 1 << order, hop = N / 2;   // ventana larga: separa bien las notas graves
    juce::dsp::FFT fft (order);
    std::vector<float> window ((size_t) N), buf ((size_t) N * 2);
    for (int i = 0; i < N; ++i) window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) (N - 1));

    // ---- 1. Los picos de cada momento (ahí están las notas) y la afinación general ----
    std::vector<std::vector<Peak>> frames;
    double tx = 0, ty = 0;
    const int numFrames = juce::jmax (1, ((int) mono.size() - N) / hop);
    for (int t = 0; t < numFrames; ++t)
    {
        if ((t & 31) == 0)
        {
            if (shouldStop && shouldStop()) return res;
            if (progress) progress ((float) t / (float) numFrames);
        }
        std::fill (buf.begin(), buf.end(), 0.0f);
        for (int i = 0; i < N && (size_t) (t * hop + i) < mono.size(); ++i) buf[(size_t) i] = mono[(size_t) (t * hop + i)] * window[(size_t) i];
        fft.performFrequencyOnlyForwardTransform (buf.data(), true);

        std::vector<Peak> peaks;
        float loudest = 0.0f;
        for (int k = 1; k < N / 2; ++k)
        {
            const float a = buf[(size_t) k - 1], b = buf[(size_t) k], c = buf[(size_t) k + 1];
            if (! (b > a && b >= c)) continue;
            const float d = juce::jlimit (-0.5f, 0.5f, 0.5f * (a - c) / (a - 2.0f * b + c - 1.0e-12f));
            const float f = ((float) k + d) * (float) (rate / N);
            if (f <= 50.0f || f >= 5000.0f) continue;
            peaks.push_back ({ f, b });
            loudest = juce::jmax (loudest, b);
        }
        peaks.erase (std::remove_if (peaks.begin(), peaks.end(), [&] (const Peak& p) { return p.mag < loudest * 0.01f; }), peaks.end());
        for (const auto& p : peaks)
        {
            const double ph = juce::MathConstants<double>::twoPi * (69.0 + 12.0 * std::log2 (p.freq / 440.0));
            tx += p.mag * std::cos (ph); ty += p.mag * std::sin (ph);
        }
        frames.push_back (std::move (peaks));
    }
    const double tuning = std::atan2 (ty, tx) / juce::MathConstants<double>::twoPi;

    // ---- 2. Cuánto suena cada nota en graves, medios y agudos ----
    std::array<std::array<double, 12>, 3> bands {};
    for (const auto& peaks : frames)
    {
        std::array<std::array<double, 12>, 3> c {};
        for (const auto& p : peaks)
        {
            if (p.freq >= 3500.0f) continue;
            const double m = 69.0 + 12.0 * std::log2 (p.freq / 440.0) - tuning, n = std::round (m);
            const double w = std::cos (juce::MathConstants<double>::pi * (m - n));
            c[p.freq < 200.0f ? 0 : (p.freq < 800.0f ? 1 : 2)][(size_t) (((int) n % 12 + 12) % 12)] += p.mag * w * w;
        }
        for (size_t b = 0; b < 3; ++b)
        {
            const double mx = *std::max_element (c[b].begin(), c[b].end());
            if (mx > 1.0e-9) for (size_t i = 0; i < 12; ++i) bands[b][i] += c[b][i] / mx;
        }
    }
    double top = 0;
    for (size_t i = 0; i < 12; ++i) top = juce::jmax (top, bands[0][i] + bands[1][i]);
    if (top <= 0) return res;   // silencio
    for (size_t i = 0; i < 12; ++i) res.chroma[i] = (float) ((bands[0][i] + bands[1][i]) / top);
    for (auto& b : bands)
    {
        double e = 0; for (double v : b) e += v * v;
        for (double& v : b) v /= std::sqrt (e) + 1.0e-9;
    }

    // ---- 3. Comparar con las 24 tonalidades ----
    std::array<double, 24> score {};
    double best = -1.0e9, sum = 0;
    for (size_t key = 0; key < 24; ++key)
    {
        for (size_t b = 0; b < 3; ++b)
            for (size_t i = 0; i < 12; ++i) score[key] += (double) weights[key / 12][b][i] * bands[b][(i + key % 12) % 12];
        best = juce::jmax (best, score[key]);
    }
    for (double& s : score) { s = std::exp (s - best); sum += s; }

    std::array<size_t, 24> sorted {};
    for (size_t i = 0; i < 24; ++i) sorted[i] = i;
    std::sort (sorted.begin(), sorted.end(), [&] (size_t a, size_t b) { return score[a] > score[b]; });
    res.root = (int) sorted[0] % 12;    res.minor = sorted[0] >= 12;
    const auto relative = (size_t) (res.minor ? (res.root + 3) % 12 : (res.root + 9) % 12 + 12);
    const size_t alt = sorted[1] != relative ? sorted[1] : sorted[2];
    res.altRoot = (int) alt % 12;       res.altMinor = alt >= 12;
    res.confidence = (float) ((score[sorted[0]] + score[relative]) / sum);
    return res;
}
