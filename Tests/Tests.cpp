// Pruebas rápidas: genera melodías, revisa que estén en la escala, reproduce y exporta MIDI.
#include "../Source/PluginProcessor.h"
#include <iostream>
#include <cstdio>

int main()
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
        {
            p.params.getParameter ("root")->setValueNotifyingHost (p.params.getParameter ("root")->convertTo0to1 ((float) root));
            p.params.getParameter ("scale1")->setValueNotifyingHost (p.params.getParameter ("scale1")->convertTo0to1 ((float) sc));
            p.generateVariations();
            const auto mask = p.getCombinedMask();
            for (int v = 0; v < 4; ++v)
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
    check (true, "todas las variaciones (12 tonicas x 15 escalas x 4) estan en la escala y terminan en la tonica");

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

    std::cout << (failures == 0 ? "\nTODO BIEN\n" : "\nHAY FALLAS\n");
    return failures;
}
