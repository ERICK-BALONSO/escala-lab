#include "MelodyDetector.h"
#include <algorithm>
#include <tuple>
#include <cmath>

namespace
{
    constexpr double yinRate = 11025.0;   // bajamos la frecuencia para ir rápido
    constexpr int win = 512;              // ~46 ms
    constexpr int hopSamples = 110;       // ~10 ms
    constexpr int tauMin = 11;            // ~1000 Hz
    constexpr int tauMax = 200;           // ~55 Hz

    std::vector<float> downsample (const float* x, int n, double rate)
    {
        std::vector<float> src (x, x + n);
        // filtro paso bajo antes de bajar la frecuencia
        if (rate > yinRate * 1.1)
        {
            for (int pass = 0; pass < 2; ++pass)
            {
                juce::IIRFilter f;
                f.setCoefficients (juce::IIRCoefficients::makeLowPass (rate, 4200.0));
                f.processSamples (src.data(), n);
            }
        }
        const double ratio = rate / yinRate;
        const int outN = (int) (n / ratio);
        std::vector<float> out ((size_t) juce::jmax (0, outN));
        src.resize ((size_t) n + 64, 0.0f);
        juce::LagrangeInterpolator interp;
        interp.process (ratio, src.data(), out.data(), outN);
        return out;
    }

    // YIN: devuelve el periodo (en muestras, con decimales) y la "claridad" (0..1)
    std::pair<float, float> yin (const float* x, std::vector<float>& d)
    {
        d.assign ((size_t) tauMax + 2, 0.0f);
        for (int tau = 1; tau <= tauMax + 1; ++tau)
        {
            float s = 0.0f;
            for (int j = 0; j < win; ++j) { const float v = x[j] - x[j + tau]; s += v * v; }
            d[(size_t) tau] = s;
        }
        // diferencia normalizada acumulada
        float run = 0.0f;
        d[0] = 1.0f;
        for (int tau = 1; tau <= tauMax + 1; ++tau)
        {
            run += d[(size_t) tau];
            d[(size_t) tau] = run > 0.0f ? d[(size_t) tau] * (float) tau / run : 1.0f;
        }
        int best = -1;
        for (int tau = tauMin; tau <= tauMax; ++tau)
        {
            if (d[(size_t) tau] < 0.15f)
            {
                while (tau + 1 <= tauMax && d[(size_t) tau + 1] < d[(size_t) tau]) ++tau;
                best = tau;
                break;
            }
        }
        if (best < 0) // sin cruce: el mínimo global, si es razonable
        {
            best = tauMin;
            for (int tau = tauMin; tau <= tauMax; ++tau) if (d[(size_t) tau] < d[(size_t) best]) best = tau;
            if (d[(size_t) best] > 0.35f) return { 0.0f, 0.0f };
        }
        // interpolación parabólica
        float t = (float) best;
        if (best > 1 && best < tauMax + 1)
        {
            const float a = d[(size_t) best - 1], b = d[(size_t) best], c = d[(size_t) best + 1];
            const float den = a - 2 * b + c;
            if (std::abs (den) > 1e-9f) t += 0.5f * (a - c) / den;
        }
        return { t, 1.0f - d[(size_t) best] };
    }

    float median (std::vector<float> v)
    {
        if (v.empty()) return 0.0f;
        std::nth_element (v.begin(), v.begin() + (long) v.size() / 2, v.end());
        return v[v.size() / 2];
    }

    const float majorProfile[12] = { 6.35f, 2.23f, 3.48f, 2.33f, 4.38f, 4.09f, 2.52f, 5.19f, 2.39f, 3.66f, 2.29f, 2.88f };
    const float minorProfile[12] = { 6.33f, 2.68f, 3.52f, 5.38f, 2.60f, 3.53f, 2.54f, 4.75f, 3.98f, 2.69f, 3.34f, 3.17f };

    float corr (const float* a, const float* b)
    {
        float ma = 0, mb = 0;
        for (int i = 0; i < 12; ++i) { ma += a[i] / 12; mb += b[i] / 12; }
        float n = 0, da = 0, db = 0;
        for (int i = 0; i < 12; ++i) { n += (a[i] - ma) * (b[i] - mb); da += (a[i] - ma) * (a[i] - ma); db += (b[i] - mb) * (b[i] - mb); }
        return n / std::sqrt (juce::jmax (1e-9f, da * db));
    }
}

juce::String MelodyDetector::noteName (float midi)
{
    if (midi <= 0.0f) return "-";
    static const char* names[] = { "Do", "Do#", "Re", "Mib", "Mi", "Fa", "Fa#", "Sol", "Lab", "La", "Sib", "Si" };
    const int m = juce::roundToInt (midi);
    return juce::String (names[m % 12]) + juce::String (m / 12 - 1);
}

