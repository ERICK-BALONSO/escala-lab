#include "SongLayers.h"
#include "MelodyDetector.h"
#include "LayerSplitter.h"
#include "Scales.h"
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <cmath>

namespace
{
    // Lee un pedazo de un archivo de audio en mono.
    std::vector<float> readMono (const juce::File& f, double startSec, double lenSec, double& rate)
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (f));
        if (reader == nullptr) return {};
        rate = reader->sampleRate;
        const auto start = (juce::int64) juce::jmax (0.0, startSec * rate);
        const auto avail = reader->lengthInSamples - start;
        const int n = (int) juce::jlimit ((juce::int64) 0, avail, (juce::int64) (lenSec * rate));
        if (n <= 0) return {};
        const int ch = (int) juce::jlimit (1u, 2u, reader->numChannels);
        juce::AudioBuffer<float> b (ch, n);
        reader->read (&b, 0, n, start, true, ch > 1);
        std::vector<float> mono ((size_t) n, 0.0f);
        for (int c = 0; c < ch; ++c)
        {
            auto* d = b.getReadPointer (c);
            for (int i = 0; i < n; ++i) mono[(size_t) i] += d[i] / (float) ch;
        }
        return mono;
    }

    double barSeconds (const SongAnalysis& a) { return 240.0 / juce::jlimit (40.0, 250.0, a.bpm); }

    // Volumen (RMS) de cada compás de un archivo.
    std::vector<float> barLevels (const juce::File& f, const SongAnalysis& a, int numBars)
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (f));
        std::vector<float> lv ((size_t) juce::jmax (0, numBars), 0.0f);
        if (reader == nullptr) return lv;
        const double rate = reader->sampleRate, bs = barSeconds (a);
        // leemos solo 1 de cada 4 bloques de 2048 (suficiente para el volumen y mucho más rápido)
        juce::AudioBuffer<float> buf (1, 2048);
        for (int b = 0; b < numBars; ++b)
        {
            const auto s0 = (juce::int64) ((a.firstBeatSeconds + b * bs) * rate);
            const auto s1 = (juce::int64) ((a.firstBeatSeconds + (b + 1) * bs) * rate);
            double sum = 0; int cnt = 0;
            for (auto s = s0; s + 2048 <= juce::jmin (s1, reader->lengthInSamples); s += 8192)
            {
                reader->read (&buf, 0, 2048, s, true, false);
                const float r = buf.getRMSLevel (0, 0, 2048);
                sum += r * r; ++cnt;
            }
            lv[(size_t) b] = cnt > 0 ? (float) std::sqrt (sum / cnt) : 0.0f;
        }
        return lv;
    }

    // Croma (cuánto suena cada una de las 12 notas) de un pedazo de audio.
    std::array<float, 12> chromaOf (const float* x, int n, double rate)
    {
        std::array<float, 12> c {};
        constexpr int order = 13, N = 1 << order;
        if (n < N / 2) return c;
        juce::dsp::FFT fft (order);
        std::vector<float> win ((size_t) N), buf ((size_t) N * 2);
        for (int i = 0; i < N; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) N);
        std::vector<int> pcOf ((size_t) N / 2, -1);
        for (int k = 1; k < N / 2; ++k)
        {
            const double f = k * rate / N;
            if (f < 55.0 || f > 2000.0) continue;
            const double midi = 69.0 + 12.0 * std::log2 (f / 440.0);
            if (std::abs (midi - std::round (midi)) > 0.4) continue; // solo cerca de una nota
            pcOf[(size_t) k] = ((int) std::lround (midi) % 12 + 12) % 12;
        }
        for (int s = 0; s + N / 2 <= n; s += N / 2)
        {
            std::fill (buf.begin(), buf.end(), 0.0f);
            for (int i = 0; i < N && s + i < n; ++i) buf[(size_t) i] = x[s + i] * win[(size_t) i];
            fft.performFrequencyOnlyForwardTransform (buf.data(), true);
            for (int k = 1; k < N / 2; ++k)
                if (pcOf[(size_t) k] >= 0) c[(size_t) pcOf[(size_t) k]] += std::sqrt (buf[(size_t) k]);
        }
        return c;
    }

    float rms (const std::vector<float>& x)
    {
        double e = 0; for (float v : x) e += v * v;
        return x.empty() ? 0.0f : (float) std::sqrt (e / (double) x.size());
    }

    // Nombra el acorde de cada medio compás a partir de las notas de acordes, bajo y arpegio.
    void nameChords (Pattern& p, const std::array<bool, 12>& keyMask)
    {
        static const char* names[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        juce::StringArray found;
        p.barChordTones.assign ((size_t) (p.lengthSteps / 16), {});
        for (int s = 0; s < p.lengthSteps; s += 8)
        {
            std::array<float, 12> c {};
            std::array<bool, 12> used {};
            for (int l : { 1, 2, 3 })
                for (const auto& n : p.layer (l))
                {
                    const double both = juce::jmin (n.start + n.length, s + 8.0) - juce::jmax (n.start, (double) s);
                    if (both <= 0) continue;
                    c[(size_t) (n.pitch % 12)] += (float) both;
                    used[(size_t) (n.pitch % 12)] = true;
                }
            if (std::count (used.begin(), used.end(), true) < 3) continue;   // con menos de 3 notas no se sabe
            const auto [root, minor] = SongLayers::bestChord (c, keyMask);
            for (int t : { 0, minor ? 3 : 4, 7 }) p.barChordTones[(size_t) (s / 16)][(size_t) ((root + t) % 12)] = true;
            const auto name = juce::String (names[root]) + (minor ? "m" : "");
            if (found.isEmpty() || found[found.size() - 1] != name) found.add (name);
        }
        p.chordNames = found.joinIntoString (" - ");
    }

    std::vector<MelodyNote> clipTo (std::vector<MelodyNote> v, int lengthSteps)
    {
        v.erase (std::remove_if (v.begin(), v.end(), [&] (const MelodyNote& n) { return n.start >= lengthSteps; }), v.end());
        for (auto& n : v) n.length = juce::jmin (n.length, lengthSteps - n.start);
        return v;
    }

    void foldInto (std::vector<MelodyNote>& v, int lo, int hi)
    {
        for (auto& n : v)
        {
            while (n.pitch < lo) n.pitch += 12;
            while (n.pitch > hi) n.pitch -= 12;
        }
    }
}

