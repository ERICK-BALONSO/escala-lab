// Pruebas rápidas: genera melodías, revisa que estén en la escala, reproduce y exporta MIDI.
#include "../Source/PianoRoll.h"
#include "../Source/MelodyDetector.h"
#include "../Source/AiSeparator.h"
#include "../Source/MidiTranscriber.h"
#include "../Source/PluginProcessor.h"
#include "../Source/SongAnalyzer.h"
#include "../Source/SongLayers.h"
#include "../Source/LayerSplitter.h"
#include "../Source/MidiClipboard.h"
#include "../Source/FlScript.h"
#include <iostream>
#include <cstdio>
#include <set>

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    // Medir la tonalidad en muchas canciones: MONOBOY_KEY_TEST=lista (un archivo por linea). Escribe "archivo raiz menor seguridad bpm".
    if (auto* list = std::getenv ("MONOBOY_KEY_TEST"))
    {
        juce::StringArray files;
        juce::File (list).readLines (files);
        files.removeEmptyStrings();
        for (const auto& f : files)
        {
            std::atomic<float> prog { 0.0f };
            const auto a = SongAnalyzer::analyze (juce::File (f), prog, [] { return false; }, false);
            std::cout << f << " " << a.root << " " << (int) a.minor << " " << a.keyConfidence << " " << a.bpm << "\n";
        }
        return 0;
    }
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

    // Variedad: ritmos distintos, tandas que no se parecen y todo en la escala aunque se junten escalas
    {
        auto set = [&] (const char* id, float v) { p.setParamValue (id, v); };
        bool inside = true, ends = true, inRoll = true, ordered = true;
        float mostAlike = 0.0f;
        set ("density", 0.5f); set ("chords", 0.0f); set ("scale2", 0.0f);
        std::set<juce::String> whole; int made = 0;
        for (int st : { (int) Styles::Reggaeton, (int) Styles::Dancehall, (int) Styles::Afrobeat, (int) Styles::Trap })
        {
            set ("style", (float) st);
            std::set<juce::String> rhythms;
            for (int g = 0; g < 40; ++g)
            {
                p.generateVariations();
                std::vector<Pattern> batch;
                for (int v = 0; v < 8; ++v)
                {
                    p.selectVariation (v);
                    batch.push_back (p.getPattern());
                    juce::String rh, all;
                    for (auto& n : batch.back().notes) { if (n.start < 16) rh << (int) (n.start * 4) << ","; all << n.pitch << ":" << n.start << ","; }
                    rhythms.insert (rh); whole.insert (all); ++made;
                    for (int o = 0; o < v; ++o) mostAlike = juce::jmax (mostAlike, MelodyGenerator::similarity (batch[(size_t) o].notes, batch.back().notes));
                }
            }
            std::cout << "     " << Styles::names()[st] << ": " << rhythms.size() << " ritmos distintos en 320 melodias\n";
            check (rhythms.size() > 130, "muchos ritmos distintos por estilo");
        }
        std::cout << "     sin repetir: " << whole.size() << "/" << made << ", lo mas parecido en una tanda: " << mostAlike << "\n";
        check ((int) whole.size() == made && mostAlike < 0.75f, "ninguna melodia repetida y las 8 de cada tanda son distintas");

        const float before[] = { p.params.getRawParameterValue ("octave")->load() };
        using R = MelodyGenerator::Remix;
        auto look = [&]
        {
            const auto mask = p.getCombinedMask();
            for (int v = 0; v < 8; ++v)
            {
                p.selectVariation (v);
                const auto pat = p.getPattern();
                for (int l = 0; l < 4; ++l)
                    for (auto& n : pat.layer (l)) inside &= mask[(size_t) (n.pitch % 12)] && n.start >= 0.0 && n.length > 0.0 && n.start + n.length <= pat.lengthSteps + 0.001;
                for (size_t i = 0; i < pat.notes.size(); ++i)
                {
                    inRoll &= pat.notes[i].pitch >= 36 && pat.notes[i].pitch <= 96;
                    if (i > 0) ordered &= pat.notes[i].start > pat.notes[i - 1].start - 0.001;
                }
                ends &= ! pat.notes.empty() && pat.notes.back().pitch % 12 == p.getRoot();
            }
        };
        juce::Random tr (5);
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        int batches = 0;
        for (int k = 0; k < 500; ++k)
        {
            set ("root", (float) tr.nextInt (12)); set ("scale1", (float) tr.nextInt (15)); set ("scale2", (float) tr.nextInt (16));
            set ("style", (float) tr.nextInt (Styles::numStyles + 1)); set ("bars", (float) tr.nextInt (4)); set ("octave", (float) (2 + tr.nextInt (5)));
            set ("density", tr.nextFloat()); set ("jumps", tr.nextFloat()); set ("chords", (float) (k % 2));
            p.generateVariations(); look();
            p.selectVariation (tr.nextInt (8));
            p.remixSelected (k % 3 == 0 ? R::Variar : (k % 3 == 1 ? R::Ritmo : R::Notas)); look();
            batches += 2;
        }
        std::cout << "     " << (juce::Time::getMillisecondCounterHiRes() - t0) / batches << " ms por tanda de 8\n";
        check (inside, "generar y variar: todas las capas en la escala (tambien con 2 escalas) y dentro del patron");
        check (ends, "generar y variar: siempre termina en la tonica");
        check (inRoll && ordered, "generar y variar: cabe en el piano roll y va en orden");

        // Variar, otro ritmo, otras notas y regresar
        set ("root", 9.0f); set ("scale1", 1.0f); set ("scale2", 0.0f); set ("bars", 2.0f); set ("octave", before[0]);
        set ("density", 0.5f); set ("jumps", 0.3f); set ("chords", 0.0f); set ("style", (float) Styles::Reggaeton);
        p.generateVariations();
        p.selectVariation (3);
        const auto src = p.getPattern();
        auto same = [] (const Pattern& a, const Pattern& b) { return MelodyGenerator::similarity (a.notes, b.notes) > 0.999f && a.notes.size() == b.notes.size(); };
        p.remixSelected (R::Notas);
        bool rhythmKept = true, allNew = true;
        for (int v = 1; v < 8; ++v)
        {
            p.selectVariation (v);
            const auto q = p.getPattern();
            rhythmKept &= q.notes.size() == src.notes.size();
            for (size_t i = 0; rhythmKept && i < q.notes.size(); ++i) rhythmKept &= std::abs (q.notes[i].start - src.notes[i].start) < 0.001;
            allNew &= ! same (q, src);
        }
        check (rhythmKept && allNew, "'Otras notas' deja el ritmo y cambia la melodia");
        p.selectVariation (0);
        check (same (p.getPattern(), src), "la original queda en la 1");
        p.goBack();
        check (p.getSelectedVariation() == 3 && same (p.getPattern(), src) && p.canGoForward(), "regresar trae las 8 de antes y la que estabas viendo");
        auto edited = src; edited.notes.front().pitch += 12;
        p.setPattern (edited);
        p.remixSelected (R::Variar);
        allNew = true;
        for (int v = 1; v < 8; ++v) { p.selectVariation (v); allNew &= ! same (p.getPattern(), edited); }
        check (allNew && ! p.canGoForward(), "'Variar esta' hace 7 distintas");
        p.goBack();
        check (p.getPattern().notes.front().pitch == edited.notes.front().pitch, "regresar conserva lo que editaste a mano");
        p.remixSelected (R::Ritmo);
        allNew = true;
        for (int v = 1; v < 8; ++v)
        {
            p.selectVariation (v);
            const auto q = p.getPattern();
            bool sameRhythm = q.notes.size() == src.notes.size();
            for (size_t i = 0; sameRhythm && i < q.notes.size(); ++i) sameRhythm &= std::abs (q.notes[i].start - src.notes[i].start) < 0.001;
            allNew &= ! sameRhythm;
        }
        check (allNew, "'Otro ritmo' cambia el ritmo");
        for (int k = 0; k < 60; ++k) p.generateVariations();
        int backs = 0; while (p.canGoBack()) { p.goBack(); ++backs; }
        check (backs == 39, "el historial guarda 40 tandas");
        // proyecto guardado: se puede variar sin perder los acordes
        set ("chords", 1.0f); p.generateVariations();
        juce::MemoryBlock st; p.getStateInformation (st);
        EscalaLabProcessor q; q.setStateInformation (st.getData(), (int) st.getSize());
        const auto chordsBefore = q.getPattern().chords.size();
        q.remixSelected (R::Variar);
        check (q.canGoBack() && chordsBefore > 0 && q.getPattern().chords.size() == chordsBefore, "variar un proyecto guardado conserva sus acordes");
        set ("chords", 0.0f); set ("root", 0.0f);
    }

    // Captura de pantalla (opcional): MONOBOY_SHOT=archivo.png|ancho|alto
    if (auto* shot = std::getenv ("MONOBOY_SHOT"))
    {
        const auto a = juce::StringArray::fromTokens (shot, "|", "");
        EscalaLabProcessor q; q.splashShown = true;
        q.loadPreset (q.getPresetNames()[0]);
        q.setParamValue ("bars", 2.0f);
        q.generateVariations();
        if (a[3].isNotEmpty()) q.remixSelected (MelodyGenerator::Remix::Variar);
        std::unique_ptr<juce::AudioProcessorEditor> ed (q.createEditor());
        ed->setSize (a[1].getIntValue(), a[2].getIntValue());
        ed->setVisible (true);
        if (a[4].isNotEmpty())   // con una parte marcada, notas seleccionadas y sonando
            juce::Timer::callAfterDelay (200, [&]
            {
                q.setLoop (16.0, 40.0);
                ed->keyPressed (juce::KeyPress ('a', juce::ModifierKeys::commandModifier, 0));
                ed->keyPressed (juce::KeyPress (juce::KeyPress::spaceKey));
                q.setRateAndBufferSizeDetails (44100.0, 512);
                q.prepareToPlay (44100.0, 512);
                juce::AudioBuffer<float> sound (2, 512);
                for (int i = 0; i < 60; ++i) { juce::MidiBuffer mb; q.processBlock (sound, mb); }
            });
        juce::Timer::callAfterDelay (500, [] { juce::MessageManager::getInstance()->stopDispatchLoop(); });
        juce::MessageManager::getInstance()->runDispatchLoop();
        const auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
        juce::File out (a[0]); out.deleteFile();
        juce::FileOutputStream os (out); juce::PNGImageFormat().writeImageToStream (img, os);
        return 0;
    }

    // Editar en el piano roll: con el mouse y con los botones
    {
        EscalaLabProcessor q;
        Pattern base;
        base.lengthSteps = 64;
        base.notes = { { 60, 0, 2, 100 }, { 64, 8, 2, 100 }, { 67, 16, 4, 100 } };
        base.bass = { { 40, 0, 4, 100 } };
        q.setPattern (base);
        PianoRoll roll (q);
        roll.setSize (PianoRoll::keyWidth + 640, roll.getTotalHeight());   // 10 pixeles por paso
        roll.refreshFromProcessor();
        const auto left = juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier);
        auto at = [&] (double step, int pitch) { return juce::Point<float> (roll.xForStep (step), roll.yForPitch (pitch) + 8.0f); };
        auto ev = [&] (juce::Point<float> pos, juce::Point<float> down, juce::ModifierKeys m, int clicks, juce::Component& c)
        {
            const auto t = juce::Time::getCurrentTime();
            return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), pos, m, 1.0f, 0, 0, 0, 0, &c, &c, t, down, t, clicks, pos != down);
        };
        auto gesture = [&] (juce::Component& c, juce::Point<float> a, juce::Point<float> b, juce::ModifierKeys m, int clicks = 1)
        {
            c.mouseDown (ev (a, a, m, clicks, c));
            if (a != b) c.mouseDrag (ev (b, a, m, clicks, c));
            c.mouseUp (ev (b, a, m, clicks, c));
        };
        auto note = [&] (int i) { return q.getPattern().notes[(size_t) i]; };

        gesture (roll, at (1, 60), at (4, 62), left);
        check (note (0).start == 3 && note (0).pitch == 62 && note (1).start == 8, "piano roll: mover una sola nota");
        gesture (roll, at (4.9, 62), at (7.9, 62), left);
        check (note (0).length == 5 && note (0).start == 3, "piano roll: alargar desde la orilla derecha");
        gesture (roll, at (7.9, 62), at (4.9, 62), left);
        check (note (0).length == 2, "piano roll: acortar desde la orilla derecha");
        gesture (roll, at (16.2, 67), at (18.2, 67), left);
        check (note (2).start == 18 && note (2).length == 2, "piano roll: acortar desde la orilla izquierda");
        roll.undo(); roll.undo(); roll.undo(); roll.undo();
        check (note (0).start == 0 && note (0).pitch == 60 && note (0).length == 2 && note (2).start == 16 && ! roll.canUndo(), "piano roll: deshacer todo");

        roll.deselect();
        gesture (roll, at (12, 70), at (6, 62), left);
        check (roll.getNumSelected() == 1, "piano roll: el cuadro elige solo las notas que toca");
        gesture (roll, at (20, 70), at (6, 62), left);
        check (roll.getNumSelected() == 2, "piano roll: el cuadro elige varias");
        gesture (roll, at (9, 64), at (11, 65), left);
        check (note (0).start == 0 && note (1).start == 10 && note (1).pitch == 65 && note (2).start == 18 && note (2).pitch == 68, "piano roll: mover varias juntas");
        gesture (roll, at (11.9, 65), at (13.9, 65), left);
        check (note (0).length == 2 && note (1).length == 4 && note (2).length == 6, "piano roll: alargar varias juntas");

        roll.selectAll();
        check (roll.getNumSelected() == 4, "piano roll: seleccionar todas, con el bajo");
        roll.nudge (-5, 0);
        check (note (1).start == 10, "piano roll: en la orilla el grupo se detiene sin deformarse");
        roll.nudge (1000, 0);
        check (note (2).start + note (2).length == 64 && note (0).start == 40 && q.getPattern().bass[0].start == 40, "piano roll: todas juntas hasta el final");
        q.setLayerOn (2, false); roll.layersChanged();
        check (roll.getNumSelected() == 3, "piano roll: apagar una capa la quita de la seleccion");
        q.setLayerOn (2, true);
        roll.changeLength (-1);
        check (note (1).length == 3, "piano roll: boton mas cortas");
        roll.deleteSelected();
        check (q.getPattern().notes.empty() && q.getPattern().bass.size() == 1, "piano roll: borrar la seleccion");
        roll.undo();
        check (q.getPattern().notes.size() == 3, "piano roll: deshacer el borrado");

        gesture (roll, at (5.5, 72), at (5.5, 72), left);
        check (q.getPattern().notes.size() == 4 && note (3).start == 5 && note (3).pitch == 72, "piano roll: un clic pone una nota");
        gesture (roll, at (5.5, 72), at (5.5, 72), left, 2);
        check (q.getPattern().notes.size() == 4, "piano roll: el doble clic no borra la nota recien puesta");
        gesture (roll, at (5.5, 72), at (5.5, 72), juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier));
        check (q.getPattern().notes.size() == 3, "piano roll: clic derecho borra");

        // La nota nueva copia el tamaño de la última tocada
        {
            q.setPattern (base); roll.refreshFromProcessor();
            gesture (roll, at (17, 67), at (17, 67), left);             // tocar la nota de 4 pasos
            gesture (roll, at (30.5, 70), at (30.5, 70), left);         // y poner otra, con un solo clic
            check (q.getPattern().notes.size() == 4 && note (3).start == 30 && note (3).length == 4, "piano roll: la nota nueva sale del tamano de la ultima tocada");
            gesture (roll, at (33.9, 70), at (36.9, 70), left);
            gesture (roll, at (40.5, 70), at (40.5, 70), left);
            check (note (4).length == 7, "piano roll: tambien si la acabas de alargar");
        }
        // Copiar y pegar
        {
            q.setPattern (base); roll.refreshFromProcessor();
            gesture (roll, at (12, 70), at (0.5, 59), left);
            check (roll.getNumSelected() == 2, "copiar: dos notas elegidas");
            roll.copySelected();
            roll.paste();
            check (q.getPattern().notes.size() == 5 && note (3).start == 12 && note (4).start == 20 && note (4).pitch == 64 && roll.getNumSelected() == 2, "pegar: caen a ritmo despues de lo copiado y quedan seleccionadas");
            gesture (roll, at (13, 60), at (15, 62), left);
            gesture (roll, at (15, 62), at (16, 62), left);
            check (note (3).start == 15 && note (4).start == 23 && note (4).pitch == 66 && note (0).start == 0 && roll.getNumSelected() == 2, "pegar: se mueven juntas las veces que quieras");
            gesture (roll, at (50, 80), at (50, 80), left);
            check (roll.getNumSelected() == 0 && q.getPattern().notes.size() == 5, "un clic en vacio suelta la seleccion y no agrega nada");
            q.setPattern (base); roll.refreshFromProcessor();
            roll.selectAll(); roll.nudge (100, 0); roll.copySelected(); roll.paste();
            check (q.getPattern().lengthSteps == 96 && q.getPattern().bass.size() == 2, "pegar al final alarga la melodia");
            roll.undo();
            check (q.getPattern().lengthSteps == 64 && q.getPattern().bass.size() == 1, "deshacer el pegado regresa el largo");
        }

        // Barra de inicio a fin
        LoopRuler ruler (q, roll);
        ruler.setSize (roll.getWidth(), 42);
        double a, b;
        check (! q.getLoop (64, a, b) && a == 0 && b == 64, "barra de repetir: al inicio repite toda");
        gesture (ruler, { roll.xForStep (64) - 2, 10 }, { roll.xForStep (32) - 2, 10 }, left);
        gesture (ruler, { roll.xForStep (0) + 2, 10 }, { roll.xForStep (16) + 2, 10 }, left);
        check (q.getLoop (64, a, b) && a == 16 && b == 32, "barra de repetir: se jalan las dos orillas");

        q.setPattern (base);
        q.setRateAndBufferSizeDetails (44100.0, 512);
        q.prepareToPlay (44100.0, 512);
        q.setParamValue ("followHost", 0.0f);
        q.setParamValue ("bpm", 120.0f);
        juce::AudioBuffer<float> sound (2, 512);
        std::set<int> heard;
        int on = 0, off = 0;
        double lo = 1e9, hi = -1;
        auto run = [&] (int blocks)
        {
            for (int i = 0; i < blocks; ++i)
            {
                juce::MidiBuffer mb;
                q.processBlock (sound, mb);
                for (auto meta : mb) { const auto m = meta.getMessage(); if (m.isNoteOn()) { ++on; heard.insert (m.getNoteNumber()); } off += m.isNoteOff(); }
                if (q.isPreviewing()) { lo = juce::jmin (lo, q.getPlayheadSteps()); hi = juce::jmax (hi, q.getPlayheadSteps()); }
            }
        };
        q.stopPreview();
        q.setPreviewing (true);
        run (43 * 8 * 2);   // 8 s: 4 vueltas de 2 s
        std::cout << "     vueltas: " << on << ", notas distintas: " << heard.size() << ", de " << lo << " a " << hi << "\n";
        check (heard == std::set<int> { 67 } && on >= 4 && on <= 5 && lo >= 16 && hi < 32, "repetir solo una parte: suena solo lo marcado, en vuelta");
        // pausar y volver a dar Play empieza otra vez en lo marcado
        run (30); q.setPreviewing (false); run (2); q.setPreviewing (true); run (1);
        check (q.getPlayheadSteps() == 16, "pausa y Play regresa al principio de lo marcado");
        // línea de tiempo: un clic dentro cambia de dónde empieza; un clic fuera quita la parte marcada
        auto clickTime = [&] (double step) { gesture (ruler, { roll.xForStep (step), 30 }, { roll.xForStep (step), 30 }, left); };
        clickTime (24.3); run (1);
        check (q.getPlayheadSteps() == 24 && q.getLoop (64, a, b), "linea de tiempo: brinca a donde das clic");
        run (20); q.setPreviewing (false); run (1); q.setPreviewing (true); run (1);
        check (q.getPlayheadSteps() == 24, "linea de tiempo: Play vuelve a ese lugar");
        clickTime (48); run (1);
        check (q.getPlayheadSteps() == 48 && ! q.getLoop (64, a, b), "linea de tiempo: clic fuera de la parte marcada");
        gesture (ruler, { roll.xForStep (16), 30 }, { roll.xForStep (32), 30 }, left);
        check (q.getLoop (64, a, b) && a == 16 && b == 32 && q.getStartStep (64) == 16, "linea de tiempo: arrastrar marca la parte que se repite");
        // editar mientras suena no deja notas pegadas
        for (int i = 0; i < 40; ++i) { roll.refreshFromProcessor(); roll.selectAll(); roll.nudge (i % 2 ? -3 : 3, i % 2 ? -1 : 1); run (7); if (i == 20) q.setLoop (0, 4); }
        q.setPreviewing (false);
        run (2);
        std::cout << "     prendidas " << on << ", apagadas " << off << "\n";
        check (on > 8 && on == off, "editar mientras suena no deja notas pegadas");
        juce::MemoryBlock saved;
        q.getStateInformation (saved);
        EscalaLabProcessor q2;
        q2.setStateInformation (saved.getData(), (int) saved.getSize());
        check (q2.getLoop (64, a, b) && a == 0 && b == 4, "la parte marcada se guarda con el proyecto");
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
        check (mf.getNumTracks() == 4, "el MIDI trae 4 pistas (melodia, acordes, bajo, arpegio)");
        {
            auto f3 = p.exportMidiToTempFile (3);
            juce::MidiFile mf3; { juce::FileInputStream in (f3); mf3.readFrom (in); }
            check (mf3.getNumTracks() == 1 && f3.getFileName().contains ("_bajo"), "se puede exportar solo el bajo");
        }
        // capas: bajo y arpegio en todos los estilos, en la escala, y el bajo abajo
        {
            bool layersOk = true, bassLow = true; juce::String dembow;
            for (int st = 0; st < Styles::numStyles; ++st)
            {
                p.params.getParameter ("style")->setValueNotifyingHost (p.params.getParameter ("style")->convertTo0to1 ((float) st));
                p.generateVariations();
                const auto pat = p.getPattern();
                const auto mask = p.getCombinedMask();
                layersOk &= ! pat.bass.empty() && ! pat.arp.empty();
                for (int l = 2; l < 4; ++l) for (auto& n : pat.layer (l)) layersOk &= mask[(size_t) (n.pitch % 12)] && n.start + n.length <= pat.lengthSteps + 0.001;
                for (auto& n : pat.bass) bassLow &= n.pitch >= 36 && n.pitch < 62;
                if (st == Styles::Dembow) dembow = pat.description;
            }
            std::cout << "     " << dembow << "\n";
            check (layersOk, "todos los estilos traen bajo y arpegio en la escala");
            check (bassLow, "el bajo va abajo (y se ve en el piano roll)");
            check (Styles::names().contains ("Dembow") && Styles::names().contains ("Hip Hop / Rap")
                   && Styles::names().contains ("Funk brasileno") && Styles::names()[Styles::sorpresa] == "Sorpresa (mezcla)", "estilos nuevos en la lista");
        }
        // apagar una capa: no suena ni sale por MIDI; las demás siguen
        {
            auto countCh = [&] (int ch)
            {
                int c = 0;
                p.setPreviewing (false);
                { juce::AudioBuffer<float> b (2, 512); for (int k = 0; k < 3; ++k) { juce::MidiBuffer mb; p.processBlock (b, mb); } }
                p.setPreviewing (true);
                juce::AudioBuffer<float> b (2, 512);
                for (int k = 0; k < 400; ++k)
                {
                    juce::MidiBuffer mb; p.processBlock (b, mb);
                    for (const auto m : mb) if (m.getMessage().isNoteOn() && m.getMessage().getChannel() == ch) ++c;
                }
                p.setPreviewing (false);
                return c;
            };
            p.generateVariations();
            const int bassOn = countCh (3);
            p.setLayerOn (2, false);
            const int bassOff = countCh (3), melWhileBassOff = countCh (1);
            p.setLayerOn (2, true);
            std::cout << "     notas del bajo: prendido " << bassOn << ", apagado " << bassOff << ", melodia " << melWhileBassOff << "\n";
            check (bassOn > 0 && bassOff == 0 && melWhileBassOff > 0, "apagar el bajo lo calla (y la melodia sigue)");
        }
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
        for (int snd = 0; snd < Sounds::numSounds; ++snd)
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
        check (allOk, "todos los sonidos suenan bien (sin saturar ni quedarse mudos)");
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
        for (int snd = 0; snd < Sounds::numSounds; ++snd)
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

    // Canción a capas: una canción sintética con voz, bajo y acordes conocidos (La menor, 120 BPM)
    {
        const double sr = 44100.0, bpm = 120.0, barSec = 2.0;
        const int bars = 8, n = (int) (bars * barSec * sr);
        const int prog[4][3] = { { 57, 60, 64 }, { 53, 57, 60 }, { 48, 52, 55 }, { 55, 59, 62 } }; // Am F C G
        const int bassRoot[4] = { 45, 41, 48, 43 };
        const int mel[8] = { 69, 72, 71, 69, 67, 64, 67, 69 };   // una nota por medio compás... cada 1 s
        juce::AudioBuffer<float> voc (1, n), bas (1, n), oth (1, n);
        auto hz = [] (double m) { return 440.0 * std::pow (2.0, (m - 69.0) / 12.0); };
        double pv = 0, pb = 0, po[3] = {};
        for (int i = 0; i < n; ++i)
        {
            const double t = i / sr;
            const int bar = (int) (t / barSec), c = bar % 4;
            const double inNote = std::fmod (t, 1.0);
            const float env = (float) juce::jmin (1.0, inNote / 0.02) * (inNote < 0.85 ? 1.0f : 0.0f);
            const int m = mel[(int) t % 8];
            pv += hz (m) / sr;  voc.setSample (0, i, 0.4f * env * (float) (std::sin (2 * juce::MathConstants<double>::pi * pv) + 0.3 * std::sin (4 * juce::MathConstants<double>::pi * pv)));
            const double inBeat = std::fmod (t, 0.5);
            pb += hz (bassRoot[c]) / sr; bas.setSample (0, i, 0.5f * (float) juce::jmin (1.0, inBeat / 0.01) * (float) std::exp (-inBeat * 3.0) * (float) std::sin (2 * juce::MathConstants<double>::pi * pb));
            float o = 0;
            for (int k = 0; k < 3; ++k) { po[k] += hz (prog[c][k]) / sr; o += (float) (std::sin (2 * juce::MathConstants<double>::pi * po[k]) + 0.4 * std::sin (4 * juce::MathConstants<double>::pi * po[k])); }
            oth.setSample (0, i, 0.15f * o);
        }
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("MonoBoyCapas");
        dir.createDirectory();
        auto write = [&] (const juce::AudioBuffer<float>& b, const juce::String& name)
        {
            auto f = dir.getChildFile (name); f.deleteFile();
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (f), sr, 1, 16, {}, 0));
            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
            return f;
        };
        SongAnalysis a;
        a.ok = true; a.stemsReady = true; a.aiStems = true; a.songName = "prueba";
        a.bpm = bpm; a.firstBeatSeconds = 0.0; a.root = 9; a.minor = true; a.lengthSeconds = bars * barSec;
        a.vocals = write (voc, "voz.wav"); a.bass = write (bas, "bajo.wav"); a.melodic = write (oth, "otros.wav");
        LayerOptions opt; opt.startBar = 0; opt.bars = 4;
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const auto r = SongLayers::transcribe (a, opt);
        const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
        std::cout << "     " << r.summary << "  (" << ms << " ms)\n";
        check (r.ok && r.pattern.chordNames == "Am - F - C - G", "cancion a capas: encuentra los acordes Am - F - C - G");
        bool bassOk = ! r.pattern.bass.empty();
        for (auto& nn : r.pattern.bass) bassOk &= nn.pitch % 12 == bassRoot[juce::jlimit (0, 3, (int) nn.start / 16)] % 12;
        check (bassOk, "cancion a capas: el bajo toca la raiz de cada acorde");
        int melOk = 0;
        for (int k = 0; k < 8; ++k)
            for (auto& nn : r.pattern.notes) if (std::abs (nn.start - k * 8) < 1.01 && nn.pitch == mel[k]) { ++melOk; break; }
        check (melOk >= 7, "cancion a capas: la melodia de la voz sale en su lugar");
        check (r.pattern.lengthSteps == 64, "cancion a capas: 4 compases");
        check (ms < 5000, "cancion a capas: rapido (menos de 5 s)");
        auto auto8 = opt; auto8.startBar = -1;
        check (SongLayers::transcribe (a, auto8).ok, "cancion a capas: parte automatica funciona");
        // en el plugin
        p.setPattern (r.pattern);
        check (p.getPattern().bass.size() == r.pattern.bass.size() && p.getPlaybackPattern().chords.size() == r.pattern.chords.size(), "las capas de la cancion quedan en el plugin");
        juce::MemoryBlock mb; p.getStateInformation (mb);
        EscalaLabProcessor p2; p2.setStateInformation (mb.getData(), (int) mb.getSize());
        check (p2.getPattern().bass.size() == r.pattern.bass.size() && p2.getPattern().arp.size() == r.pattern.arp.size(), "las capas se guardan con el proyecto");
    }

    // MIDI de toda la canción: leer lo que escribe el programa y guardarlo como MIDI
    {
        const auto r = MidiTranscriber::parse ("T 33 0 electric bass\nT 0 1 drums\nN 0 1.0 1.5 40 90\nN 1 1.0 1.1 36 120\nN 7 1 2 40 90\nN 0 2 2 40 90\nOK\n");
        check (r.ok && r.tracks.size() == 2 && r.tracks[0].name == "electric bass" && r.notes.size() == 2, "MIDI completo: lee instrumentos y notas, y descarta las que no sirven");
        check (! MidiTranscriber::parse ("T 0 0 piano\nN 0 0 1 60 90\n").ok, "MIDI completo: avisa si el programa no termino");
        check (MidiTranscriber::parse ("ERROR sin memoria\n").error == "sin memoria", "MIDI completo: pasa el mensaje de error");

        const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("monoboy_completo.mid");
        // a 120 BPM un compás dura 2 s; el primer tiempo 1 está en 1.0 s, así que debe caer en el compás 2
        check (MidiTranscriber::writeMidiFile (r, 120.0, 1.0, f), "MIDI completo: se guarda");
        juce::MidiFile mf; juce::FileInputStream in (f);
        check (mf.readFrom (in) && mf.getNumTracks() == 3, "MIDI completo: una pista por instrumento");
        bool bassOk = false, drumOk = false;
        for (int t = 0; t < mf.getNumTracks(); ++t)
            for (auto* ev : *mf.getTrack (t))
                if (ev->message.isNoteOn())
                {
                    if (ev->message.getNoteNumber() == 40) bassOk = ev->message.getTimeStamp() == 3840.0 && ev->message.getChannel() == 1;
                    if (ev->message.getNoteNumber() == 36) drumOk = ev->message.getTimeStamp() == 3840.0 && ev->message.getChannel() == 10;
                }
        check (bassOk && drumOk, "MIDI completo: las notas caen en su compas y la bateria va en el canal 10");
        f.deleteFile();
    }

   #if ! JUCE_WINDOWS
    // MIDI de toda la canción: abrir el programa, ver el progreso y poder detenerlo (con un programa de mentira)
    {
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("MonoBoy IA prueba");
        dir.deleteRecursively();
        dir.createDirectory();
        dir.getChildFile ("dettato-f16.gguf").create();
        const auto program = dir.getChildFile ("monoboy_midi");
        auto script = [&] (const juce::String& body) { program.replaceWithText ("#!/bin/sh\n" + body, false, false, "\n"); program.setExecutePermission (true); };

        const auto song = dir.getChildFile ("cancion.wav");
        {
            juce::AudioBuffer<float> b (2, 44100); b.clear();
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (song), 44100.0, 2, 16, {}, 0));
            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        }
        const auto before = juce::SystemStats::getEnvironmentVariable ("MONOBOY_IA_DIR", {});
        setenv ("MONOBOY_IA_DIR", dir.getFullPathName().toRawUTF8(), 1);

        // revisa que reciba 1 s de audio mono (44100 x 4 bytes) y la frecuencia
        script ("echo 0.5 > \"$4.progreso\"; sleep 0.6\n[ $(wc -c < \"$2\") = 176400 ] && [ \"${3%.*}\" = 44100 ] && printf 'T 0 0 piano\\nN 0 0.1 0.5 60 90\\nOK\\n' > \"$4\"\n");
        float seen = 0.0f;
        const auto r = MidiTranscriber::transcribe (song, [&] (float v) { seen = juce::jmax (seen, v); }, {});
        check (r.ok && r.notes.size() == 1 && std::abs (seen - 0.5f) < 0.01f, "MIDI completo: abre el programa, muestra el progreso y recibe las notas");

        script ("exit 1\n");
        check (MidiTranscriber::transcribe (song, {}, {}).error.isNotEmpty(), "MIDI completo: avisa si el programa falla");

        script ("exec sleep 20\n");
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const auto c = MidiTranscriber::transcribe (song, {}, [t0] { return juce::Time::getMillisecondCounterHiRes() - t0 > 500.0; });
        check (! c.ok && juce::Time::getMillisecondCounterHiRes() - t0 < 5000.0, "MIDI completo: se puede detener");

        if (before.isEmpty()) unsetenv ("MONOBOY_IA_DIR"); else setenv ("MONOBOY_IA_DIR", before.toRawUTF8(), 1);
        dir.deleteRecursively();
    }
   #endif

    // Separar melodía, acordes, bajo y arpegio
    {
        MidiTranscriber::Result r;
        r.ok = true;
        r.tracks = { { "Piano", 0, false }, { "Bajo", 38, false }, { "Lead", 80, false }, { "Guitarra", 27, false }, { "Bateria", 0, true } };
        const double st = 15.0 / 100.0;
        auto add = [&] (int t, double s, double l, int pitch) { r.notes.push_back ({ t, s * st + 0.01, (s + l) * st, pitch, 90 }); };
        for (int b = 0; b < 4; ++b)
        {
            for (int q : { 57, 60, 64 }) add (0, b * 16, 8, q);
            add (1, b * 16, 6, 33); add (1, b * 16 + 8, 4, 40);
            for (auto [s, l, q] : { std::array<int, 3> { 0, 3, 76 }, { 3, 5, 74 }, { 10, 4, 72 } }) add (2, b * 16 + s, l, q);
            const int arp[] = { 57, 60, 64, 69 };
            for (int s = 0; s < 16; s += 2) add (3, b * 16 + s, 2, arp[(s / 2) % 4]);
            add (4, b * 16, 1, 36);
        }
        SplitOptions so; so.bpm = 100.0; so.bars = 4;
        const auto p = LayerSplitter::split (r, so);
        check (p.chords.size() == 12 && p.bass.size() == 8 && p.notes.size() == 12 && p.arp.size() == 32, "capas: separa melodia, acordes, bajo y arpegio");
        check (p.notes[1].pitch == 74 && p.notes[1].start == 3.0 && p.notes[1].length == 5.0, "capas: las notas quedan en su lugar");
        so.melodyIsApart = true;
        check (LayerSplitter::split (r, so).notes.empty(), "capas: con voz aparte no inventa otra melodia");

        // un piano solo que hace todo: bajo con la izquierda, acorde y melodía encima
        MidiTranscriber::Result solo;
        solo.ok = true; solo.tracks = { { "Piano", 0, false } };
        for (int b = 0; b < 2; ++b)
            for (int q : { 45, 57, 60, 64, 76 }) solo.notes.push_back ({ 0, b * 16 * st, (b * 16 + 8) * st, q, 90 });
        so.melodyIsApart = false; so.bars = 2;
        const auto one = LayerSplitter::split (solo, so);
        check (one.bass.size() == 2 && one.chords.size() == 6 && one.notes.size() == 2 && one.notes[0].pitch == 76, "capas: un piano solo tambien se separa");

        // ida y vuelta por un archivo .mid
        const auto f = juce::File::createTempFile (".mid");
        MidiTranscriber::writeMidiFile (r, 100.0, 0.0, f);
        double bpm = 0;
        const auto back = LayerSplitter::readMidiFile (f, bpm);
        f.deleteFile();
        so.bars = 4;
        const auto q = LayerSplitter::split (back, so);
        check (back.ok && std::abs (bpm - 100.0) < 0.01 && q.notes.size() == 12 && q.arp.size() == 32 && q.bass.size() == 8, "capas: abre un archivo MIDI");
        const auto junk = juce::File::createTempFile (".mid");
        junk.replaceWithText ("no soy un midi");
        check (! LayerSplitter::readMidiFile (junk, bpm).ok, "capas: un MIDI danado da un error claro");
        junk.deleteFile();
    }

    // Copiar para FL
    {
        Pattern p; p.lengthSteps = 16;
        p.notes = { { 60, 0, 8, 100 }, { 64, 8, 4, 90 } };
        p.chords = { { 60, 0, 4, 80 }, { 67, 0, 4, 80 } };
        const auto bytes = MelodyGenerator::midiForClipboard (p, 100.0);
        auto notesIn = [] (const juce::MemoryBlock& b, int& tracks)
        {
            juce::MidiFile mf; juce::MemoryInputStream in (b, false);
            int n = 0; tracks = 0;
            if (! mf.readFrom (in)) return -1;
            tracks = mf.getNumTracks();
            for (int t = 0; t < tracks; ++t) for (auto* e : *mf.getTrack (t)) if (e->message.isNoteOn()) ++n;
            return n;
        };
        int tracks = 0;
        check (notesIn (bytes, tracks) == 3 && tracks == 1, "copiar para FL: una sola pista, sin notas encimadas");
        check (notesIn (MelodyGenerator::midiForClipboard (p, 100.0, 2), tracks) == 2, "copiar para FL: solo una capa");
        check (MelodyGenerator::midiForClipboard (Pattern(), 100.0).isEmpty(), "copiar para FL: sin notas no copia nada");
        bool exact = true;
        for (int extra = 0; extra < 40; ++extra)
        {
            auto q = p;
            for (int i = 0; i < extra; ++i) q.notes.push_back ({ 40 + i, i * 0.37, 0.3, 90 });
            const auto b = MelodyGenerator::midiForClipboard (q, 100.0);
            exact = exact && b.getSize() % 16 == 0 && notesIn (b, tracks) == 3 + extra;
        }
        check (exact, "copiar para FL: el tamano no deja bytes de sobra");
        if (MidiClipboard::isSupported())
            check (MidiClipboard::copy (bytes) && notesIn (MidiClipboard::read(), tracks) == 3, "copiar para FL: llega al portapapeles de Windows");
    }

    // Script del piano roll de FL
    {
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (juce::String::fromUTF8 ("MonoBoy script Jos\xc3\xa9"));
        dir.deleteRecursively();
        Pattern p; p.lengthSteps = 16;
        p.notes = { { 72, 0, 8, 127 } };
        p.bass = { { 36, 4, 2, 90 }, { 38, 8, 1.5, 90 } };
        check (FlScript::install ({ dir }) && ! FlScript::send (Pattern(), 0, { dir }), "script para FL: queda instalado, y sin notas no manda nada");
        check (FlScript::send (p, 3, { dir }), "script para FL: guarda las notas");
        dir.getChildFile ("probar.py").replaceWithText (R"PY(import sys, types, runpy
puestas = []
class Note: pass
class Dialog:
    def __init__(s, t, d): s.v = {}
    def addInputCombo(s, n, l, i): s.v[n] = i
    def addInputCheckbox(s, n, v): s.v[n] = v
    def getInputValue(s, n): return s.v[n]
m = types.ModuleType("flpianoroll")
m.Note = Note; m.ScriptDialog = Dialog
m.score = types.SimpleNamespace(PPQ=96, addNote=puestas.append, clearNotes=lambda a: puestas.clear())
sys.modules["flpianoroll"] = m
def corre(cambios):
    puestas.clear()
    g = runpy.run_path(sys.argv[1])
    f = g["createDialog"](); f.v.update(cambios); g["apply"](f)
    return [(n.number, n.time, n.length, n.color) for n in puestas]
assert corre({}) == [(36, 96, 48, 6), (38, 192, 36, 6)], puestas
assert len(corre({"Que pegar": 0})) == 3
import os
os.remove(sys.argv[2])                  # sin el archivo de notas usa las guardadas
assert len(corre({"Que pegar": 0})) == 3
print("BIEN")
)PY");
        juce::ChildProcess py;
        if (py.start (juce::StringArray { "python3", dir.getChildFile ("probar.py").getFullPathName(), dir.getChildFile ("MonoBoy-Lab.pyscript").getFullPathName(),
                                          dir.getChildFile ("MonoBoy-Lab-notas.txt").getFullPathName() }))
        {
            const auto out = py.readAllProcessOutput();
            if (! out.contains ("BIEN")) std::cout << out << "\n";
            check (out.contains ("BIEN"), "script para FL: pega la capa elegida con su tiempo y color");
        }
        dir.deleteRecursively();
    }

    // Play, detener y escuchar notas detectadas
    {
        EscalaLabProcessor pr;
        pr.setParamValue ("followHost", 0.0f);
        pr.setParamValue ("bpm", 120.0f);
        pr.setPlayConfigDetails (0, 2, 44100, 512);
        pr.prepareToPlay (44100, 512);
        Pattern p; p.lengthSteps = 16; p.notes = { { 60, 0, 1, 100 } };
        pr.setPattern (p);
        juce::AudioBuffer<float> buf (2, 512);
        juce::MidiBuffer midi;
        auto firstNote = [&] (int blocks)
        {
            int found = -1;
            for (int i = 0; i < blocks; ++i)
            {
                midi.clear(); buf.clear();
                pr.processBlock (buf, midi);
                for (const auto m : midi) if (found < 0 && m.getMessage().isNoteOn()) found = m.getMessage().getNoteNumber();
            }
            return found;
        };
        pr.setPreviewing (true);
        firstNote (60);                      // se queda a medio compás
        pr.stopPreview();
        firstNote (1);
        check (! pr.isPreviewing() && pr.getPlayheadSteps() < 0.0, "detener: se calla y quita la linea");
        pr.setPreviewing (true);
        check (firstNote (4) == 60, "detener: Play vuelve a empezar desde el inicio");
        Pattern heard = p; heard.notes[0].pitch = 72;
        pr.stopPreview();
        pr.setAudition (&heard);
        pr.setPreviewing (true);
        check (firstNote (4) == 72 && pr.getPattern().notes[0].pitch == 60, "escuchar notas detectadas sin tocar la melodia");
        pr.stopPreview(); pr.setAudition (nullptr); pr.setPreviewing (true);
        check (firstNote (4) == 60, "al terminar vuelve la melodia");
    }

    // MIDI de una canción real con el motor de verdad (opcional): MONOBOY_MIDI_TEST="cancion|bpm|primer tiempo|salida.mid"
    const auto midiTest = juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("MONOBOY_MIDI_TEST", {}), "|", "");
    if (midiTest.size() == 4)
    {
        const auto song = juce::File::getCurrentWorkingDirectory().getChildFile (midiTest[0]);
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const auto r = MidiTranscriber::transcribe (song, {}, {});
        std::cout << "     MIDI: " << (int) r.tracks.size() << " instrumentos, " << (int) r.notes.size() << " notas, "
                  << (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0 << " s " << r.error << "\n";
        for (const auto& t : r.tracks) std::cout << "       " << t.name << "\n";
        check (r.ok && MidiTranscriber::writeMidiFile (r, midiTest[1].getDoubleValue(), midiTest[2].getDoubleValue(),
                                                       juce::File::getCurrentWorkingDirectory().getChildFile (midiTest[3])), "MIDI completo: cancion real");
    }

    // Canción real a capas (opcional): MONOBOY_LAYERS_TEST=archivo
    if (auto* lf = std::getenv ("MONOBOY_LAYERS_TEST"))
    {
        std::atomic<float> prog { 0.0f };
        auto res = SongAnalyzer::analyze (juce::File (lf), prog, [] { return false; }, true);
        std::cout << "     " << SongAnalyzer::keyName (res.root, res.minor) << ", " << res.bpm << " BPM, primer tiempo " << res.firstBeatSeconds
                  << " s, IA " << (int) res.aiStems << ", compases " << SongLayers::totalBars (res) << "\n";
        LayerOptions o; o.bars = 8;
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const auto r = SongLayers::transcribe (res, o);
        std::cout << "     desde compas " << r.startBar + 1 << ": " << r.summary << "  (" << juce::Time::getMillisecondCounterHiRes() - t0 << " ms)\n";
        if (auto* out = std::getenv ("MONOBOY_LAYERS_OUT"))   // "capa inicio largo nota", contando desde el inicio de la canción
        {
            juce::String txt;
            for (int l = 0; l < Pattern::numLayers; ++l)
                for (const auto& n : r.pattern.layer (l)) txt << l << " " << (n.start + r.startBar * 16) << " " << n.length << " " << n.pitch << "\n";
            juce::File (out).replaceWithText (txt);
        }
        check (r.ok, "cancion real a capas");
    }

    std::cout << (failures == 0 ? "\nTODO BIEN\n" : "\nHAY FALLAS\n");
    return failures;
}
