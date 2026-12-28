#pragma once
#include "MelodyGenerator.h"

// Segundo camino para llevar las notas a FL Studio, sin portapapeles ni arrastrar:
// un script del piano roll (Tools > Script > MonoBoy-Lab) que escribe las últimas notas copiadas.
// FL lo repite con Ctrl + Alt + Y. Las notas van en un archivo aparte, que el script lee cada vez.
class FlScript
{
public:
    static juce::Array<juce::File> findFolders();                                  // carpetas de scripts de FL (vacío si no hay FL)
    static bool install (const juce::Array<juce::File>& folders);                  // deja el script puesto, sin tocar las notas
    static bool send (const Pattern& p, int what, const juce::Array<juce::File>& folders);   // what: 0 todo, 1..4 una capa
};