int SongLayers::totalBars (const SongAnalysis& a)
{
    return juce::jmax (1, (int) ((a.lengthSeconds - a.firstBeatSeconds) / barSeconds (a)));
}

std::pair<int, bool> SongLayers::bestChord (const std::array<float, 12>& chroma, const std::array<bool, 12>& keyMask)
{
    float mx = 0.0f;
    for (float v : chroma) mx = juce::jmax (mx, v);
    if (mx <= 0.0f) return { 0, false };
    std::array<float, 12> c {};
    for (int i = 0; i < 12; ++i) c[(size_t) i] = chroma[(size_t) i] / mx;

    float best = -1e9f; std::pair<int, bool> res { 0, false };
    for (int r = 0; r < 12; ++r)
        for (int m = 0; m < 2; ++m)
        {
            const int third = (r + (m ? 3 : 4)) % 12, fifth = (r + 7) % 12;
            float s = 1.0f * c[(size_t) r] + 0.8f * c[(size_t) third] + 0.7f * c[(size_t) fifth];
            float others = 0.0f;
            for (int i = 0; i < 12; ++i)
                if (i != r && i != third && i != fifth) others += c[(size_t) i];
            s -= 0.12f * others;
            if (keyMask[(size_t) r] && keyMask[(size_t) third] && keyMask[(size_t) fifth]) s += 0.25f;
            if (s > best) { best = s; res = { r, m == 1 }; }
        }
    return res;
}

