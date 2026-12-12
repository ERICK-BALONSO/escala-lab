#include "SongAnalyzer.h"
#include "AiSeparator.h"
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <cmath>
#include <complex>
#include <numeric>

namespace
{
    constexpr double analysisRate = 22050.0;

    // Perfiles de Krumhansl-Kessler: qué tanto "pesa" cada nota en una tonalidad.
    const float majorProfile[12] = { 6.35f, 2.23f, 3.48f, 2.33f, 4.38f, 4.09f, 2.52f, 5.19f, 2.39f, 3.66f, 2.29f, 2.88f };
    const float minorProfile[12] = { 6.33f, 2.68f, 3.52f, 5.38f, 2.60f, 3.53f, 2.54f, 4.75f, 3.98f, 2.69f, 3.34f, 3.17f };

    float correlation (const float* a, const float* b, int n)
    {
        float ma = 0, mb = 0;
        for (int i = 0; i < n; ++i) { ma += a[i]; mb += b[i]; }
        ma /= (float) n; mb /= (float) n;
        float num = 0, da = 0, db = 0;
        for (int i = 0; i < n; ++i)
        {
            num += (a[i] - ma) * (b[i] - mb);
            da += (a[i] - ma) * (a[i] - ma);
            db += (b[i] - mb) * (b[i] - mb);
        }
        return num / std::sqrt (juce::jmax (1e-9f, da * db));
    }

    // Mezcla a mono y baja a 22050 Hz para analizar más rápido.
    std::vector<float> toMonoAnalysis (const juce::AudioBuffer<float>& buf, double rate)
    {
        const int n = buf.getNumSamples();
        std::vector<float> mono ((size_t) n);
        for (int ch = 0; ch < buf.getNumChannels(); ++ch)
        {
            auto* d = buf.getReadPointer (ch);
            for (int i = 0; i < n; ++i) mono[(size_t) i] += d[i] / (float) buf.getNumChannels();
        }
        const double ratio = rate / analysisRate;
        const int outN = (int) (n / ratio);
        std::vector<float> out ((size_t) juce::jmax (0, outN));
        juce::LagrangeInterpolator interp;
        interp.process (ratio, mono.data(), out.data(), outN);
        return out;
    }

    struct Stft
    {
        explicit Stft (int order) : fft (order), size (1 << order), window ((size_t) size), buffer ((size_t) size * 2)
        {
            for (int i = 0; i < size; ++i) // raíz de Hann (análisis + síntesis = Hann)
                window[(size_t) i] = std::sqrt (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size));
        }
        juce::dsp::FFT fft;
        int size;
        std::vector<float> window, buffer;
    };
}

juce::String SongAnalyzer::keyName (int root, bool minor)
{
    static const char* names[] = { "Do", "Do#", "Re", "Mib", "Mi", "Fa", "Fa#", "Sol", "Lab", "La", "Sib", "Si" };
    return juce::String (names[((root % 12) + 12) % 12]) + (minor ? " menor" : " mayor");
}

