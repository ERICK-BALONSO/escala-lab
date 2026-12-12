#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>
#include <cmath>
#include <vector>

// Sonidos para escuchar las melodías, pensados para reggaetón, dancehall, afrobeat, drill y trap.
// Todos son sintetizados (no usan samples), así el plugin pesa poco.
namespace Sounds
{
    enum Id { Pluck = 0, Campanas, PianoElectrico, Flauta, LeadReggaeton, Bajo808, Marimba, GuitarraAfro,
              Organo, Pad, BajoSynth, SteelPan, Metales, PianoBoomBap, SynthFunk, numSounds };

    inline juce::StringArray names()
    {
        return { "Pluck suave", "Campanas (trap, reggaeton)", "Piano electrico (R&B, reggaeton)", "Flauta (drill, trap, afro)",
                 "Lead reggaeton", "808 (trap, drill)", "Marimba / Kalimba (afro, dancehall)", "Guitarra afro (afrobeat)",
                 "Organo (dancehall)", "Pad (ambiente)", "Bajo synth (reggaeton, dancehall)",
                 "Steel pan (caribeno)", "Metales / Brass (dembow, hip hop)", "Piano boom bap (hip hop, rap)",
                 "Synth funk (funk brasileno)" };
    }

    inline bool isBass (int id) { return id == Bajo808 || id == BajoSynth; }

    // Canal 3 = capa de bajo: usa su propio sonido de bajo. Los demás canales usan el sonido elegido.
    static constexpr int bassChannel = 3;
    struct Sound : juce::SynthesiserSound
    {
        explicit Sound (bool forBass = false) : bass (forBass) {}
        bool appliesToNote (int) override { return true; }
        bool appliesToChannel (int ch) override { return (ch == bassChannel) == bass; }
        const bool bass;
    };

    class Voice : public juce::SynthesiserVoice
    {
    public:
        Voice (std::atomic<int>& presetRef, std::atomic<int>& bassRef) : preset (presetRef), bassPreset (bassRef) {}

        bool canPlaySound (juce::SynthesiserSound* s) override { return dynamic_cast<Sound*> (s) != nullptr; }

        void startNote (int note, float velocity, juce::SynthesiserSound* snd, int) override
        {
            auto* so = dynamic_cast<Sound*> (snd);
            const bool bassLayer = so != nullptr && so->bass;
            id = juce::jlimit (0, numSounds - 1, bassLayer ? bassPreset.load() : preset.load());
            const double sr = getSampleRate();
            int playNote = note;
            if (isBass (id) && ! bassLayer) playNote -= 12; // los bajos suenan una octava abajo (la capa de bajo ya viene abajo)
            freq = juce::MidiMessage::getMidiNoteInHertz (playNote);
            vel = velocity;
            t = 0.0;
            for (auto& p : ph) p = 0.0;
            lp = lp2 = 0.0f;
            noiseLp = 0.0f;

            juce::ADSR::Parameters a;
            switch (id)
            {
                case Pluck:          a = { 0.005f, 0.25f, 0.55f, 0.18f }; gain = 0.22f; break;
                case Campanas:       a = { 0.001f, 1.6f, 0.0f, 0.9f };    gain = 0.20f; break;
                case PianoElectrico: a = { 0.003f, 1.4f, 0.25f, 0.35f };  gain = 0.22f; break;
                case Flauta:         a = { 0.06f, 0.15f, 0.85f, 0.15f };  gain = 0.20f; break;
                case LeadReggaeton:  a = { 0.004f, 0.3f, 0.7f, 0.18f };   gain = 0.13f; break;
                case Bajo808:        a = { 0.002f, 1.8f, 0.5f, 0.25f };   gain = 0.25f; break;
                case Marimba:        a = { 0.001f, 0.7f, 0.0f, 0.15f };   gain = 0.28f; break;
                case GuitarraAfro:   a = { 0.001f, 2.0f, 0.5f, 0.12f };   gain = 0.48f; break;
                case Organo:         a = { 0.01f, 0.1f, 0.9f, 0.08f };    gain = 0.12f; break;
                case Pad:            a = { 0.35f, 0.6f, 0.8f, 0.9f };     gain = 0.26f; break;
                case BajoSynth:      a = { 0.003f, 0.35f, 0.65f, 0.1f };  gain = 0.15f; break;
                case SteelPan:       a = { 0.002f, 1.1f, 0.0f, 0.5f };    gain = 0.24f; break;
                case Metales:        a = { 0.03f, 0.25f, 0.75f, 0.12f };  gain = 0.10f; break;
                case PianoBoomBap:   a = { 0.002f, 1.5f, 0.15f, 0.3f };   gain = 0.20f; break;
                case SynthFunk:      a = { 0.002f, 0.18f, 0.35f, 0.08f }; gain = 0.13f; break;
                default:             a = { 0.005f, 0.25f, 0.55f, 0.18f }; gain = 0.22f; break;
            }
            adsr.setSampleRate (sr);
            adsr.setParameters (a);
            adsr.noteOn();

            if (id == GuitarraAfro) // cuerda pulsada (Karplus-Strong)
            {
                const int len = juce::jmax (2, (int) std::round (sr / freq));
                ks.assign ((size_t) len, 0.0f);
                for (auto& v : ks) v = rng.nextFloat() * 2.0f - 1.0f;
                ksPos = 0;
            }
        }