LayerResult SongLayers::transcribe (const SongAnalysis& a, const LayerOptions& opt, std::function<bool()> shouldStop)
{
    LayerResult res;
    if (! shouldStop) shouldStop = [] { return false; };
    if (! a.ok || (! a.stemsReady && opt.only == juce::File())) { res.error = "Primero separa las pistas de la cancion."; return res; }

    const int bars = juce::jlimit (1, 16, opt.bars);
    const int total = totalBars (a);
    const double bs = barSeconds (a);
    const juce::File voiceFile = a.vocals.existsAsFile() ? a.vocals : a.melodic;

    // ---- 1. Qué parte de la canción ----
    int startBar = opt.startBar;
    if (startBar < 0)
    {
        const auto lv = barLevels (voiceFile, a, total);
        const auto lvAll = barLevels (a.melodic, a, total);
        double best = -1.0; startBar = 0;
        for (int s = 0; s + bars <= total; s += 4)   // las frases suelen empezar cada 4 compases
        {
            double sum = 0;
            for (int b = s; b < s + bars; ++b) sum += lv[(size_t) b] + 0.5 * lvAll[(size_t) b];
            if (sum > best) { best = sum; startBar = s; }
        }
    }
    startBar = juce::jlimit (0, juce::jmax (0, total - 1), startBar);
    res.startBar = startBar;
    const double t0 = a.firstBeatSeconds + startBar * bs, len = bars * bs;
    const int L = bars * 16;
    if (shouldStop()) return res;

    const auto keyMask = Scales::mask (a.root, a.minor ? 1 : 0);
    Pattern p;
    p.lengthSteps = L;
    p.styleId = Styles::Libre;

    DetectOptions o;
    o.bpm = a.bpm;
    o.quantize = 1;
    o.snapToScale = a.keyConfidence > 0.6f;   // si no es segura la escala, mejor dejar las notas como suenan
    o.scaleMask = keyMask;
    o.startAtFirstNote = false;

    // ---- 1b. Con el motor de IA: oye varias notas a la vez y las reparte en capas ----
    if (MidiTranscriber::isAvailable() && (opt.only.existsAsFile() || a.source.existsAsFile()))
    {
        const bool onlyOne = opt.only != juce::File();
        double rate = 44100.0;
        // la voz se lee aparte, pero solo si de verdad alguien canta en esta parte
        std::vector<float> voice;
        if (! onlyOne && a.aiStems)
        {
            voice = readMono (a.vocals, t0, len, rate);
            double r2 = 44100.0;
            if (rms (voice) < 0.15f * rms (readMono (a.instrumental, t0, len, r2))) voice.clear();
        }
        const auto song = onlyOne ? opt.only : (a.aiStems ? a.instrumental : a.source);
        MidiTranscriber::Range range;
        range.start = juce::jmax (0.0, t0 - bs * 0.5);   // medio compás de más, por si el "uno" no está justo ahí
        range.length = t0 + len + bs * 0.5 - range.start;
        range.drums = false;
        auto notes = MidiTranscriber::transcribe (song, opt.progress, shouldStop, range);
        if (shouldStop()) return res;

        std::vector<MelodyNote> sung;
        if (! voice.empty())
            sung = clipTo (MelodyDetector::toNotes (MelodyDetector::track (voice.data(), (int) voice.size(), rate, shouldStop), o).pattern.notes, L);
        if (notes.ok || ! sung.empty())
        {
            SplitOptions so;
            const auto grid = LayerSplitter::findGrid (notes, a.bpm, t0 - range.start);
            for (auto& n : notes.notes) { n.start -= grid.start; n.end -= grid.start; }
            const double sungShift = (t0 - range.start - grid.start) / (bs / 16.0);   // la voz se mueve igual que lo demás
            for (auto& n : sung) n.start = std::round (n.start + sungShift);
            sung = clipTo (sung, L);
            so.bpm = grid.bpm; so.bars = bars;
            so.melodyIsApart = ! sung.empty();
            so.everythingIsBass = onlyOne && opt.only == a.bass;
            const auto style = p.styleId;
            p = LayerSplitter::split (notes, so);
            p.styleId = style;
            if (! sung.empty()) p.notes = sung;
            nameChords (p, keyMask);
            res.usedEngine = true;
        }
        else { res.error = notes.error; return res; }
    }
    if (shouldStop()) return res;

    // ---- 2. Melodía (de la voz) ----
    if (! res.usedEngine)
    {
        double rate = 44100.0;
        const auto x = readMono (voiceFile, t0, len, rate);
        if (! x.empty())
        {
            o.sensitivity = 0.5f;
            const auto curve = MelodyDetector::track (x.data(), (int) x.size(), rate, shouldStop);
            p.notes = clipTo (MelodyDetector::toNotes (curve, o).pattern.notes, L);
        }
    }
    if (shouldStop()) return res;

    // ---- 3. Bajo ----
    double bassRate = 44100.0;
    const auto bassAudio = res.usedEngine ? std::vector<float>() : readMono (a.bass, t0, len, bassRate);
    if (! bassAudio.empty())
    {
        auto ob = o;
        ob.quantize = 2;
        ob.sensitivity = 0.55f;
        const auto curve = MelodyDetector::track (bassAudio.data(), (int) bassAudio.size(), bassRate, shouldStop);
        p.bass = clipTo (MelodyDetector::toNotes (curve, ob).pattern.notes, L);
        foldInto (p.bass, 36, 59);
        for (auto& n : p.bass) n.velocity = juce::jmax (n.velocity, 90);
    }
    if (shouldStop()) return res;

    // ---- 4. Acordes (de la parte de melodía y acordes + un poco del bajo) ----
    juce::StringArray chordNames;
    if (! res.usedEngine)
    {
        double rate = 44100.0;
        const auto x = readMono (a.melodic, t0, len, rate);
        if (! x.empty())
        {
            static const char* names[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
            const int segs = bars * 2;            // cada medio compás
            std::vector<std::pair<int, bool>> chords ((size_t) segs, { -1, false });
            std::vector<float> energy ((size_t) segs, 0.0f);
            for (int sgi = 0; sgi < segs; ++sgi)
            {
                const int s0 = (int) (sgi * bs * 0.5 * rate), s1 = juce::jmin ((int) x.size(), (int) ((sgi + 1) * bs * 0.5 * rate));
                if (s1 - s0 < 2048) continue;
                auto c = chromaOf (x.data() + s0, s1 - s0, rate);
                if (! bassAudio.empty())
                {
                    const int b0 = (int) (sgi * bs * 0.5 * bassRate), b1 = juce::jmin ((int) bassAudio.size(), (int) ((sgi + 1) * bs * 0.5 * bassRate));
                    if (b1 - b0 > 2048)
                    {
                        const auto cb = chromaOf (bassAudio.data() + b0, b1 - b0, bassRate);
                        float mb = 0, mc = 0;
                        for (int i = 0; i < 12; ++i) { mb = juce::jmax (mb, cb[(size_t) i]); mc = juce::jmax (mc, c[(size_t) i]); }
                        if (mb > 0) for (int i = 0; i < 12; ++i) c[(size_t) i] += 0.4f * mc * cb[(size_t) i] / mb;
                    }
                }
                double e = 0; for (int i = s0; i < s1; ++i) e += x[(size_t) i] * x[(size_t) i];
                energy[(size_t) sgi] = (float) std::sqrt (e / (s1 - s0));
                chords[(size_t) sgi] = bestChord (c, keyMask);
            }
            auto sorted = energy; std::sort (sorted.begin(), sorted.end());
            const float quiet = sorted[sorted.size() / 2] * 0.15f;

            p.barChordTones.assign ((size_t) bars, {});
            for (int sgi = 0; sgi < segs; ++sgi)
            {
                if (chords[(size_t) sgi].first < 0 || energy[(size_t) sgi] <= quiet) continue;
                // si la segunda mitad del compás tiene el mismo acorde, se sostiene
                const bool firstHalf = sgi % 2 == 0;
                if (! firstHalf && chords[(size_t) sgi] == chords[(size_t) sgi - 1] && energy[(size_t) sgi - 1] > quiet) continue;
                int lenSteps = 8;
                if (firstHalf && sgi + 1 < segs && chords[(size_t) sgi + 1] == chords[(size_t) sgi]) lenSteps = 16;

                const auto [r, minor] = chords[(size_t) sgi];
                const int rp = 48 + r;
                std::vector<int> tones { rp, rp + (minor ? 3 : 4), rp + 7 };
                for (auto& t : tones) if (t > 62) t -= 12;
                std::sort (tones.begin(), tones.end());
                for (int t : tones)
                {
                    p.chords.push_back ({ t, (double) (sgi * 8), (double) lenSteps, 86 });
                    p.barChordTones[(size_t) (sgi / 2)][(size_t) (t % 12)] = true;
                }
                const juce::String nm = juce::String (names[r]) + (minor ? "m" : "");
                if (chordNames.isEmpty() || chordNames[chordNames.size() - 1] != nm) chordNames.add (nm);
            }
        }
    }
    if (shouldStop()) return res;

    // ---- 5. Arreglos: lo que tocan los otros instrumentos (solo con IA, porque sin IA ahí va la voz) ----
    if (a.aiStems && ! res.usedEngine)
    {
        double rate = 44100.0;
        const auto x = readMono (a.melodic, t0, len, rate);
        if (! x.empty())
        {
            auto oa = o;
            oa.sensitivity = 0.3f;   // solo las notas claras
            const auto curve = MelodyDetector::track (x.data(), (int) x.size(), rate, shouldStop);
            p.arp = clipTo (MelodyDetector::toNotes (curve, oa).pattern.notes, L);
            foldInto (p.arp, 60, 88);
            for (auto& n : p.arp) n.velocity = juce::jmin (n.velocity, 90);
        }
    }

    if (! res.usedEngine) p.chordNames = chordNames.joinIntoString (" - ");
    p.description = "De la cancion: " + a.songName + "  |  compases " + juce::String (startBar + 1) + "-" + juce::String (startBar + bars)
                    + (p.chordNames.isNotEmpty() ? "  |  " + p.chordNames : juce::String());
    auto count = [] (const std::vector<MelodyNote>& v) { return juce::String ((int) v.size()) + " notas"; };
    res.summary = "Melodia: " + count (p.notes) + ",  acordes: " + (p.chordNames.isNotEmpty() ? p.chordNames : count (p.chords))
                  + ",  bajo: " + count (p.bass) + ",  arpegio: " + count (p.arp);
    res.pattern = std::move (p);
    res.ok = res.pattern.notes.size() + res.pattern.chords.size() + res.pattern.bass.size() + res.pattern.arp.size() > 0;
    if (! res.ok) res.error = "No encontre notas claras en esa parte. Prueba otra parte de la cancion.";
    return res;
}
