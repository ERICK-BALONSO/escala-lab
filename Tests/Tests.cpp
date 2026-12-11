// Pruebas rápidas: genera melodías, revisa que estén en la escala, reproduce y exporta MIDI.
#include "../Source/PianoRoll.h"
#include "../Source/MelodyDetector.h"
#include "../Source/AiSeparator.h"
#include "../Source/PluginProcessor.h"
#include "../Source/SongAnalyzer.h"
#include <iostream>
#include <cstdio>
#include <set>

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    std::setvbuf (stdout, nullptr, _IONBF, 0);
    int failures = 0;
    auto check = [&] (bool ok, const char* what) { std::cout << (ok ? "OK   " : "FALLA ") << what << "\n"; if (! ok) ++failures; };

    EscalaLabProcessor p;
    p.setRateAndBufferSizeDetails (44100.0, 512);
    p.prepareToPlay (44100.0, 512);

    for (int root = 0; root < 12; ++root)
        for (int sc = 0; sc < (int) Scales::all().size(); ++sc)
        for (int st = 0; st <= Styles::sorpresa; ++st)
        {
            p.params.getParameter ("style")->setValueNotifyingHost (p.params.getParameter ("style")->convertTo0to1 ((float) st));
            p.params.getParameter ("root")->setValueNotifyingHost (p.params.getParameter ("root")->convertTo0to1 ((float) root));
            p.params.getParameter ("scale1")->setValueNotifyingHost (p.params.getParameter ("scale1")->convertTo0to1 ((float) sc));
            p.generateVariations();
            const auto mask = p.getCombinedMask();
            for (int v = 0; v < EscalaLabProcessor::numVariations; ++v)
            {
                p.selectVariation (v);
                auto pat = p.getPattern();
                for (auto& n : pat.notes)
                    if (! mask[(size_t) (n.pitch % 12)] || n.start < 0 || n.start + n.length > pat.lengthSteps + 0.001)
                    { check (false, "nota fuera de escala o fuera del patron"); return 1; }
                if (pat.notes.empty()) { check (false, "variacion vacia"); return 1; }
                if (pat.notes.back().pitch % 12 != root) { check (false, "no termina en la tonica"); return 1; }
            }
        }
    check (true, "todas las variaciones (12 tonicas x 15 escalas x 10 estilos x 8) estan en la escala y terminan en la tonica");

    // Variedad: muchas melodias distintas
    {
        std::set<juce::String> unique; int total = 0;
        p.params.getParameter ("root")->setValueNotifyingHost (0.0f);
        p.params.getParameter ("scale1")->setValueNotifyingHost (p.params.getParameter ("scale1")->convertTo0to1 (1.0f));
        p.params.getParameter ("style")->setValueNotifyingHost (1.0f); // sorpresa
        for (int g = 0; g < 25; ++g)
        {
            p.generateVariations();
            for (int v = 0; v < EscalaLabProcessor::numVariations; ++v)
            {
                p.selectVariation (v);
                juce::String key;
                for (auto& n : p.getPattern().notes) key << n.pitch << ":" << n.start << ":" << n.length << ",";
                unique.insert (key); ++total;
            }
        }
        std::cout << "     melodias distintas: " << (int) unique.size() << "/" << total << "\n";
        check ((int) unique.size() >= total - 2, "casi nunca se repite una melodia");
        std::cout << "     ejemplo: " << p.getPattern().description << "\n";
    }

    // Dos escalas combinadas
    p.params.getParameter ("root")->setValueNotifyingHost (0.0f);
    p.params.getParameter ("scale1")->setValueNotifyingHost (p.params.getParameter ("scale1")->convertTo0to1 (5.0f)); // penta menor
    p.params.getParameter ("scale2")->setValueNotifyingHost (p.params.getParameter ("scale2")->convertTo0to1 (7.0f)); // blues
    const auto m = p.getCombinedMask();
    int count = 0; for (bool b : m) count += b;
    check (count == 6, "penta menor + blues en Do = 6 notas");

    // Ritmo del usuario
    std::array<bool, 16> r {}; r[0] = r[3] = r[6] = r[10] = true;
    p.setRhythm (r);
    p.params.getParameter ("useRhythm")->setValueNotifyingHost (1.0f);
    p.params.getParameter ("bars")->setValueNotifyingHost (0.0f); // 1 compas
    p.generateVariations();
    int matches = 0, total = 0;
    p.params.getParameter ("style")->setValueNotifyingHost (0.0f); // libre
    for (int v = 0; v < 4; ++v) { p.selectVariation (v); for (auto& n : p.getPattern().notes) { ++total; matches += r[(size_t) n.start]; } }
    std::cout << "     notas que caen en tu ritmo: " << matches << "/" << total << "\n";
    check (total > 0 && matches >= total * 0.7, "las melodias siguen el ritmo de ejemplo");

    // Reproducción (vista previa sin host)
    p.params.getParameter ("bars")->setValueNotifyingHost (p.params.getParameter ("bars")->convertTo0to1 (2.0f));
    p.generateVariations();
    p.setPreviewing (true);
    juce::AudioBuffer<float> buf (2, 512);
    int ons = 0, offs = 0; float peak = 0;
    const int blocks = (int) (44100.0 * 8.0 / 512.0) + 2; // 4 compases a 120 bpm = 8 s
    for (int b = 0; b < blocks; ++b)
    {
        juce::MidiBuffer mb;
        p.processBlock (buf, mb);
        for (auto meta : mb) { auto msg = meta.getMessage(); ons += msg.isNoteOn(); offs += msg.isNoteOff(); }
        peak = std::max (peak, buf.getMagnitude (0, 512));
    }
    p.setPreviewing (false);
    { juce::MidiBuffer mb; p.processBlock (buf, mb); for (auto meta : mb) offs += meta.getMessage().isNoteOff(); }
    std::cout << "     notas tocadas: " << ons << ", apagadas: " << offs << ", nivel: " << peak << "\n";
    check (ons >= (int) p.getPattern().notes.size() && ons == offs, "reproduce todas las notas y las apaga");
    check (peak > 0.01f && peak < 1.0f, "se escucha y no satura");

    // Exportar MIDI
    auto f = p.exportMidiToTempFile();
    check (f.existsAsFile(), "se crea el archivo .mid");
    juce::MidiFile mf; juce::FileInputStream in (f); mf.readFrom (in);
    int fileNotes = 0;
    for (auto* e : *mf.getTrack (0)) fileNotes += e->message.isNoteOn();
    check (fileNotes == (int) p.getPattern().notes.size(), "el .mid tiene las mismas notas");
    std::cout << "     archivo: " << f.getFullPathName() << "\n";

    // Guardar y cargar el estado (cuando guardas tu proyecto de FL)
    juce::MemoryBlock state; p.getStateInformation (state);
    EscalaLabProcessor p2; p2.setStateInformation (state.getData(), (int) state.getSize());
    check (p2.getPattern().notes.size() == p.getPattern().notes.size() && p2.getRhythm() == p.getRhythm(), "guarda y recupera la melodia y el ritmo");

    // BPM propio: a 60 BPM la vista previa va a la mitad de velocidad que a 120
    {
        p.params.getParameter ("bpm")->setValueNotifyingHost (p.params.getParameter ("bpm")->convertTo0to1 (60.0f));
        check (std::abs (p.getEffectiveBpm() - 60.0) < 0.01, "el BPM elegido se usa cuando FL no da tempo");
        p.togglePreview();
        for (int b = 0; b < 86; ++b) { juce::MidiBuffer mb; p.processBlock (buf, mb); } // ~1 s
        const double pos = p.getPlayheadSteps();
        p.togglePreview();
        std::cout << "     posicion tras ~1 s a 60 BPM: " << pos << " pasos\n";
        check (pos > 3.5 && pos < 4.5, "1 segundo a 60 BPM = 1 tiempo (4 pasos)");
    }

    // Acordes
    {
        p.params.getParameter ("chords")->setValueNotifyingHost (1.0f);
        p.params.getParameter ("root")->setValueNotifyingHost (p.params.getParameter ("root")->convertTo0to1 (9.0f)); // La
        p.params.getParameter ("scale1")->setValueNotifyingHost (p.params.getParameter ("scale1")->convertTo0to1 (1.0f));
        p.params.getParameter ("scale2")->setValueNotifyingHost (0.0f);
        bool allIn = true, allHave = true; juce::String names;
        for (int st = 0; st < Styles::numStyles; ++st)
        {
            p.params.getParameter ("style")->setValueNotifyingHost (p.params.getParameter ("style")->convertTo0to1 ((float) st));
            p.generateVariations();
            const auto pat = p.getPattern();
            allHave &= ! pat.chords.empty();
            const auto mask = p.getCombinedMask();
            for (auto& n : pat.chords) allIn &= mask[(size_t) (n.pitch % 12)];
            if (st == Styles::Reggaeton) names = pat.chordNames;
        }
        std::cout << "     acordes reggaeton en La menor: " << names << "\n";
        check (allHave, "todos los estilos generan acordes");
        check (allIn, "los acordes usan solo notas de la escala");
        auto f = p.exportMidiToTempFile (0);
        juce::MidiFile mf; { juce::FileInputStream in (f); mf.readFrom (in); }
        check (mf.getNumTracks() == 2, "el MIDI trae 2 pistas (melodia y acordes)");
        auto f2 = p.exportMidiToTempFile (2);
        juce::MidiFile mf2; { juce::FileInputStream in (f2); mf2.readFrom (in); }
        check (mf2.getNumTracks() == 1, "se puede exportar solo acordes");
    }

    // Swing y humanizar
    {
        Pattern t; t.lengthSteps = 16;
        for (int i = 0; i < 16; ++i) t.notes.push_back ({ 60, (double) i, 1.0, 100 });
        auto sw = MelodyGenerator::applyFeel (t, 1.0f, 0.0f);
        check (std::abs (sw.notes[1].start - 1.5) < 0.01 && std::abs (sw.notes[2].start - 2.0) < 0.01, "swing retrasa solo los contratiempos");
        auto hu = MelodyGenerator::applyFeel (t, 0.0f, 1.0f);
        int moved = 0; for (size_t i = 0; i < 16; ++i) moved += std::abs (hu.notes[i].start - t.notes[i].start) > 0.001 || hu.notes[i].velocity != 100;
        auto hu2 = MelodyGenerator::applyFeel (t, 0.0f, 1.0f);
        check (moved > 10 && hu2.notes[5].start == hu.notes[5].start, "humanizar mueve las notas (siempre igual, no cambia cada vez)");
    }

    // Presets
    {
        const auto names = p.getPresetNames();
        std::cout << "     presets: " << names.size() << "\n";
        p.loadPreset (names[0]);
        check (p.getRoot() == 9 && p.getScale1() == 8 && p.getEffectiveBpm() == 94.0, "preset de fabrica se carga (La frigia, 94 BPM)");
        p.savePreset ("Prueba Test");
        p.params.getParameter ("root")->setValueNotifyingHost (0.0f);
        p.loadPreset ("* Prueba Test");
        check (p.getRoot() == 9 && p.getPresetNames().contains ("* Prueba Test"), "guardar y cargar tu propio preset");
        p.getPresetFolder().getChildFile ("Prueba Test.mbpreset").deleteFile();
    }

    // Me gusta
    {
        p.params.getParameter ("style")->setValueNotifyingHost (1.0f); // sorpresa
        p.params.getParameter ("useRhythm")->setValueNotifyingHost (0.0f);
        p.generateVariations();
        p.selectVariation (2);
        const int likedStyle = p.getPattern().styleId;
        p.rateVariation (2, 1);
        int same = 0;
        for (int g = 0; g < 5; ++g) { p.generateVariations(); for (int v = 0; v < 8; ++v) { p.selectVariation (v); same += p.getPattern().styleId == likedStyle; } }
        std::cout << "     variaciones del estilo que te gusto: " << same << "/40\n";
        check (same >= 22, "despues de 'me gusta' la mayoria se parecen");
        p.selectVariation (0);
        const int bad = p.getPattern().styleId;
        p.rateVariation (0, -1);
        int badCount = 0;
        for (int g = 0; g < 5; ++g) { p.generateVariations(); for (int v = 5; v < 8; ++v) { p.selectVariation (v); badCount += p.getPattern().styleId == bad && bad != likedStyle; } }
        check (badCount == 0, "'no me gusta' evita ese estilo en Sorpresa");
    }

    // Sonidos: cada uno suena, sin ruido raro, y con volumen parecido
    {
        bool allOk = true;
        juce::AudioBuffer<float> b2 (2, 512);
        for (int snd = 0; snd < 11; ++snd)
        {
            p.params.getParameter ("sound")->setValueNotifyingHost (p.params.getParameter ("sound")->convertTo0to1 ((float) snd));
            float peak = 0; double sum = 0; int cnt = 0; bool finite = true;
            for (int blk = 0; blk < 100; ++blk)
            {
                juce::MidiBuffer mb;
                if (blk == 0) mb.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
                if (blk == 60) mb.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
                p.processBlock (b2, mb);
                for (int i = 0; i < 512; ++i) { const float v = b2.getSample (0, i); finite &= std::isfinite (v); peak = std::max (peak, std::abs (v)); if (blk < 40) { sum += v * v; ++cnt; } }
            }
            const double rms = std::sqrt (sum / cnt);
            std::cout << "     sonido " << snd << ": pico " << peak << ", rms " << rms << "\n";
            allOk &= finite && peak > 0.02f && peak < 1.0f;
        }
        check (allOk, "los 11 sonidos suenan bien (sin saturar ni quedarse mudos)");
    }



    // Play de FL: si "Sonar con FL" está apagado, el plugin no suena ni manda notas
    {
        struct FakeHost : juce::AudioPlayHead
        {
            double ppq = 0;
            juce::Optional<PositionInfo> getPosition() const override
            {
                PositionInfo i; i.setIsPlaying (true); i.setBpm (100.0); i.setPpqPosition (ppq); return i;
            }
        } host;
        p.setPreviewing (false);
        p.params.getParameter ("sound")->setValueNotifyingHost (0.0f);
        p.setPlayHead (&host);
        auto countNotes = [&]
        {
            int notes = 0; float peak = 0;
            juce::AudioBuffer<float> b (2, 512);
            for (int blk = 0; blk < 400; ++blk)
            {
                juce::MidiBuffer mb;
                p.processBlock (b, mb);
                host.ppq += 512.0 / 44100.0 * 100.0 / 60.0;
                for (const auto m : mb) notes += m.getMessage().isNoteOn();
                if (blk >= 200) peak = std::max (peak, b.getMagnitude (0, 512));
            }
            return std::make_pair (notes, peak);
        };
        p.params.getParameter ("playWithHost")->setValueNotifyingHost (0.0f);
        auto off = countNotes();
        p.params.getParameter ("playWithHost")->setValueNotifyingHost (1.0f);
        auto on = countNotes();
        std::cout << "     Play de FL: apagado " << off.first << " notas, encendido " << on.first << " notas\n";
        check (off.first == 0 && off.second < 1e-6f, "con 'Sonar con FL' apagado, el Play de FL no hace sonar el plugin");
        check (on.first > 0, "con 'Sonar con FL' encendido, suena con el Play de FL");
        p.params.getParameter ("playWithHost")->setValueNotifyingHost (0.0f);
        p.setPlayHead (nullptr);
    }


    // Rendimiento: dibujar el piano roll mientras suena debe ser ligero
    {
        PianoRoll roll (p);
        roll.setSize (1180, roll.getTotalHeight());
        roll.refreshFromProcessor();
        juce::Image img (juce::Image::RGB, 1180, 440, true);
        { juce::Graphics g (img); roll.paintEntireComponent (g, false); } // primera vez (crea el fondo)
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < 60; ++i) { roll.setPlayhead (i * 0.5); juce::Graphics g (img); roll.paintEntireComponent (g, false); }
        const double ms = (juce::Time::getMillisecondCounterHiRes() - t0) / 60.0;
        std::cout << "     piano roll: " << ms << " ms por cuadro\n";
        check (ms < 8.0, "el piano roll se dibuja rapido (menos de 8 ms por cuadro)");
    }


    // Rendimiento del sonido: cuánto de la compu usa al sonar (por sonido)
    {
        p.params.getParameter ("chords")->setValueNotifyingHost (1.0f);
        p.generateVariations();
        double worst = 0;
        for (int snd = 0; snd < 11; ++snd)
        {
            p.params.getParameter ("sound")->setValueNotifyingHost (p.params.getParameter ("sound")->convertTo0to1 ((float) snd));
            p.setPreviewing (true);
            juce::AudioBuffer<float> b (2, 512);
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            const int blocks = 860; // 10 s de audio
            for (int i = 0; i < blocks; ++i) { juce::MidiBuffer mb; p.processBlock (b, mb); }
            const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
            const double pct = ms / 10000.0 * 100.0;
            worst = std::max (worst, pct);
            std::cout << "     sonido " << snd << ": " << pct << " % de un nucleo\n";
            p.setPreviewing (false);
        }
        check (worst < 5.0, "el sonido usa poca compu (menos de 5 % de un nucleo)");
        p.params.getParameter ("chords")->setValueNotifyingHost (0.0f);
    }

    // Voz a MIDI: un "tarareo" sintético (con vibrato, un poco desafinado y con ruido)
    {
        const double sr = 48000.0, bpm = 100.0, stepSec = 60.0 / bpm / 4.0;
        // La menor: La4 Do5 Si4 La4 Mi4 Sol4 La4 La4 (corcheas y negras), con dos notas repetidas
        struct N { int pitch; int start; int len; };
        const std::vector<N> mel { {69,0,2},{72,2,2},{71,4,2},{69,6,4},{64,10,2},{67,12,2},{69,14,3},{69,18,6} };
        const double lead = 0.6;   // silencio al inicio
        const int total = (int) ((lead + 26 * stepSec) * sr);
        std::vector<float> x ((size_t) total, 0.0f);
        juce::Random rnd (7);
        double phase = 0;
        for (int i = 0; i < total; ++i)
        {
            const double t = i / sr - lead;
            float amp = 0; double midi = 0;
            for (auto& n : mel)
            {
                const double a = n.start * stepSec, b = (n.start + n.len) * stepSec - 0.04; // pequeño hueco entre notas
                if (t >= a && t < b)
                {
                    midi = n.pitch - 0.3 + 0.25 * std::sin (2 * juce::MathConstants<double>::pi * 5.5 * t); // 30 cents bajo + vibrato
                    amp = (float) juce::jmin (1.0, (t - a) / 0.03) * (float) juce::jmin (1.0, (b - t) / 0.03);
                }
            }
            const double f = 440.0 * std::pow (2.0, (midi - 69) / 12.0);
            if (amp > 0) phase += 2 * juce::MathConstants<double>::pi * f / sr;
            const float v = (float) (std::sin (phase) + 0.5 * std::sin (2 * phase) + 0.25 * std::sin (3 * phase));
            x[(size_t) i] = 0.25f * amp * v + 0.003f * (rnd.nextFloat() * 2 - 1);
        }
        auto curve = MelodyDetector::track (x.data(), total, sr);
        DetectOptions o; o.bpm = bpm; o.quantize = 1;
        auto r = MelodyDetector::toNotes (curve, o);
        juce::String got;
        for (auto& n : r.pattern.notes) got << n.pitch << "@" << n.start << "/" << n.length << " ";
        std::cout << "     detectado: " << got << "\n     tonalidad: " << SongAnalyzer::keyName (r.keyRoot, r.keyMinor) << "\n";
        bool same = r.pattern.notes.size() == mel.size();
        for (size_t k = 0; same && k < mel.size(); ++k)
            same = r.pattern.notes[k].pitch == mel[k].pitch && std::abs (r.pattern.notes[k].start - mel[k].start) < 0.01;
        check (same, "voz a MIDI: encuentra las 8 notas (incluidas las repetidas) con su altura y su tiempo");
        check ((r.keyRoot == 9 && r.keyMinor) || (r.keyRoot == 0 && ! r.keyMinor), "voz a MIDI: adivina la tonalidad (La menor)");
        // octava y ajuste a escala
        o.octaveShift = -1; o.snapToScale = true; o.scaleMask = Scales::mask (9, 1);
        auto r2 = MelodyDetector::toNotes (curve, o);
        check (! r2.pattern.notes.empty() && r2.pattern.notes[0].pitch == 57, "voz a MIDI: cambiar de octava funciona");
        // nota en vivo
        const float live = MelodyDetector::pitchOf (x.data() + (int) ((lead + 0.1) * sr), (int) (0.08 * sr), sr);
        std::cout << "     nota en vivo: " << live << "\n";
        check (std::abs (live - 68.7f) < 0.6f, "voz a MIDI: la nota en vivo se ve bien");
        // silencio = sin notas
        std::vector<float> quiet ((size_t) sr * 2);
        for (auto& v : quiet) v = 0.002f * (rnd.nextFloat() * 2 - 1);
        auto rq = MelodyDetector::toNotes (MelodyDetector::track (quiet.data(), (int) quiet.size(), sr), o);
        check (rq.pattern.notes.empty(), "voz a MIDI: el silencio no inventa notas");
        // pegar en el piano roll
        p.setPattern (r.pattern);
        check (p.getPattern().notes.size() == mel.size() && p.getPattern().lengthSteps == 32, "voz a MIDI: se pega en el piano roll (2 compases)");
    }

    // Separación con IA: MONOBOY_AI_TEST="mezcla.wav|voz_referencia.wav"
    {
        const auto spec = juce::SystemStats::getEnvironmentVariable ("MONOBOY_AI_TEST", {});
        if (spec.isNotEmpty())
        {
            check (AiSeparator::isAvailable(), "IA: se encuentra el modelo y el motor");
            auto parts = juce::StringArray::fromTokens (spec, "|", "");
            juce::AudioFormatManager fm; fm.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (juce::File (parts[0])));
            std::unique_ptr<juce::AudioFormatReader> rr (fm.createReaderFor (juce::File (parts[1])));
            juce::AudioBuffer<float> mix (2, (int) rd->lengthInSamples), ref (2, (int) rr->lengthInSamples);
            rd->read (&mix, 0, mix.getNumSamples(), 0, true, true);
            rr->read (&ref, 0, ref.getNumSamples(), 0, true, true);
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            auto res = AiSeparator::separate (mix, rd->sampleRate, {}, {});
            std::cout << "     IA: " << (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0 << " s, " << res.error << "\n";
            check (res.ok, "IA: separa sin errores");
            if (res.ok)
            {
                const auto& v = res.stems[AiSeparator::vocals];
                double num = 0, den = 0;
                const int n = juce::jmin (v.getNumSamples(), ref.getNumSamples());
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < n; ++i) { const double a = ref.getSample (ch, i), b = v.getSample (ch, i); num += a * a; den += (a - b) * (a - b); }
                const double sdr = 10 * std::log10 (num / juce::jmax (1e-12, den));
                std::cout << "     IA: voz igual a la de Demucs original: " << sdr << " dB\n";
                check (sdr > 25.0, "IA: la voz sale igual que con Demucs original (> 25 dB)");
            }
            SongAnalysis an; std::atomic<float> pr { 0 };
            SongAnalyzer::separateStems (juce::File (parts[0]), an, pr, [] { return false; });
            check (an.aiStems && an.vocals.existsAsFile() && an.instrumental.existsAsFile() && an.drums.existsAsFile(), "IA: el lector crea voz, instrumental, bateria, bajo y melodia");
        }
    }

    // Lector de canciones: argumentos "archivo|tonica|menor(0/1)|bpm"
    for (int a = 1; a < argc; ++a)
    {
        juce::StringArray parts = juce::StringArray::fromTokens (juce::String (argv[a]), "|", "");
        std::atomic<float> prog { 0.0f };
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        auto res = SongAnalyzer::analyze (juce::File (parts[0]), prog, [] { return false; });
        const auto secs = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
        juce::String rh; for (bool b : res.rhythm) rh << (b ? "x" : ".");
        std::cout << "     " << juce::File (parts[0]).getFileName() << ": " << SongAnalyzer::keyName (res.root, res.minor)
                  << " (seguridad " << (int) (res.keyConfidence * 100) << "%, 2a opcion " << SongAnalyzer::keyName (res.altRoot, res.altMinor)
                  << "), " << res.bpm << " BPM, ritmo " << rh << ", " << secs << " s\n";
        check (res.ok, "se pudo leer la cancion");
        const int er = parts[1].getIntValue(); const bool em = parts[2].getIntValue() == 1;
        const int relRoot = em ? (er + 3) % 12 : (er + 9) % 12;
        const bool exact = res.root == er && res.minor == em;
        const bool relative = res.root == relRoot && res.minor != em;
        std::cout << (exact ? "     tonalidad exacta\n" : "     tonalidad relativa (mismas notas)\n");
        check (exact || relative, "escala correcta (mismas notas)");
        check (std::abs (res.bpm - parts[3].getDoubleValue()) < 1.5, "BPM correcto");
        check (res.drums.existsAsFile() && res.bass.existsAsFile() && res.melodic.existsAsFile(), "se crearon las 3 pistas separadas");
        if (res.drums.existsAsFile()) std::cout << "     " << res.drums.getParentDirectory().getFullPathName() << "\n";
    }

    std::cout << (failures == 0 ? "\nTODO BIEN\n" : "\nHAY FALLAS\n");
    return failures;
}
