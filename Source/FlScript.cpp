#include "FlScript.h"

namespace
{
    const char* const scriptName = "MonoBoy-Lab.pyscript";
    const char* const notesName  = "MonoBoy-Lab-notas.txt";

    // Las notas también van dentro del script, por si FL no deja leer el archivo.
    const char* const code = R"PY(# Lo escribe MonoBoy-Lab. Pega en este piano roll las ultimas notas que copiaste con "Copiar para FL".
import flpianoroll as flp

ARCHIVO = "@ARCHIVO@"
GUARDADAS = """@NOTAS@"""
CAPAS = ["Todo", "Melodia", "Acordes", "Bajo", "Arpegio"]
COLORES = [0, 3, 6, 9]


def leer():
    texto = GUARDADAS
    try:
        with open(ARCHIVO, "r") as f:
            texto = f.read()
    except Exception:
        pass
    capa = 0
    notas = []
    for linea in texto.splitlines():
        p = linea.split()
        if len(p) == 2 and p[0] == "CAPA":
            capa = int(p[1])
        elif len(p) == 5:
            notas.append((int(p[0]), float(p[1]), float(p[2]), int(p[3]), int(p[4])))
    return capa, notas


def createDialog():
    capa, notas = leer()
    texto = "Pega %d notas de MonoBoy-Lab." % len(notas) if notas else "Primero pica Copiar para FL en MonoBoy-Lab."
    form = flp.ScriptDialog("MonoBoy-Lab", texto)
    form.addInputCombo("Que pegar", CAPAS, capa)
    form.addInputCheckbox("Borrar lo que ya hay", False)
    return form


def apply(form):
    capa = int(form.getInputValue("Que pegar"))
    if form.getInputValue("Borrar lo que ya hay"):
        flp.score.clearNotes(True)
    paso = flp.score.PPQ / 4.0
    for c, inicio, largo, tecla, fuerza in leer()[1]:
        if capa != 0 and capa != c + 1:
            continue
        n = flp.Note()
        n.number = tecla
        n.time = int(round(inicio * paso))
        n.length = max(1, int(round(largo * paso)))
        n.velocity = fuerza / 127.0
        n.color = COLORES[c]
        flp.score.addNote(n)
)PY";

    // Python entiende \uXXXX: así un nombre de usuario con acentos no depende de cómo se guarde el archivo.
    juce::String pythonText (const juce::String& s)
    {
        juce::String out;
        for (auto t = s.getCharPointer(); ! t.isEmpty();)
        {
            const auto c = t.getAndAdvance();
            if (c == '\\') out << "\\\\";
            else if (c == '"') out << "\\\"";
            else if (c < 128) out << juce::String::charToString (c);
            else out << "\\U" << juce::String::toHexString ((int) c).paddedLeft ('0', 8);
        }
        return out;
    }

    bool writeScript (const juce::File& folder, const juce::String& notes)
    {
        const auto text = juce::String (code).replace ("@ARCHIVO@", pythonText (folder.getChildFile (notesName).getFullPathName()))
                                             .replace ("@NOTAS@", notes);
        const auto file = folder.getChildFile (scriptName);
        return file.loadFileAsString() == text || file.replaceWithText (text, false, false, "\n");
    }
}

juce::Array<juce::File> FlScript::findFolders()
{
    juce::Array<juce::File> roots { juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Image-Line") };
   #if JUCE_WINDOWS
    // si cambiaste la carpeta de datos de FL, la ruta queda aquí
    const auto custom = juce::WindowsRegistry::getValue ("HKEY_CURRENT_USER\\Software\\Image-Line\\Shared\\Paths\\Shared data");
    if (juce::File::isAbsolutePath (custom)) roots.addIfNotAlreadyThere (juce::File (custom));
   #endif
    juce::Array<juce::File> out;
    for (const auto& r : roots)
        if (r.getChildFile ("FL Studio").isDirectory())
            out.add (r.getChildFile ("FL Studio/Settings/Piano roll scripts"));
    return out;
}

bool FlScript::install (const juce::Array<juce::File>& folders)
{
    bool ok = false;
    for (const auto& f : folders)
        ok = (f.getChildFile (scriptName).existsAsFile() || (f.createDirectory() && writeScript (f, {}))) || ok;
    return ok;
}

bool FlScript::send (const Pattern& p, int what, const juce::Array<juce::File>& folders)
{
    juce::String notes = "CAPA " + juce::String (what) + "\n";
    int count = 0;
    for (int l = 0; l < Pattern::numLayers; ++l)
        for (const auto& n : p.layer (l))
        {
            notes << l << " " << juce::String (n.start, 4) << " " << juce::String (n.length, 4) << " " << n.pitch << " " << n.velocity << "\n";
            ++count;
        }
    if (count == 0) return false;
    bool ok = false;
    for (const auto& f : folders)
        if (f.createDirectory() && f.getChildFile (notesName).replaceWithText (notes, false, false, "\n") && writeScript (f, notes)) ok = true;
    return ok;
}
