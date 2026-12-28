#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

// Arrastrar un archivo hacia FL Studio (u otro programa).
// En Windows se hace como lo hace el Explorador de archivos, en el hilo de la ventana. JUCE lo hace
// desde un hilo aparte, y si un arrastre se queda atorado ya no vuelve a salir ninguno.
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
    static bool isActive();   // ¿estamos arrastrando algo nuestro? (para no soltarlo sobre nosotros mismos)
};
