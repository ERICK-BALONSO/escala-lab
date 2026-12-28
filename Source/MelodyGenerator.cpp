#include "MelodyGenerator.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <algorithm>
#include <cmath>
#include <map>

namespace
{
    enum LengthMode { Short, Legato, Long };

    struct StyleDef
    {
        const char* name;
        std::vector<const char*> rhythms;   // ritmos de 1 compás: 'x' = nota, '.' = silencio
        LengthMode lengths;
        float extraLeaps;      // suma a los saltos
        float repeatNotes;     // probabilidad de repetir la misma nota
        bool arpeggio;         // solo notas del acorde (1-3-5)
        float octaveJumps;     // probabilidad de brincar una octava
        int registerShift;     // mueve la melodía arriba/abajo (en notas de la escala)
    };

    const std::vector<StyleDef>& styles()
    {
        static const std::vector<StyleDef> s = {
            { "Libre",              {}, Legato, 0.0f, 0.12f, false, 0.0f, 0 },
            { "Pop pegajoso",       { "x.x.x...x.x.x...", "x..x..x.x.......", "x.x..x.x..x.x...", "..x.x.x...x.x.x.", "x...x.x.x...x..." },
                                    Legato, -0.1f, 0.25f, false, 0.0f, 0 },
            { "Trap / Drill",       { "x..x..x...x.x...", "x.xx..x..x.x.x..", "x..x.x..x..x.x.x", "x..x..x.x..x..x.", "xx..x..xx..x..x." },
                                    Short, 0.15f, 0.30f, false, 0.10f, -1 },
            { "Reggaeton",          { "x..x..x.x..x..x.", "...x..x....x..x.", "x..x...xx..x....", "x..x..x...x..x..", "..xx..x...xx..x." },
                                    Short, 0.0f, 0.30f, false, 0.0f, 0 },
            { "R&B / Lo-fi",        { "x.......x...x...", "x.....x...x.....", "x...x.......x...", "..x.....x.x.....", "x.....x.x...x..." },
                                    Long, 0.1f, 0.08f, false, 0.0f, 1 },
            { "Arpegio",            { "x.x.x.x.x.x.x.x.", "xxxxxxxxxxxxxxxx", "x.xxx.xxx.xxx.xx", "x..x..x.x..x..x.", "xx.xx.xx.xx.xx.x" },
                                    Short, 0.0f, 0.0f, true, 0.05f, 0 },
            { "Balada",             { "x...x...x...x...", "x.....x.x.......", "x...x.x.x.......", "x.......x...x.x.", "x...x...x.x.x..." },
                                    Long, 0.05f, 0.05f, false, 0.0f, 1 },
            { "Regional / Corridos",{ "x.xx.xx.x.xx.xx.", "xx.xx.x.xx.xx.x.", "x.x.xx.xx.x.xx.x", "x..x.xx.x..x.xx.", "x.xx.x.xx.xx.x.." },
                                    Short, 0.2f, 0.10f, false, 0.0f, 0 },
            { "Electronica / Hook", { "x.x.x.x.x.x.x.x.", "x..x..x..x..x.x.", "x.xx.xx.x.xx.xx.", "x..x..x.x..x..x.", "xx.x.xx.xx.x.xx." },
                                    Short, 0.0f, 0.35f, false, 0.18f, 0 },
            { "Dancehall",          { "x..x..x...x.x...", "x..x..x.x..x..x.", "..x..x....x..x..", "x..x...x..x..x..", "x.x..x..x.x..x.." },
                                    Short, 0.05f, 0.30f, false, 0.0f, 0 },
            { "Afrobeat",           { "x..x..x...x..x..", "x.x..x.x..x.x...", "..x.x..x.x..x.x.", "x...x.x..x.x..x.", "x.x...x.x.x...x." },
                                    Legato, 0.0f, 0.20f, false, 0.0f, 1 },
            { "Dembow",             { "x..x..x.x..x..x.", "x.x.x..x.x.x..x.", "..x..x..x.x..x..", "xx.x.x..xx.x.x..", "x..x.x.x..x.x.x." },
                                    Short, 0.05f, 0.40f, false, 0.05f, 0 },
            { "Hip Hop / Rap",      { "x.....x.x.......", "x...x..x..x.....", "x.x...x...x.x...", "..x.x...x.....x.", "x......xx...x..." },
                                    Legato, 0.1f, 0.15f, false, 0.0f, 0 },
            { "Funk brasileno",     { "x..x..x...x..x..", "x.x..x.x..x..x..", "xx.x..x.xx.x..x.", "x..x..x.x.x.x...", "x.xx..x.x.xx..x." },
                                    Short, 0.1f, 0.40f, false, 0.15f, 0 },
            { "Caribeno (soca, calypso)", { "x.xx.x.xx.x.x.x.", "x..x.x.x..x.x.x.", ".x.x.xx..x.x.xx.", "x.x.x..x.x.x..x.", "x..x..x.x.x.x.x." },
                                    Short, 0.0f, 0.20f, false, 0.0f, 1 },
        };
        return s;
    }