float MelodyDetector::pitchOf (const float* x, int n, double sampleRate)
{
    auto ds = downsample (x, n, sampleRate);
    if ((int) ds.size() < win + tauMax + 2) return 0.0f;
    const float* f = ds.data() + ds.size() - (size_t) (win + tauMax + 2);
    float rms = 0.0f;
    for (int i = 0; i < win; ++i) rms += f[i] * f[i];
    if (std::sqrt (rms / win) < 0.01f) return 0.0f;
    std::vector<float> d;
    auto [tau, clarity] = yin (f, d);
    if (tau <= 0.0f || clarity < 0.6f) return 0.0f;
    return (float) (69.0 + 12.0 * std::log2 (yinRate / tau / 440.0));
}

std::vector<PitchFrame> MelodyDetector::track (const float* mono, int numSamples, double sampleRate, std::function<bool()> shouldStop)
{
    std::vector<PitchFrame> out;
    auto x = downsample (mono, numSamples, sampleRate);
    const int n = (int) x.size();
    if (n < win + tauMax + 2) return out;

    std::vector<float> d;
    float maxRms = 1e-6f;
    for (int start = 0; start + win + tauMax + 2 <= n; start += hopSamples)
    {
        if (shouldStop && (out.size() & 255) == 0 && shouldStop()) return {};
        float rms = 0.0f;
        for (int i = 0; i < win; ++i) rms += x[(size_t) (start + i)] * x[(size_t) (start + i)];
        rms = std::sqrt (rms / win);
        maxRms = juce::jmax (maxRms, rms);
        PitchFrame f;
        f.time = (start + win * 0.5) / yinRate;
        f.level = rms;
        auto [tau, clarity] = yin (x.data() + start, d);
        if (tau > 0.0f && clarity > 0.5f)
            f.midi = (float) (69.0 + 12.0 * std::log2 (yinRate / tau / 440.0));
        out.push_back (f);
    }
    for (auto& f : out) f.level = f.level / maxRms;
    return out;
}

std::pair<int, bool> MelodyDetector::keyOf (const float (&hist)[12])
{
    std::pair<int, bool> key { 0, false };
    float best = -2.0f;
    for (int root = 0; root < 12; ++root)
        for (int m = 0; m < 2; ++m)
        {
            float prof[12];
            for (int k = 0; k < 12; ++k) prof[(k + root) % 12] = m ? minorProfile[k] : majorProfile[k];
            const float v = corr (hist, prof);
            if (v > best) { best = v; key = { root, m == 1 }; }
        }
    return key;
}