SongAnalysis SongAnalyzer::analyze (const juce::File& file, std::atomic<float>& progress,
                                    std::function<bool()> shouldStop, bool separate)
{
    SongAnalysis res;
    res.songName = file.getFileNameWithoutExtension();
    progress = 0.0f;

    // ---------- 1. Cargar el audio ----------
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));
    if (reader == nullptr)
    {
        res.error = "No pude abrir el archivo. Prueba con WAV o MP3.";
        return res;
    }

    const double rate = reader->sampleRate;
    const auto maxSamples = (juce::int64) (rate * 60.0 * 7.0); // hasta 7 minutos
    const int numSamples = (int) juce::jmin (reader->lengthInSamples, maxSamples);
    const int numCh = (int) juce::jlimit (1u, 2u, reader->numChannels);
    if (numSamples < rate * 2.0)
    {
        res.error = "La cancion es muy corta (minimo 2 segundos).";
        return res;
    }
    juce::AudioBuffer<float> audio (numCh, numSamples);
    reader->read (&audio, 0, numSamples, 0, true, numCh > 1);
    res.lengthSeconds = numSamples / rate;
    progress = 0.08f;

    const auto mono = toMonoAnalysis (audio, rate);
    progress = 0.12f;

    // ---------- 2. Espectro: notas (croma) y golpes (flujo) ----------
    Stft stft (12); // 4096 puntos
    const int N = stft.size, hop = 512;
    const int bins = N / 2 + 1;
    std::vector<int> binToPc ((size_t) bins, -1);
    for (int k = 1; k < bins; ++k)
    {
        const double f = k * analysisRate / N;
        if (f < 60.0 || f > 2100.0) continue;
        const double midi = 69.0 + 12.0 * std::log2 (f / 440.0);
        binToPc[(size_t) k] = ((int) std::lround (midi) % 12 + 12) % 12;
    }

    std::array<double, 12> chroma {};
    std::vector<float> prevMag ((size_t) bins, 0.0f), flux;
    const int frames = juce::jmax (0, ((int) mono.size() - N) / hop);
    for (int t = 0; t < frames; ++t)
    {
        if ((t & 63) == 0)
        {
            if (shouldStop()) return res;
            progress = 0.12f + 0.25f * (float) t / (float) juce::jmax (1, frames);
        }
        std::fill (stft.buffer.begin(), stft.buffer.end(), 0.0f);
        for (int i = 0; i < N; ++i) stft.buffer[(size_t) i] = mono[(size_t) (t * hop + i)] * stft.window[(size_t) i] * stft.window[(size_t) i];
        stft.fft.performFrequencyOnlyForwardTransform (stft.buffer.data(), true);

        std::array<double, 12> frameChroma {};
        float fl = 0.0f;
        for (int k = 1; k < bins; ++k)
        {
            const float mag = std::log1p (100.0f * stft.buffer[(size_t) k]);
            if (k * analysisRate / N < 8000.0) fl += juce::jmax (0.0f, mag - prevMag[(size_t) k]);
            prevMag[(size_t) k] = mag;
        }
        // Fuerza de cada nota (suma de sus armónicos), para no confundir armónicos con notas reales.
        auto magAt = [&] (double f)
        {
            const double b = f * N / analysisRate;
            const int k = (int) std::lround (b);
            if (k < 1 || k + 1 >= bins) return 0.0f;
            return juce::jmax (stft.buffer[(size_t) k - 1], stft.buffer[(size_t) k], stft.buffer[(size_t) k + 1]);
        };
        std::array<double, 72> sal {};
        for (int m = 0; m < 72; ++m) // MIDI 36..107
        {
            const double f0 = 440.0 * std::pow (2.0, (36 + m - 69) / 12.0);
            double s = 0;
            for (int h = 1; h <= 6; ++h) s += magAt (f0 * h) * std::pow (0.8, h - 1);
            sal[(size_t) m] = s;
        }
        for (int m = 0; m < 72; ++m)
        {
            // quitar "fantasmas" una octava abajo de una nota fuerte
            double v = sal[(size_t) m];
            if (m + 12 < 72) v = juce::jmax (0.0, v - 0.5 * sal[(size_t) m + 12]);
            const double bassBoost = m < 24 ? 1.5 : 1.0; // las notas graves dicen mucho de la tónica
            frameChroma[(size_t) ((36 + m) % 12)] += std::log1p (20.0 * v) * bassBoost;
        }
        flux.push_back (fl);

        double sum = 0; for (double v : frameChroma) sum += v;
        // el inicio y el final de una canción casi siempre están en la tónica
        const double tSec = t * hop / analysisRate, total = mono.size() / analysisRate;
        const double wgt = (tSec < 12.0 || tSec > total - 12.0) ? 2.0 : 1.0;
        if (sum > 1e-6) for (size_t i = 0; i < 12; ++i) chroma[i] += wgt * frameChroma[i] / sum;
    }

    // ---------- 3. Tonalidad ----------
    {
        float c[12];
        double mx = 1e-9; for (double v : chroma) mx = juce::jmax (mx, v);
        for (int i = 0; i < 12; ++i) { c[i] = (float) (chroma[(size_t) i] / mx); res.chroma[(size_t) i] = c[i]; }

        struct Cand { float score; int root; bool minor; };
        std::vector<Cand> cands;
        for (int r = 0; r < 12; ++r)
        {
            float maj[12], min[12];
            for (int i = 0; i < 12; ++i) { maj[(i + r) % 12] = majorProfile[i]; min[(i + r) % 12] = minorProfile[i]; }
            cands.push_back ({ correlation (c, maj, 12), r, false });
            cands.push_back ({ correlation (c, min, 12), r, true });
        }
        std::sort (cands.begin(), cands.end(), [] (auto& a, auto& b) { return a.score > b.score; });
        res.root = cands[0].root; res.minor = cands[0].minor;
        res.altRoot = cands[1].root; res.altMinor = cands[1].minor;
        // seguridad: qué tanto gana contra la mejor opción que NO usa las mismas notas
        const int rel = res.minor ? (res.root + 3) % 12 : (res.root + 9) % 12;
        float other = -1.0f;
        for (auto& cd : cands)
            if (! ((cd.root == res.root && cd.minor == res.minor) || (cd.root == rel && cd.minor != res.minor))) { other = cd.score; break; }
        res.keyConfidence = juce::jlimit (0.0f, 1.0f, (cands[0].score - other) * 2.5f + juce::jmax (0.0f, cands[0].score - 0.6f));
    }
    progress = 0.4f;

    // ---------- 4. BPM (autocorrelación de los golpes) ----------
    const double fps = analysisRate / hop;
    std::vector<float> env (flux.size());
    {
        // quitar el promedio local para quedarnos solo con los "golpes"
        const int w = (int) (fps * 0.5);
        double run = 0; std::vector<double> pre (flux.size() + 1, 0.0);
        for (size_t i = 0; i < flux.size(); ++i) pre[i + 1] = pre[i] + flux[i];
        for (size_t i = 0; i < flux.size(); ++i)
        {
            const int a = juce::jmax (0, (int) i - w), b = juce::jmin ((int) flux.size(), (int) i + w + 1);
            run = (pre[(size_t) b] - pre[(size_t) a]) / (b - a);
            env[i] = juce::jmax (0.0f, flux[i] - (float) run);
        }
    }

    auto acAt = [&] (double lag)
    {
        const int l0 = (int) lag; const double fr = lag - l0;
        double s = 0;
        for (size_t i = 0; i + (size_t) l0 + 1 < env.size(); ++i)
            s += env[i] * ((1.0 - fr) * env[i + (size_t) l0] + fr * env[i + (size_t) l0 + 1]);
        return s / juce::jmax<size_t> (1, env.size());
    };

    {
        double bestBpm = 120.0, bestScore = -1.0;
        for (double bpm = 60.0; bpm <= 200.0; bpm += 0.5)
        {
            const double lag = fps * 60.0 / bpm;
            // también premia que el doble del tiempo coincida (compás estable)
            const double s = acAt (lag) + 0.5 * acAt (lag * 2.0) + 0.25 * acAt (lag * 4.0);
            const double pref = std::exp (-0.5 * std::pow (std::log2 (bpm / 115.0) / 0.9, 2.0));
            const double score = s * pref;
            if (score > bestScore) { bestScore = score; bestBpm = bpm; }
            if (shouldStop()) return res;
        }
        // afinar en pasos de 0.1
        double fine = bestBpm, fineScore = -1.0;
        for (double bpm = bestBpm - 1.0; bpm <= bestBpm + 1.0; bpm += 0.1)
        {
            const double lag = fps * 60.0 / bpm;
            // los múltiplos largos (2, 4 y 8 compases) dan precisión fina
            const double s = acAt (lag) + acAt (lag * 4.0) + acAt (lag * 8.0) + acAt (lag * 16.0);
            if (s > fineScore) { fineScore = s; fine = bpm; }
        }
        res.bpm = std::round (fine * 10.0) / 10.0;
        if (std::abs (res.bpm - std::round (res.bpm)) < 0.35) res.bpm = std::round (res.bpm);
    }
    progress = 0.5f;

    // ---------- 5. Ritmo principal (16 pasos) ----------
    {
        const double beat = fps * 60.0 / res.bpm, step = beat / 4.0;
        auto envAt = [&] (double pos) { const int i = (int) std::lround (pos); return (i >= 0 && i < (int) env.size()) ? env[(size_t) i] : 0.0f; };

        // en qué momento cae el "tiempo 1"
        double bestPhase = 0, bestSum = -1;
        for (double ph = 0; ph < beat; ph += 0.5)
        {
            double s = 0;
            for (double p = ph; p < env.size(); p += beat) s += envAt (p);
            if (s > bestSum) { bestSum = s; bestPhase = ph; }
        }
        // escoger cuál de los 4 tiempos es el "1" (el más fuerte)
        double bestBar = 0, bestBarSum = -1;
        for (int b = 0; b < 4; ++b)
        {
            double s = 0;
            for (double p = bestPhase + b * beat; p < env.size(); p += beat * 4) s += envAt (p);
            if (s > bestBarSum) { bestBarSum = s; bestBar = bestPhase + b * beat; }
        }

        res.firstBeatSeconds = (bestBar * hop + N * 0.5) / analysisRate;
        while (res.firstBeatSeconds - 4.0 * beat * hop / analysisRate >= 0.0) res.firstBeatSeconds -= 4.0 * beat * hop / analysisRate;

        std::array<double, 16> avg {}; std::array<int, 16> cnt {};
        for (double p = bestBar; p + 16 * step < env.size(); p += 16 * step)
        {
            // corrige pequeños desfases compás por compás
            double bestD = 0, bestDs = -1;
            for (double d = -3; d <= 3; d += 0.5)
            {
                double s = 0; for (int b = 0; b < 4; ++b) s += envAt (p + d + b * beat);
                if (s > bestDs) { bestDs = s; bestD = d; }
            }
            p += bestD * 0.5;
            for (int i = 0; i < 16; ++i)
            {
                // toma el golpe más fuerte cerca de cada paso
                const double c = p + i * step;
                float m = 0; for (int d = -1; d <= 1; ++d) m = juce::jmax (m, envAt (c + d));
                avg[(size_t) i] += m; ++cnt[(size_t) i];
            }
        }
        double mean = 0, sd = 0;
        for (int i = 0; i < 16; ++i) { avg[(size_t) i] /= juce::jmax (1, cnt[(size_t) i]); mean += avg[(size_t) i] / 16.0; }
        for (int i = 0; i < 16; ++i) sd += std::pow (avg[(size_t) i] - mean, 2.0) / 16.0;
        sd = std::sqrt (sd);
        for (int i = 0; i < 16; ++i) res.rhythm[(size_t) i] = avg[(size_t) i] > mean + 0.35 * sd;
        res.rhythm[0] = true;
    }
    progress = 0.55f;

    if (separate)
        separateStems (file, res, progress, shouldStop);

    progress = 1.0f;
    res.ok = true;
    return res;
}

