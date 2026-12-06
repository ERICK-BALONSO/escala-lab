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

    p.description = juce::String (st.name) + "  |  forma " + form + "  |  " + contourNames[contour];
    return p;
}

bool MelodyGenerator::writeMidiFile (const Pattern& p, double bpm, const juce::File& file)
{
    constexpr int ppq = 960;
    constexpr int ticksPerStep = ppq / 4;

    juce::MidiMessageSequence seq;
    seq.addEvent (juce::MidiMessage::tempoMetaEvent ((int) (60000000.0 / juce::jmax (20.0, bpm))), 0);
    seq.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0);
    seq.addEvent (juce::MidiMessage::textMetaEvent (3, "MonoBoy-Lab"), 0);

    for (const auto& n : p.notes)
    {
        const double on = n.start * ticksPerStep;
        const double off = (n.start + n.length) * ticksPerStep - 1;
        seq.addEvent (juce::MidiMessage::noteOn (1, n.pitch, (juce::uint8) n.velocity), on);
        seq.addEvent (juce::MidiMessage::noteOff (1, n.pitch), off);
    }
    seq.addEvent (juce::MidiMessage::endOfTrack(), (double) p.lengthSteps * ticksPerStep);
    seq.sort();
    seq.updateMatchedPairs();

    juce::MidiFile mf;
    mf.setTicksPerQuarterNote (ppq);
    mf.addTrack (seq);

    file.deleteFile();
    juce::FileOutputStream out (file);
    if (! out.openedOk())
        return false;
    return mf.writeTo (out, 1);
}