DetectedMelody MelodyDetector::toNotes (const std::vector<PitchFrame>& curveIn, const DetectOptions& opt)
{
    DetectedMelody res;
    res.curve = curveIn;
    auto& c = res.curve;
    const int F = (int) c.size();
    if (F == 0) return res;

    // 1) quitar lo que es muy bajito (ruido, respiración)
    const float gate = juce::jmap (opt.sensitivity, 0.0f, 1.0f, 0.12f, 0.03f);
    for (auto& f : c) if (f.level < gate) f.midi = 0.0f;

    // 2) suavizar la altura con una mediana de 5 cuadros (quita saltos de octava sueltos)
    {
        std::vector<float> sm ((size_t) F, 0.0f);
        for (int i = 0; i < F; ++i)
        {
            if (c[(size_t) i].midi <= 0) continue;
            std::vector<float> v;
            for (int j = i - 2; j <= i + 2; ++j) if (j >= 0 && j < F && c[(size_t) j].midi > 0) v.push_back (c[(size_t) j].midi);
            sm[(size_t) i] = median (v);
        }
        for (int i = 0; i < F; ++i) c[(size_t) i].midi = sm[(size_t) i];
    }

    // 3) afinación general: si cantas un poquito bajo o alto todo el rato, lo corregimos
    double sx = 0, sy = 0;
    for (auto& f : c) if (f.midi > 0) { const double a = juce::MathConstants<double>::twoPi * (f.midi - std::round (f.midi)); sx += std::cos (a); sy += std::sin (a); }
    const float tuning = (sx != 0 || sy != 0) ? (float) (std::atan2 (sy, sx) / juce::MathConstants<double>::twoPi) : 0.0f;

    // 4) cortar en notas
    struct Raw { int a, b; float pitch; float level; };
    std::vector<Raw> raws;
    const double dt = F > 1 ? c[1].time - c[0].time : 0.01;
    const int minFrames = juce::jmax (2, (int) std::round (0.07 / dt));
    int i = 0;
    while (i < F)
    {
        if (c[(size_t) i].midi <= 0) { ++i; continue; }
        int a = i;
        std::vector<float> ps { c[(size_t) i].midi - tuning };
        float lvl = c[(size_t) i].level;
        bool dipped = false;
        int j = i + 1, gap = 0;
        while (j < F)
        {
            const auto& f = c[(size_t) j];
            if (f.midi <= 0) { if (++gap >= 3) break; ++j; continue; }
            const float cur = median (ps);
            // ¿cambió de nota? (más de 0.7 semitonos durante 4 cuadros)
            int dev = 0;
            for (int k = j; k < juce::jmin (F, j + 4); ++k)
                if (c[(size_t) k].midi > 0 && std::abs (c[(size_t) k].midi - tuning - cur) > 0.7f) ++dev;
            if (dev >= 3 && (int) ps.size() >= minFrames) break;
            // ¿nuevo golpe con la misma nota? (el volumen bajó y volvió a subir)
            if (f.level < lvl * 0.45f) dipped = true;
            if (dipped && (int) ps.size() >= minFrames && f.level > lvl * 0.8f) break;
            gap = 0;
            ps.push_back (f.midi - tuning);
            if (! dipped) lvl = juce::jmax (lvl, f.level);
            ++j;
        }
        const int b = j - gap; // fin (sin el silencio)
        if (b - a >= minFrames)
            raws.push_back ({ a, b, median (ps), lvl });
        i = juce::jmax (j, a + 1);
    }

    // 5) tonalidad (por cuánto dura cada nota)
    float hist[12] = {};
    for (auto& r : raws) hist[((int) std::lround (r.pitch) % 12 + 12) % 12] += (float) (r.b - r.a);
    std::tie (res.keyRoot, res.keyMinor) = keyOf (hist);

    // 6) a pasos de 1/16
    const double stepSec = 60.0 / juce::jlimit (30.0, 300.0, opt.bpm) / 4.0;
    const double grid = opt.quantize == 2 ? 2.0 : opt.quantize == 1 ? 1.0 : 0.0;
    const double t0 = raws.empty() ? 0.0 : (opt.startAtFirstNote ? c[(size_t) raws.front().a].time : 0.0);
    res.firstNoteSeconds = raws.empty() ? 0.0 : c[(size_t) raws.front().a].time;
    auto q = [&] (double steps) { return grid > 0 ? std::round (steps / grid) * grid : std::round (steps * 8.0) / 8.0; };

    std::vector<MelodyNote> notes;
    for (auto& r : raws)
    {
        MelodyNote nn;
        int p = (int) std::lround (r.pitch) + 12 * opt.octaveShift;
        if (opt.snapToScale)
        {
            int pc = ((p % 12) + 12) % 12;
            if (! opt.scaleMask[(size_t) pc])
            {
                const float frac = r.pitch - std::round (r.pitch);
                const int first = frac >= 0 ? 1 : -1;
                if (opt.scaleMask[(size_t) (((pc + first) % 12 + 12) % 12)]) p += first;
                else if (opt.scaleMask[(size_t) (((pc - first) % 12 + 12) % 12)]) p -= first;
            }
        }
        nn.pitch = juce::jlimit (24, 108, p);
        const double s = (c[(size_t) r.a].time - t0) / stepSec;
        const double e = (c[(size_t) juce::jmin (F - 1, r.b - 1)].time + dt - t0) / stepSec;
        nn.start = juce::jmax (0.0, q (s));
        nn.length = juce::jmax (grid > 0 ? grid : 0.25, q (e) - nn.start);
        nn.velocity = juce::jlimit (55, 120, (int) (60 + 60 * r.level));
        if (! notes.empty() && notes.back().start == nn.start)
        {
            // dos notas en el mismo lugar: nos quedamos con la más larga
            if (nn.length > notes.back().length) notes.back() = nn;
            continue;
        }
        notes.push_back (nn);
    }
    // que no se enciman
    for (size_t k = 0; k + 1 < notes.size(); ++k)
        notes[k].length = juce::jmax (grid > 0 ? grid : 0.25, juce::jmin (notes[k].length, notes[k + 1].start - notes[k].start));

    // largo del patrón: compases completos (máximo 16)
    double end = 0;
    for (auto& nn : notes) end = juce::jmax (end, nn.start + nn.length);
    int bars = juce::jlimit (1, 16, (int) std::ceil (end / 16.0 - 1e-6));
    notes.erase (std::remove_if (notes.begin(), notes.end(), [&] (const MelodyNote& nn) { return nn.start >= bars * 16; }), notes.end());
    for (auto& nn : notes) nn.length = juce::jmin (nn.length, bars * 16 - nn.start);

    res.pattern.notes = notes;
    res.pattern.lengthSteps = bars * 16;
    res.pattern.description = "Tu melodia (detectada del audio)";
    res.numNotes = (int) notes.size();
    return res;
}