    const char* contourNames[] = { "sube y baja", "va subiendo", "va bajando", "en ola", "tranquila" };
    const char* structures[] = { "AABA", "ABAB", "AABC", "ABAC", "AAAB", "ABCA", "ABAB'", "AA'BA" };

    std::vector<int> buildPool (const std::array<bool, 12>& allowed, int low, int high)
    {
        std::vector<int> pool;
        for (int n = low; n <= high; ++n)
            if (allowed[(size_t) (n % 12)])
                pool.push_back (n);
        return pool;
    }

    int nearestIndex (const std::vector<int>& pool, int pitch)
    {
        int best = 0, bestDist = 1000;
        for (int i = 0; i < (int) pool.size(); ++i)
        {
            const int d = std::abs (pool[(size_t) i] - pitch);
            if (d < bestDist) { bestDist = d; best = i; }
        }
        return best;
    }

    // Notas del acorde de la tónica (1, 3 y 5) que existan en la escala.
    std::array<bool, 12> chordTones (const GeneratorSettings& s)
    {
        std::array<bool, 12> c {};
        auto has = [&] (int i) { return s.allowed[(size_t) ((s.root + i) % 12)]; };
        c[(size_t) s.root] = true;
        if (has (3)) c[(size_t) ((s.root + 3) % 12)] = true;
        else if (has (4)) c[(size_t) ((s.root + 4) % 12)] = true;
        if (has (7)) c[(size_t) ((s.root + 7) % 12)] = true;
        else if (has (6)) c[(size_t) ((s.root + 6) % 12)] = true;
        return c;
    }

    // Ritmo para un pedazo de "unitSteps" pasos.
    std::vector<int> makeOnsets (const GeneratorSettings& s, const StyleDef& st, int unitStart, int unitSteps, juce::Random& r)
    {
        std::array<bool, 16> bar {};
        bool hasUserRhythm = false;
        for (bool b : s.rhythm) hasUserRhythm |= b;

        if (s.useRhythm && hasUserRhythm)
        {
            bar = s.rhythm;
            for (int i = 1; i < 16; ++i)
                if (r.nextFloat() < s.rhythmFreedom * 0.5f)
                    bar[(size_t) i] = ! bar[(size_t) i];
        }
        else if (! st.rhythms.empty())
        {
            const char* t = st.rhythms[(size_t) r.nextInt ((int) st.rhythms.size())];
            for (int i = 0; i < 16; ++i) bar[(size_t) i] = t[i] == 'x';
            // la densidad quita o agrega notas
            for (int i = 0; i < 16; ++i)
            {
                if (bar[(size_t) i] && i % 4 != 0 && r.nextFloat() < (1.0f - s.density) * 0.35f) bar[(size_t) i] = false;
                else if (! bar[(size_t) i] && i % 2 == 0 && r.nextFloat() < s.density * 0.18f) bar[(size_t) i] = true;
            }
        }
        else
        {
            static const float weight[16] = { 1.0f, 0.25f, 0.5f, 0.3f, 0.8f, 0.25f, 0.5f, 0.35f,
                                              0.9f, 0.25f, 0.5f, 0.3f, 0.8f, 0.3f, 0.55f, 0.35f };
            const float d = 0.15f + s.density * 0.85f;
            for (int i = 0; i < 16; ++i)
                bar[(size_t) i] = r.nextFloat() < weight[i] * d * 1.2f;
        }

        // Si el pedazo es de medio compás, usa la mitad que le toca.
        const int offset = unitStart % 16;
        std::vector<int> on;
        for (int i = 0; i < unitSteps; ++i)
            if (bar[(size_t) ((i + offset) % 16)]) on.push_back (i);
        if (on.empty()) on = { 0 };
        return on;
    }

    double contourTarget (int type, double t) // t de 0 a 1, devuelve -1..1
    {
        switch (type)
        {
            case 0:  return std::sin (t * juce::MathConstants<double>::pi) * 1.4 - 0.4;   // arco
            case 1:  return -0.8 + 1.6 * t;                                              // sube
            case 2:  return 0.8 - 1.6 * t;                                               // baja
            case 3:  return 0.8 * std::sin (t * juce::MathConstants<double>::twoPi * 2); // ola
            default: return 0.0;                                                         // tranquila
        }
    }

