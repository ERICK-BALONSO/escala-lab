#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

// Arrastrar un archivo hacia FL Studio (u otro programa).
// En Windows usa el mismo objeto que el Explorador de archivos, y un hilo nuevo por cada arrastre:
// ni se congela la ventana mientras FL responde, ni un arrastre atorado impide los siguientes.
class FileDrag
{
public:
    // La ventana que contiene lo que se arrastra puede quitarse de en medio mientras dura.
    struct Host
    {
        virtual ~Host() = default;
        virtual void fileDragStarted() = 0;
        virtual void fileDragEnded() = 0;
    };

    // Llamar desde mouseDrag. done (true) = alguien aceptó el archivo.
    static void start (const juce::File& file, juce::Component* source, std::function<void (bool)> done);
    static int variant; static unsigned long uiThread;   // TEMPORAL: comparar formas de arrastrar en Windows
    static bool isActive();   // ¿estamos arrastrando algo nuestro? (para no soltarlo sobre nosotros mismos)
};