juce::File SongAnalyzer::stemsFolder()
{
    return juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("MonoBoy-Lab").getChildFile ("Separadas");
}

static juce::File writeStem (const juce::AudioBuffer<float>& b, int startSample, int numSamples, double rate,
                             const juce::String& songName, const juce::String& part)
{
    const auto dir = SongAnalyzer::stemsFolder();
    dir.createDirectory();
    const auto base = juce::File::createLegalFileName (songName).substring (0, 40);
    auto f = dir.getChildFile (base + " - " + part + ".wav");
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os (f.createOutputStream().release());
    if (os == nullptr) return {};
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), rate, (unsigned int) b.getNumChannels(), 24, {}, 0));
    if (w == nullptr) return {};
    os.release();
    w->writeFromAudioSampleBuffer (b, startSample, numSamples);
    return f;
}

bool SongAnalyzer::separateStems (const juce::File& file, SongAnalysis& res, std::atomic<float>& progress,
                                  std::function<bool()> shouldStop, bool allowAi)
{
    progress = 0.0f;
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));
    if (reader == nullptr) return false;
    const double rate = reader->sampleRate;
    const int numSamples = (int) juce::jmin (reader->lengthInSamples, (juce::int64) (rate * 60.0 * 7.0));
    const int numCh = (int) juce::jlimit (1u, 2u, reader->numChannels);
    juce::AudioBuffer<float> audio (numCh, numSamples);
    reader->read (&audio, 0, numSamples, 0, true, numCh > 1);
    if (res.songName.isEmpty()) res.songName = file.getFileNameWithoutExtension();

    // ---- Con IA (Demucs): voz, batería, bajo y otros ----
    if (allowAi && AiSeparator::isAvailable())
    {
        auto r = AiSeparator::separate (audio, rate, [&] (float p) { progress = 0.02f + 0.93f * p; }, shouldStop);
        if (shouldStop()) return false;
        if (r.ok)
        {
            const int n = r.stems[0].getNumSamples();
            juce::AudioBuffer<float> inst (2, n);
            inst.clear();
            for (int s : { (int) AiSeparator::drums, (int) AiSeparator::bass, (int) AiSeparator::other })
                for (int ch = 0; ch < 2; ++ch) inst.addFrom (ch, 0, r.stems[(size_t) s], ch, 0, n);
            const double ar = AiSeparator::modelRate;
            res.vocals = writeStem (r.stems[AiSeparator::vocals], 0, n, ar, res.songName, "Voz");
            res.instrumental = writeStem (inst, 0, n, ar, res.songName, "Instrumental (sin voz)");
            res.drums = writeStem (r.stems[AiSeparator::drums], 0, n, ar, res.songName, "Bateria");
            res.bass = writeStem (r.stems[AiSeparator::bass], 0, n, ar, res.songName, "Bajo");
            res.melodic = writeStem (r.stems[AiSeparator::other], 0, n, ar, res.songName, "Melodia y acordes");
            res.aiStems = true;
            res.stemsReady = true;
            progress = 1.0f;
            return true;
        }
        res.stemsError = r.error; // si falla, seguimos con la versión básica
    }

    // ---- Básica (sin IA): armónico / percusivo + bajo ----
    {
        Stft s2 (11); // 2048 puntos
        const int n2 = s2.size, h2 = n2 / 4, b2 = n2 / 2 + 1;
        constexpr int L = 17, half = L / 2;  // ventana del filtro de mediana
        const int totalFrames = (numSamples + n2) / h2 + L;

        juce::AudioBuffer<float> outD (numCh, numSamples + n2 * 2), outB (numCh, numSamples + n2 * 2), outM (numCh, numSamples + n2 * 2);
        outD.clear(); outB.clear(); outM.clear();

        std::vector<float> bassMask ((size_t) b2);
        for (int k = 0; k < b2; ++k)
        {
            const double f = k * rate / n2;
            bassMask[(size_t) k] = (float) juce::jlimit (0.0, 1.0, (200.0 - f) / 80.0); // 120-200 Hz cruce
        }

        for (int ch = 0; ch < numCh; ++ch)
        {
            const float* x = audio.getReadPointer (ch);
            std::vector<std::vector<float>> specRing (L, std::vector<float> ((size_t) n2 * 2));
            std::vector<std::vector<float>> magRing (L, std::vector<float> ((size_t) b2));
            std::vector<float> tmp (L), fr ((size_t) n2 * 2);

            for (int t = 0; t < totalFrames; ++t)
            {
                if ((t & 127) == 0)
                {
                    if (shouldStop()) return false;
                    progress = 0.05f + 0.9f * ((float) ch + (float) t / (float) totalFrames) / (float) numCh;
                }
                // analizar el cuadro t (empieza antes del audio para cubrir el inicio)
                const int start = t * h2 - n2;
                auto& spec = specRing[(size_t) (t % L)];
                std::fill (spec.begin(), spec.end(), 0.0f);
                for (int i = 0; i < n2; ++i)
                {
                    const int idx = start + i;
                    spec[(size_t) i] = (idx >= 0 && idx < numSamples) ? x[idx] * s2.window[(size_t) i] : 0.0f;
                }
                s2.fft.performRealOnlyForwardTransform (spec.data(), false);
                auto& mag = magRing[(size_t) (t % L)];
                for (int k = 0; k < b2; ++k) mag[(size_t) k] = std::hypot (spec[(size_t) (2 * k)], spec[(size_t) (2 * k + 1)]);

                const int c = t - half; // cuadro del centro, ya tenemos sus vecinos
                if (c < 0) continue;
                const auto& cs = specRing[(size_t) (c % L)];
                const auto& cm = magRing[(size_t) (c % L)];

                std::vector<float> maskH ((size_t) b2);
                for (int k = 0; k < b2; ++k)
                {
                    for (int j = 0; j < L; ++j) tmp[(size_t) j] = magRing[(size_t) j][(size_t) k];
                    std::nth_element (tmp.begin(), tmp.begin() + half, tmp.end());
                    const float H = tmp[(size_t) half];

                    float fv[L]; int cntv = 0;
                    for (int j = k - half; j <= k + half; ++j) fv[cntv++] = (j >= 0 && j < b2) ? cm[(size_t) j] : 0.0f;
                    std::nth_element (fv, fv + half, fv + cntv);
                    const float P = fv[half];
                    maskH[(size_t) k] = (H * H) / juce::jmax (1e-12f, H * H + P * P);
                }

                const int outStart = c * h2 - n2;
                auto synth = [&] (juce::AudioBuffer<float>& dst, auto maskFn)
                {
                    for (int k = 0; k < n2; ++k)
                    {
                        const int kk = k <= n2 / 2 ? k : n2 - k;
                        const float m = maskFn (kk);
                        fr[(size_t) (2 * k)] = cs[(size_t) (2 * k)] * m;
                        fr[(size_t) (2 * k + 1)] = cs[(size_t) (2 * k + 1)] * m;
                    }
                    s2.fft.performRealOnlyInverseTransform (fr.data());
                    auto* o = dst.getWritePointer (ch);
                    for (int i = 0; i < n2; ++i)
                    {
                        const int idx = outStart + i + n2; // +n2: margen al inicio del buffer
                        if (idx >= 0 && idx < dst.getNumSamples())
                            o[idx] += fr[(size_t) i] * s2.window[(size_t) i] * 0.5f; // Hann con salto N/4 suma 2
                    }
                };
                synth (outD, [&] (int k) { return 1.0f - maskH[(size_t) k]; });
                synth (outB, [&] (int k) { return maskH[(size_t) k] * bassMask[(size_t) k]; });
                synth (outM, [&] (int k) { return maskH[(size_t) k] * (1.0f - bassMask[(size_t) k]); });
            }
        }

    
        res.drums = writeStem (outD, n2, numSamples, rate, res.songName, "Bateria");
        res.bass = writeStem (outB, n2, numSamples, rate, res.songName, "Bajo");
        res.melodic = writeStem (outM, n2, numSamples, rate, res.songName, "Melodia y acordes");
    }
    res.aiStems = false;
    res.stemsReady = true;
    progress = 1.0f;
    return true;
}