    struct Ctx
    {
        const GeneratorSettings& s;
        const StyleDef& st;
        const std::vector<int>& pool;
        std::array<bool, 12> chord;
        int centerIdx;
        int span;          // cuántas notas puede alejarse
        int contour;
        int perOctave;     // notas de la escala por octava
        int totalSteps;
        juce::Random& r;
    };

    int clampIdx (const Ctx& c, int i) { return juce::jlimit (0, (int) c.pool.size() - 1, i); }

    // Crea un pedazo de melodía nuevo (motivo).
    std::vector<MelodyNote> makeMotif (Ctx& c, int unitStart, int unitSteps, int& idx)
    {
        auto& r = c.r;
        const auto onsets = makeOnsets (c.s, c.st, unitStart, unitSteps, r);
        const float jumps = juce::jlimit (0.0f, 1.0f, c.s.jumps + c.st.extraLeaps);
        int direction = r.nextBool() ? 1 : -1;
        std::vector<MelodyNote> notes;

        for (size_t k = 0; k < onsets.size(); ++k)
        {
            const int on = onsets[k];
            const int next = (k + 1 < onsets.size()) ? onsets[k + 1] : unitSteps;
            const int gap = next - on;
            int len = gap;
            switch (c.st.lengths)
            {
                case Short:  len = juce::jmin (gap, 1 + r.nextInt (2)); break;
                case Legato: len = juce::jmin (gap, 4); if (len > 1 && r.nextFloat() < 0.25f) --len; break;
                case Long:   len = juce::jmin (gap, 8); break;
            }

            // a dónde "quiere" ir la melodía según su forma
            const double t = (unitStart + on) / (double) juce::jmax (1, c.totalSteps);
            const int target = c.centerIdx + (int) std::round (contourTarget (c.contour, t) * c.span);

            int step;
            const float x = r.nextFloat();
            if (c.st.arpeggio)
            {
                if (r.nextFloat() < 0.25f) direction = -direction;
                step = direction * (x < 0.85f ? 1 : 2);
            }
            else if (x < c.st.repeatNotes)
                step = 0;
            else
            {
                const float leap = 0.06f + jumps * 0.45f;
                const int size = (r.nextFloat() < 1.0f - leap) ? 1 + (r.nextFloat() < 0.3f ? 1 : 0)
                                                                 : 2 + r.nextInt (2 + (int) (jumps * 4.0f));
                const int toward = target > idx ? 1 : (target < idx ? -1 : (r.nextBool() ? 1 : -1));
                step = (r.nextFloat() < 0.65f ? toward : -toward) * size;
            }

            if (c.st.octaveJumps > 0.0f && r.nextFloat() < c.st.octaveJumps)
                step = (idx > c.centerIdx ? -1 : 1) * c.perOctave;

            idx = clampIdx (c, idx + step);
            if (std::abs (idx - c.centerIdx) > c.span + 2)
                idx = clampIdx (c, idx - (idx > c.centerIdx ? 2 : -2));

            // en los tiempos fuertes, preferir notas del acorde (suena más "correcto")
            if (! c.st.arpeggio && (on % 8 == 0) && ! c.chord[(size_t) (c.pool[(size_t) idx] % 12)])
                for (int d : { 1, -1, 2, -2 })
                {
                    const int j = clampIdx (c, idx + d);
                    if (c.chord[(size_t) (c.pool[(size_t) j] % 12)]) { idx = j; break; }
                }

            MelodyNote n;
            n.pitch = c.pool[(size_t) idx];
            n.start = on;
            n.length = juce::jmax (1, len);
            n.velocity = (on % 4 == 0) ? 105 + r.nextInt (18) : 78 + r.nextInt (22);
            notes.push_back (n);
        }
        return notes;
    }

    // Cambia un poco un motivo que se repite (para que no suene a copia exacta).
    std::vector<MelodyNote> transform (Ctx& c, std::vector<MelodyNote> m, int kind, int unitSteps)
    {
        auto& r = c.r;
        if (m.empty()) return m;
        switch (kind)
        {
            case 1: // mover todo arriba o abajo dentro de la escala
            {
                const int shift = (r.nextBool() ? 1 : -1) * (1 + r.nextInt (2));
                for (auto& n : m) n.pitch = c.pool[(size_t) clampIdx (c, nearestIndex (c.pool, n.pitch) + shift)];
                break;
            }
            case 2: // espejo: lo que subía ahora baja
            {
                const int pivot = nearestIndex (c.pool, m.front().pitch);
                for (auto& n : m) n.pitch = c.pool[(size_t) clampIdx (c, 2 * pivot - nearestIndex (c.pool, n.pitch))];
                break;
            }
            case 3: // cambiar el final
            {
                const size_t from = m.size() > 2 ? m.size() - 2 : 0;
                for (size_t i = from; i < m.size(); ++i)
                {
                    const int d = (r.nextBool() ? 1 : -1) * (1 + r.nextInt (2));
                    m[i].pitch = c.pool[(size_t) clampIdx (c, nearestIndex (c.pool, m[i].pitch) + d)];
                }
                break;
            }
            case 4: // mismo ritmo, notas un poco distintas
                for (auto& n : m)
                    if (r.nextFloat() < 0.35f)
                        n.pitch = c.pool[(size_t) clampIdx (c, nearestIndex (c.pool, n.pitch) + (r.nextBool() ? 1 : -1))];
                break;
            default: break; // 0 = igualito
        }
        juce::ignoreUnused (unitSteps);
        return m;
    }
}


