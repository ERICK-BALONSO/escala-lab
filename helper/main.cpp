// monoboy_midi MODELO AUDIO FRECUENCIA SALIDA
// El formato de AUDIO y SALIDA está explicado en Source/MidiTranscriber.h.
#include <dettato/dettato.hpp>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <vector>

#ifdef _WIN32
 #define WIN32_LEAN_AND_MEAN
 #define NOMINMAX
 #include <windows.h>
#else
 #include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace
{
    fs::path withSuffix (fs::path p, const char* suffix) { p += suffix; return p; }

    // SALIDA aparece completa de una vez: primero se escribe con otro nombre.
    bool save (const fs::path& out, const std::string& text)
    {
        const auto part = withSuffix (out, ".parte");
        {
            std::ofstream f (part, std::ios::binary);
            f << text;
            f.close();
            if (! f) return false;
        }
        std::error_code ec;
        fs::rename (part, out, ec);
        return ! ec;
    }

    int fail (const fs::path& out, const std::string& message)
    {
        save (out, "ERROR " + message + "\n");
        return 1;
    }

    int run (const fs::path& model, const fs::path& audio, double rate, const fs::path& out)
    {
        // Prioridad baja: FL Studio siempre va primero.
       #ifdef _WIN32
        SetPriorityClass (GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
       #else
        [[maybe_unused]] const int n = nice (10);
       #endif

        std::error_code ec;
        const auto bytes = fs::file_size (audio, ec);
        if (ec) return fail (out, "No pude leer el audio.");
        std::vector<float> samples ((size_t) bytes / sizeof (float));
        std::ifstream in (audio, std::ios::binary);
        if (! in.read (reinterpret_cast<char*> (samples.data()), (std::streamsize) (samples.size() * sizeof (float))))
            return fail (out, "No pude leer el audio.");

        dtt::LoadOptions lo;
        lo.device = ggs::availableDevices().size() - 1;   // el procesador siempre es el último
        auto pipe = dtt::Pipeline::load (model, lo);
        if (! pipe) return fail (out, std::string ("No pude abrir el modelo (") + dtt::describe (pipe.error()) + ").");

        dtt::TranscribeOptions to;
        auto last = std::chrono::steady_clock::time_point {};
        to.on_progress = [&] (const dtt::Progress& p)
        {
            const auto now = std::chrono::steady_clock::now();
            if (now - last < std::chrono::milliseconds (200)) return;
            last = now;
            std::ofstream (withSuffix (out, ".progreso"), std::ios::binary) << std::format ("{:.3f}", p.overall);
        };
        const auto r = pipe->transcribe (samples, rate, to);
        if (! r) return fail (out, std::string ("No pude sacar las notas (") + dtt::describe (r.error()) + ").");

        std::string text;
        for (const auto& t : r->tracks) text += std::format ("T {} {} {}\n", t.program, t.is_drum ? 1 : 0, t.name);
        for (const auto& n : r->notes)  text += std::format ("N {} {:.4f} {:.4f} {} {}\n", n.track, n.onset, n.offset, n.pitch, n.velocity);
        return save (out, text + "OK\n") ? 0 : 1;
    }
}

#ifdef _WIN32
int wmain (int argc, wchar_t** argv)
#else
int main (int argc, char** argv)
#endif
{
    if (argc != 5)
    {
        std::fputs ("uso: monoboy_midi MODELO AUDIO FRECUENCIA SALIDA\n", stderr);
        return 2;
    }
    try { return run (argv[1], argv[2], std::stod (argv[3]), argv[4]); }
    catch (const std::exception& e) { return fail (argv[4], e.what()); }
}