        void stopNote (float, bool allowTailOff) override
        {
            if (allowTailOff) adsr.noteOff();
            else { adsr.reset(); clearCurrentNote(); }
        }

        void pitchWheelMoved (int) override {}
        void controllerMoved (int, int) override {}

        void renderNextBlock (juce::AudioBuffer<float>& out, int start, int num) override
        {
            if (! isVoiceActive()) return;
            const double sr = getSampleRate();
            const double dt = 1.0 / sr;
            constexpr double tau = juce::MathConstants<double>::twoPi;

            for (int i = 0; i < num; ++i)
            {
                double s = 0.0;
                double f = freq;
                switch (id)
                {
                    case Pluck:
                    {
                        const double tri = 2.0 * std::abs (2.0 * (ph[0] - std::floor (ph[0] + 0.5))) - 1.0;
                        s = 0.75 * std::sin (tau * ph[0]) + 0.25 * tri;
                        break;
                    }
                    case Campanas: // FM metálico
                    {
                        const double idx = 3.5 * std::exp (-t * 3.0) + 0.3;
                        s = std::sin (tau * ph[0] + idx * std::sin (tau * ph[1]));
                        s += 0.25 * std::sin (tau * ph[2]) * std::exp (-t * 6.0);
                        advance (1, f * 3.5, dt); advance (2, f * 2.0, dt);
                        break;
                    }
                    case PianoElectrico: // FM suave tipo Rhodes
                    {
                        const double idx = 1.8 * std::exp (-t * 4.0) + 0.25;
                        s = std::sin (tau * ph[0] + idx * std::sin (tau * ph[1]));
                        s *= 1.0 + 0.12 * std::sin (tau * 4.5 * t); // trémolo
                        advance (1, f, dt);
                        break;
                    }
                    case Flauta:
                    {
                        const double vib = t > 0.2 ? 1.0 + 0.004 * std::sin (tau * 5.0 * t) : 1.0;
                        f *= vib;
                        noiseLp += 0.08f * ((rng.nextFloat() * 2.0f - 1.0f) - noiseLp);
                        s = std::sin (tau * ph[0]) + 0.12 * std::sin (2.0 * tau * ph[0]) + 0.35 * noiseLp * std::exp (-t * 3.0) + 0.08 * noiseLp;
                        break;
                    }
                    case LeadReggaeton: // 3 sierras desafinadas + filtro
                    {
                        auto saw = [] (double p) { return 2.0 * (p - std::floor (p)) - 1.0; };
                        s = saw (ph[0]) + saw (ph[1]) + saw (ph[2]);
                        advance (1, f * 1.007, dt); advance (2, f * 0.993, dt);
                        const float cut = (float) juce::jlimit (0.05, 0.6, 0.15 + 0.35 * std::exp (-t * 3.0));
                        lp += cut * ((float) s - lp); lp2 += cut * (lp - lp2);
                        s = lp2;
                        break;
                    }
                    case Bajo808: // seno con golpe de tono y saturación
                    {
                        f *= 1.0 + 1.5 * std::exp (-t * 40.0);
                        s = std::tanh (2.2 * std::sin (tau * ph[0])) * 0.8;
                        break;
                    }
                    case Marimba:
                        s = std::sin (tau * ph[0]) * std::exp (-t * 5.0) + 0.35 * std::sin (tau * ph[1]) * std::exp (-t * 22.0);
                        advance (1, f * 4.0, dt);
                        break;
                    case GuitarraAfro:
                    {
                        const size_t n = ks.size(), nxt = (ksPos + 1) % n;
                        const float v = ks[ksPos];
                        ks[ksPos] = 0.4985f * (v + ks[nxt]);
                        ksPos = nxt;
                        s = v;
                        break;
                    }
                    case Organo:
                    {
                        static const double h[] = { 1.0, 2.0, 3.0, 4.0, 6.0 }, w[] = { 1.0, 0.6, 0.45, 0.25, 0.15 };
                        for (int k = 0; k < 5; ++k) s += w[k] * std::sin (tau * ph[0] * h[k]);
                        s *= 1.0 + 0.15 * std::sin (tau * 6.5 * t);
                        break;
                    }
                    case Pad:
                    {
                        auto saw = [] (double p) { return 2.0 * (p - std::floor (p)) - 1.0; };
                        s = saw (ph[0]) + saw (ph[1]) + 0.5 * std::sin (tau * ph[2]);
                        advance (1, f * 1.004, dt); advance (2, f * 0.5, dt);
                        lp += 0.06f * ((float) s - lp); lp2 += 0.06f * (lp - lp2);
                        s = lp2;
                        break;
                    }
                    case BajoSynth:
                    {
                        s = (ph[0] - std::floor (ph[0])) < 0.5 ? 1.0 : -1.0;
                        lp += 0.05f * ((float) s - lp); lp2 += 0.05f * (lp - lp2);
                        s = lp2 * 1.6;
                        break;
                    }
                    case SteelPan: // tambor metálico: parciales un poco inarmónicos
                    {
                        s = std::sin (tau * ph[0]) + 0.5 * std::sin (tau * ph[1]) * std::exp (-t * 4.0)
                            + 0.3 * std::sin (tau * ph[2]) * std::exp (-t * 9.0);
                        s *= 1.0 + 0.06 * std::sin (tau * 7.0 * t);
                        advance (1, f * 2.0 * 1.004, dt); advance (2, f * 2.98, dt);
                        break;
                    }
                    case Metales: // sierras con filtro que se abre (soplido)
                    {
                        auto saw = [] (double p) { return 2.0 * (p - std::floor (p)) - 1.0; };
                        s = saw (ph[0]) + saw (ph[1]);
                        advance (1, f * 1.003, dt);
                        const float cut = (float) juce::jlimit (0.03, 0.45, 0.04 + 0.4 * (1.0 - std::exp (-t * 18.0)) - 0.12 * (1.0 - std::exp (-t * 3.0)));
                        lp += cut * ((float) s - lp); lp2 += cut * (lp - lp2);
                        s = lp2 * 1.4;
                        break;
                    }
                    case PianoBoomBap: // piano sencillo y opaco, como de sample viejo
                    {
                        s = std::sin (tau * ph[0]) + 0.45 * std::sin (2.0 * tau * ph[0]) * std::exp (-t * 3.0)
                            + 0.2 * std::sin (3.0 * tau * ph[0]) * std::exp (-t * 6.0) + 0.12 * std::sin (tau * ph[1]) * std::exp (-t * 2.0);
                        advance (1, f * 1.002, dt);
                        lp += 0.25f * ((float) s - lp);
                        s = lp;
                        break;
                    }
                    case SynthFunk: // cuadrada con golpe de tono, corta
                    {
                        f *= 1.0 + 0.06 * std::exp (-t * 60.0);
                        s = (ph[0] - std::floor (ph[0])) < 0.35 ? 1.0 : -1.0;
                        const float cut = (float) juce::jlimit (0.06, 0.7, 0.1 + 0.6 * std::exp (-t * 12.0));
                        lp += cut * ((float) s - lp);
                        s = lp;
                        break;
                    }
                    default: break;
                }

                advance (0, f, dt);
                t += dt;
                const float v = (float) s * gain * vel * adsr.getNextSample();
                for (int ch = 0; ch < out.getNumChannels(); ++ch)
                    out.addSample (ch, start + i, v);
            }
            if (! adsr.isActive()) clearCurrentNote();
        }

    private:
        void advance (int k, double f, double dt) { ph[k] += f * dt; ph[k] -= std::floor (ph[k]); }

        std::atomic<int>& preset;
        std::atomic<int>& bassPreset;
        int id = 0;
        double freq = 440.0, t = 0.0, ph[3] {};
        float vel = 1.0f, gain = 0.2f, lp = 0.0f, lp2 = 0.0f, noiseLp = 0.0f;
        juce::ADSR adsr;
        std::vector<float> ks;
        size_t ksPos = 0;
        juce::Random rng;
    };
}