// ---------------- Acordes ----------------
namespace
{
    // Progresiones por estilo, en grados de la escala (0 = tónica).
    const std::vector<std::vector<int>>& progressionsFor (int style, bool minor)
    {
        static const std::vector<std::vector<int>> minorGeneric = { { 0, 5, 2, 6 }, { 0, 3, 4, 0 }, { 0, 5, 6, 0 }, { 0, 3, 5, 4 }, { 0, 6, 5, 6 } };
        static const std::vector<std::vector<int>> majorGeneric = { { 0, 4, 5, 3 }, { 0, 5, 3, 4 }, { 0, 3, 4, 3 }, { 5, 3, 0, 4 }, { 0, 3, 5, 4 } };
        static const std::vector<std::vector<int>> reggaetonMin = { { 0, 5, 2, 6 }, { 0, 5, 6, 0 }, { 0, 3, 5, 6 }, { 5, 6, 0, 0 } };
        static const std::vector<std::vector<int>> trapMin = { { 0, 5, 6, 4 }, { 0, 0, 5, 5 }, { 0, 3, 5, 4 }, { 0, 1, 0, 6 } };
        static const std::vector<std::vector<int>> afroMaj = { { 1, 4, 0, 0 }, { 0, 5, 3, 4 }, { 3, 4, 2, 5 }, { 0, 3, 1, 4 } };
        static const std::vector<std::vector<int>> rnb = { { 1, 4, 0, 5 }, { 3, 2, 1, 0 }, { 0, 5, 1, 4 } };
        static const std::vector<std::vector<int>> dembowMin = { { 0, 5, 2, 6 }, { 0, 6, 5, 6 }, { 0, 3, 4, 0 }, { 0, 5, 6, 4 } };
        static const std::vector<std::vector<int>> hiphopMin = { { 0, 5, 0, 5 }, { 0, 3, 6, 5 }, { 0, 6, 5, 4 }, { 0, 3, 0, 4 } };
        static const std::vector<std::vector<int>> hiphopMaj = { { 1, 4, 0, 5 }, { 0, 5, 3, 4 }, { 3, 4, 0, 0 } };
        static const std::vector<std::vector<int>> funkMin = { { 0, 0, 5, 6 }, { 0, 3, 0, 4 }, { 0, 6, 0, 6 }, { 0, 5, 3, 4 } };
        static const std::vector<std::vector<int>> funkMaj = { { 0, 4, 0, 4 }, { 0, 3, 4, 4 }, { 0, 5, 3, 4 } };
        static const std::vector<std::vector<int>> caribeMaj = { { 0, 3, 4, 0 }, { 0, 4, 0, 4 }, { 0, 3, 0, 4 }, { 0, 5, 3, 4 } };
        static const std::vector<std::vector<int>> caribeMin = { { 0, 3, 4, 0 }, { 0, 6, 5, 4 }, { 0, 5, 3, 4 } };

        switch (style)
        {
            case Styles::Reggaeton: case Styles::Dancehall: return minor ? reggaetonMin : majorGeneric;
            case Styles::Trap: case Styles::Electronica:    return minor ? trapMin : majorGeneric;
            case Styles::Afrobeat:                          return minor ? reggaetonMin : afroMaj;
            case Styles::RnB:                               return rnb;
            case Styles::Dembow:                            return minor ? dembowMin : majorGeneric;
            case Styles::HipHop:                            return minor ? hiphopMin : hiphopMaj;
            case Styles::FunkBR:                            return minor ? funkMin : funkMaj;
            case Styles::Caribe:                            return minor ? caribeMin : caribeMaj;
            default:                                        return minor ? minorGeneric : majorGeneric;
        }
    }

    // ritmo del acorde (por compás): 'x' = golpe, '-' = se sostiene
    const char* chordRhythmFor (int style, juce::Random& r)
    {
        switch (style)
        {
            case Styles::Reggaeton: return r.nextBool() ? "x--x--x-x--x--x-" : "x--x---x--x-----";
            case Styles::Dancehall: return "x--x--x---x--x--";
            case Styles::Afrobeat:  return r.nextBool() ? "x-----x---x-----" : "--x---x---x---x-";
            case Styles::Electronica: return "x---x---x---x---";
            case Styles::Dembow:    return r.nextBool() ? "x-.x-.x-x-.x-.x-" : "x..x..x.x..x..x.";
            case Styles::HipHop:    return r.nextBool() ? "x-------x-------" : "x---------------";
            case Styles::FunkBR:    return "x--x--x---x--x--";
            case Styles::Caribe:    return r.nextBool() ? "..x-..x-..x-..x-" : "x-.x-.x-x-.x-.x-";
            default:                return "x---------------";
        }
    }

    // ritmo del bajo (por compás): 'x' = nota, '-' = se sostiene, '.' = silencio
    const char* bassRhythmFor (int style, juce::Random& r)
    {
        switch (style)
        {
            case Styles::Reggaeton: return r.nextBool() ? "x--x----x--x----" : "x-----x-x-------";
            case Styles::Dembow:    return "x..x..x.x..x..x.";
            case Styles::Trap:      return r.nextBool() ? "x-------x-----x-" : "x-----x---x-----";
            case Styles::HipHop:    return r.nextBool() ? "x-----x-x-------" : "x--.x-----x-----";
            case Styles::Dancehall: return "x--x--x---------";
            case Styles::Afrobeat:  return r.nextBool() ? "x..x..x...x.x..." : "x-----x---x---x-";
            case Styles::FunkBR:    return "x--x--x---x--x--";
            case Styles::Caribe:    return "x--x-.x-x--x-.x-";
            case Styles::Electronica: return "..x-..x-..x-..x-";
            case Styles::RnB: case Styles::Balada: return "x-------x---x---";
            default:                return "x-------x-------";
        }
    }

    // Arpegio: forma de recorrer las notas del acorde y cada cuántos pasos suena
    struct ArpDef { int shape; int every; };   // shape 0 sube, 1 baja, 2 sube y baja, 3 1-5-8-5
    ArpDef arpFor (int style, juce::Random& r)
    {
        switch (style)
        {
            case Styles::Trap: case Styles::Electronica: return { r.nextInt (3), 1 };
            case Styles::Dembow: case Styles::FunkBR:    return { 3, 2 };
            case Styles::Arpegio:                        return { r.nextInt (4), 1 };
            case Styles::RnB: case Styles::Balada: case Styles::HipHop: return { 2, 2 };
            default:                                     return { r.nextInt (4), 2 };
        }
    }
}

void MelodyGenerator::addChords (Pattern& p, const GeneratorSettings& s, juce::Random& r)
{
    // grados de la escala desde la tónica
    std::vector<int> degrees;
    for (int i = 0; i < 12; ++i)
        if (s.allowed[(size_t) ((s.root + i) % 12)]) degrees.push_back (i);
    if (degrees.size() < 5) return;

    const bool minor = s.allowed[(size_t) ((s.root + 3) % 12)] && ! s.allowed[(size_t) ((s.root + 4) % 12)];
    const auto& progs = progressionsFor (p.styleId, minor);
    const auto& prog = progs[(size_t) r.nextInt ((int) progs.size())];
    const char* rh = chordRhythmFor (p.styleId, r);
    const char* bassRh = bassRhythmFor (p.styleId, r);
    const auto arp = arpFor (p.styleId, r);
    const bool sevenths = p.styleId == Styles::RnB || p.styleId == Styles::Afrobeat || p.styleId == Styles::Balada || p.styleId == Styles::HipHop;
    const int n = (int) degrees.size();
    const int base = (s.baseOctave) * 12 + s.root; // una octava abajo de la melodía

    static const char* names[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    juce::StringArray nameList;

    const int chordsCount = juce::jmax (1, s.bars == 1 ? 2 : s.bars);
    const int stepsPerChord = p.lengthSteps / chordsCount;
    p.barChordTones.assign ((size_t) chordsCount, {});

    for (int c = 0; c < chordsCount; ++c)
    {
        const int deg = prog[(size_t) (c % (int) prog.size())] % n;
        std::vector<int> tones;
        for (int k = 0; k < (sevenths ? 4 : 3); ++k)
        {
            const int idx = deg + 2 * k;
            tones.push_back (base + degrees[(size_t) (idx % n)] + 12 * (idx / n));
        }
        // inversión suave: mantener el acorde cerca del centro
        for (auto& t : tones) while (t > base + 14) t -= 12;
        std::sort (tones.begin(), tones.end());

        for (int t : tones) p.barChordTones[(size_t) c][(size_t) (t % 12)] = true;

        const int root = tones.empty() ? 0 : (base + degrees[(size_t) (deg % n)]) % 12;
        const int third = (degrees[(size_t) ((deg + 2) % n)] - degrees[(size_t) deg] + 12) % 12;
        nameList.add (juce::String (names[root]) + (third == 3 ? "m" : (third == 4 ? "" : "sus")) + (sevenths ? "7" : ""));

        const int start = c * stepsPerChord;
        // golpes del acorde dentro de su espacio
        for (int st = 0; st < stepsPerChord; ++st)
        {
            if (rh[st % 16] != 'x') continue;
            int len = 1;
            while (st + len < stepsPerChord && rh[(st + len) % 16] == '-') ++len;
            for (int t : tones)
                p.chords.push_back ({ t, (double) (start + st), (double) len, st == 0 ? 92 : 80 });
        }

        // ---- Bajo: la raíz del acorde (a veces la quinta o la octava) con el ritmo del estilo ----
        int bassRoot = base + degrees[(size_t) (deg % n)] - 12;
        while (bassRoot < 36) bassRoot += 12;
        while (bassRoot > 47) bassRoot -= 12;
        const int fifth = bassRoot + 7;
        const bool moves = p.styleId == Styles::Dembow || p.styleId == Styles::Caribe || p.styleId == Styles::Afrobeat
                           || p.styleId == Styles::FunkBR || p.styleId == Styles::Dancehall;
        int hit = 0;
        for (int st = 0; st < stepsPerChord; ++st)
        {
            if (bassRh[st % 16] != 'x') continue;
            int len = 1;
            while (st + len < stepsPerChord && bassRh[(st + len) % 16] == '-') ++len;
            int pitch = bassRoot;
            if (moves && hit > 0 && s.allowed[(size_t) (fifth % 12)] && r.nextFloat() < 0.3f) pitch = fifth;
            else if (hit > 0 && r.nextFloat() < 0.15f) pitch = bassRoot + 12;
            p.bass.push_back ({ pitch, (double) (start + st), (double) len, hit == 0 ? 104 : 92 });
            ++hit;
        }

        // ---- Arpegio con las notas del acorde, una octava arriba ----
        std::vector<int> up;
        for (int t : tones) up.push_back (t + 12);
        if (arp.shape == 3 && up.size() >= 3) up = { up[0], up[2], up[0] + 12, up[2] };
        else if (arp.shape == 1) std::reverse (up.begin(), up.end());
        else if (arp.shape == 2 && up.size() >= 3) { auto down = up; for (int k = (int) down.size() - 2; k > 0; --k) up.push_back (down[(size_t) k]); }
        int k = 0;
        for (int st = 0; st < stepsPerChord; st += arp.every)
            p.arp.push_back ({ up[(size_t) (k++ % (int) up.size())], (double) (start + st), (double) arp.every * 0.9, st % 4 == 0 ? 84 : 70 });
    }
    p.chordNames = nameList.joinIntoString (" - ");
}

Pattern MelodyGenerator::applyFeel (const Pattern& in, float swing, float humanize)
{
    if (swing <= 0.001f && humanize <= 0.001f) return in;
    Pattern p = in;
    auto feel = [&] (std::vector<MelodyNote>& notes, int salt)
    {
        for (size_t i = 0; i < notes.size(); ++i)
        {
            auto& n = notes[i];
            juce::Random r ((juce::int64) (n.pitch * 7919 + (int) (n.start * 4) * 104729 + salt));
            // swing: las notas en el "y" (pasos impares) se retrasan
            const double frac = n.start - std::floor (n.start);
            if (frac < 0.01 && ((int) std::floor (n.start)) % 2 == 1)
                n.start += swing * 0.5;
            if (humanize > 0.0f)
            {
                n.start = juce::jmax (0.0, n.start + (r.nextFloat() - 0.5f) * humanize * 0.25f);
                n.velocity = juce::jlimit (30, 127, n.velocity + (int) ((r.nextFloat() - 0.5f) * humanize * 40.0f));
                n.length = juce::jmax (0.25, n.length * (1.0 - r.nextFloat() * humanize * 0.15));
            }
            n.start = juce::jmin (n.start, (double) p.lengthSteps - 0.25);
            n.length = juce::jmin (n.length, p.lengthSteps - n.start);
        }
    };
    feel (p.notes, 1);
    feel (p.chords, 2);
    feel (p.bass, 3);
    feel (p.arp, 4);
    return p;
}

juce::StringArray Styles::names()
{
    juce::StringArray n;
    for (auto& s : styles()) n.add (s.name);
    n.add ("Sorpresa (mezcla)");
    return n;
}

Pattern MelodyGenerator::generate (const GeneratorSettings& input, juce::int64 seed)
{
    juce::Random r (seed);
    GeneratorSettings s = input;
    bool anyAllowed = false;
    for (bool b : s.allowed) anyAllowed |= b;
    if (! anyAllowed) s.allowed.fill (true);

    int styleId = s.style;
    if (styleId < 0 || styleId >= (int) styles().size())
        styleId = r.nextInt ((int) styles().size());
    const auto& st = styles()[(size_t) styleId];

    Pattern p;
    p.lengthSteps = 16 * s.bars;

    const int rootPitch = (s.baseOctave + 1) * 12 + s.root;
    const auto fullPool = buildPool (s.allowed, rootPitch - 12, rootPitch + 24);
    const auto chord = chordTones (s);

    std::vector<int> pool = fullPool;
    if (st.arpeggio)
    {
        pool.clear();
        for (int n : fullPool) if (chord[(size_t) (n % 12)]) pool.push_back (n);
    }
    if (pool.empty()) return p;

    int perOctave = 0;
    for (int n : pool) if (n >= rootPitch && n < rootPitch + 12) ++perOctave;

    const int contour = r.nextInt (5);
    Ctx c { s, st, pool, chord, 0, 0, contour, juce::jmax (1, perOctave), p.lengthSteps, r };
    c.centerIdx = juce::jlimit (0, (int) pool.size() - 1, nearestIndex (pool, rootPitch) + st.registerShift * juce::jmax (1, perOctave / 3) + 1);
    c.span = juce::jmax (2, (int) std::round (perOctave * (0.5f + s.jumps * 0.6f)));

    // Forma de la frase
    const int unitSteps = (s.bars >= 2 || s.useRhythm) ? 16 : 8; // con tu ritmo, siempre compases completos
    const int units = p.lengthSteps / unitSteps;
    const juce::String form = structures[r.nextInt ((int) (sizeof (structures) / sizeof (structures[0])))];
    juce::String letters;
    for (auto ch : form) if (ch != '\'') letters << juce::String::charToString (ch);

    std::map<juce::juce_wchar, std::vector<MelodyNote>> motifs;
    int idx = juce::jlimit (0, (int) pool.size() - 1, c.centerIdx - 1 + r.nextInt (3));

    for (int u = 0; u < units; ++u)
    {
        const int pos = u % 4;
        const auto letter = letters[juce::jmin (pos, letters.length() - 1)];
        const int unitStart = u * unitSteps;
        std::vector<MelodyNote> notes;

        auto it = motifs.find (letter);
        if (it == motifs.end())
        {
            notes = makeMotif (c, unitStart, unitSteps, idx);
            motifs[letter] = notes;
        }
        else
        {
            int kind = r.nextInt (5);
            if (u < 4 && form.indexOfChar ('\'') < 0 && r.nextFloat() < 0.45f) kind = 0;      // a veces repetir igualito
            if (u >= 4) kind = 1 + r.nextInt (4);                        // segunda mitad: más cambios
            notes = transform (c, it->second, kind, unitSteps);
            if (! notes.empty()) idx = nearestIndex (pool, notes.back().pitch);
        }

        for (auto& n : notes) n.start += unitStart;

        // La última nota cae en la tónica para que suene "terminada".
        if (u == units - 1 && ! notes.empty())
        {
            auto& last = notes.back();
            int best = last.pitch, bestDist = 1000;
            for (int n : fullPool)
                if (n % 12 == s.root && std::abs (n - last.pitch) < bestDist) { best = n; bestDist = std::abs (n - last.pitch); }
            last.pitch = best;
            last.length = juce::jmax (last.length, juce::jmin (4.0, (double) p.lengthSteps - last.start));
        }

        p.notes.insert (p.notes.end(), notes.begin(), notes.end());
    }

    p.styleId = styleId;
    p.description = juce::String (st.name) + "  |  forma " + form + "  |  " + contourNames[contour];

    if (s.withChords)
    {
        addChords (p, s, r);
        // la melodía se acomoda a los acordes: en los tiempos fuertes usa notas del acorde
        if (! p.barChordTones.empty())
        {
            const int per = p.lengthSteps / (int) p.barChordTones.size();
            for (size_t i = 0; i + 1 < p.notes.size(); ++i)
            {
                auto& n = p.notes[i];
                if (((int) n.start) % 8 != 0) continue;
                const auto& ct = p.barChordTones[(size_t) juce::jlimit (0, (int) p.barChordTones.size() - 1, (int) n.start / per)];
                if (ct[(size_t) (n.pitch % 12)]) continue;
                const int idx = nearestIndex (fullPool, n.pitch);
                for (int d : { 1, -1, 2, -2 })
                {
                    const int j = juce::jlimit (0, (int) fullPool.size() - 1, idx + d);
                    if (ct[(size_t) (fullPool[(size_t) j] % 12)]) { n.pitch = fullPool[(size_t) j]; break; }
                }
            }
        }
        p.description << "  |  " << p.chordNames;
    }
    return p;
}

juce::MemoryBlock MelodyGenerator::midiForClipboard (const Pattern& p, double bpm, int what)
{
    constexpr double ticksPerStep = 240.0;
    juce::MidiMessageSequence seq;
    seq.addEvent (juce::MidiMessage::tempoMetaEvent ((int) (60000000.0 / juce::jmax (20.0, bpm))), 0);
    seq.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0);

    // si dos capas tocan la misma nota al mismo tiempo queda una sola: encimadas se cortarían entre ellas
    std::vector<MelodyNote> notes;
    for (int l = 0; l < Pattern::numLayers; ++l)
        if (what == 0 || what == l + 1) notes.insert (notes.end(), p.layer (l).begin(), p.layer (l).end());
    if (notes.empty()) return {};
    std::sort (notes.begin(), notes.end(), [] (const MelodyNote& a, const MelodyNote& b) { return a.pitch != b.pitch ? a.pitch < b.pitch : a.start < b.start; });
    std::vector<MelodyNote> clean;
    for (const auto& n : notes)
    {
        if (! clean.empty() && clean.back().pitch == n.pitch && clean.back().start + clean.back().length > n.start + 0.001)
        {
            auto& last = clean.back();
            if (n.start - last.start < 0.5) { last.length = juce::jmax (last.length, n.length); continue; }
            last.length = n.start - last.start;
        }
        clean.push_back (n);
    }
    for (const auto& n : clean)
    {
        const double on = std::round (n.start * ticksPerStep);
        seq.addEvent (juce::MidiMessage::noteOn (1, n.pitch, (juce::uint8) n.velocity), on);
        seq.addEvent (juce::MidiMessage::noteOff (1, n.pitch), juce::jmax (on + 1, std::round ((n.start + n.length) * ticksPerStep) - 1));
    }
    seq.addEvent (juce::MidiMessage::endOfTrack(), (double) p.lengthSteps * ticksPerStep);
    seq.sort();
    seq.updateMatchedPairs();

    auto toBytes = [] (const juce::MidiMessageSequence& track)
    {
        juce::MidiFile mf;
        mf.setTicksPerQuarterNote (960);
        mf.addTrack (track);
        juce::MemoryOutputStream out;
        return mf.writeTo (out, 0) ? out.getMemoryBlock() : juce::MemoryBlock();
    };
    // Windows puede redondear el tamaño de lo copiado y dejar bytes de más al final, que no son MIDI.
    // Un texto de relleno (4 bytes + letras) deja el tamaño justo en un múltiplo de 16.
    const int spare = (int) ((toBytes (seq).getSize() + 4) % 16);
    seq.addEvent (juce::MidiMessage::textMetaEvent (1, juce::String::repeatedString (" ", (16 - spare) % 16)), 0);
    seq.sort();
    return toBytes (seq);
}

bool MelodyGenerator::writeMidiFile (const Pattern& p, double bpm, const juce::File& file, int what)
{
    constexpr int ppq = 960;
    constexpr double ticksPerStep = ppq / 4.0;

    auto makeTrack = [&] (const std::vector<MelodyNote>& notes, const juce::String& name, bool tempo)
    {
        juce::MidiMessageSequence seq;
        if (tempo)
        {
            seq.addEvent (juce::MidiMessage::tempoMetaEvent ((int) (60000000.0 / juce::jmax (20.0, bpm))), 0);
            seq.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0);
        }
        seq.addEvent (juce::MidiMessage::textMetaEvent (3, name), 0);
        for (const auto& n : notes)
        {
            const double on = std::round (n.start * ticksPerStep);
            const double off = std::round ((n.start + n.length) * ticksPerStep) - 1;
            seq.addEvent (juce::MidiMessage::noteOn (1, n.pitch, (juce::uint8) n.velocity), on);
            seq.addEvent (juce::MidiMessage::noteOff (1, n.pitch), juce::jmax (on + 1, off));
        }
        seq.addEvent (juce::MidiMessage::endOfTrack(), (double) p.lengthSteps * ticksPerStep);
        seq.sort();
        seq.updateMatchedPairs();
        return seq;
    };

    juce::MidiFile mf;
    mf.setTicksPerQuarterNote (ppq);
    bool first = true;
    for (int l = 0; l < Pattern::numLayers; ++l)
    {
        if (what != 0 && what != l + 1) continue;
        if (l > 0 && p.layer (l).empty()) continue;
        mf.addTrack (makeTrack (p.layer (l), juce::String ("MonoBoy-Lab ") + Pattern::layerName (l), first));
        first = false;
    }
    if (mf.getNumTracks() == 0) return false;

    file.deleteFile();
    juce::FileOutputStream out (file);
    if (! out.openedOk())
        return false;
    return mf.writeTo (out, 1);
}
