# Escala Lab

Plugin VST3 para FL Studio (y otros DAW) que te ayuda a hacer melodías sin saber teoría musical.

## Qué hace (versión 0.1)
- **Piano roll horizontal** con las filas de la escala pintadas de color.
  - Morado = tónica (la nota "casa"), azul = Escala 1, naranja = Escala 2, verde = nota que está en las dos.
- **15 escalas** con una descripción del sentimiento (alegre, triste, trap, reggaetón, árabe...).
- **Combinar 2 escalas** (por ejemplo Pentatónica menor + Blues).
- **Generar melodías**: crea 4 variaciones de una vez. Puedes controlar compases, octava, cuántas notas y qué tan grandes son los saltos.
- **Ritmo de ejemplo**: marca un ritmo en los 16 cuadros, activa "Usar mi ritmo" y las melodías lo siguen.
- **Editar a mano**: clic = poner nota, arrastrar = mover, borde derecho = alargar, clic derecho o doble clic = borrar.
- **Escuchar**: botón "Escuchar" o dale Play en FL Studio (sigue el tempo de tu proyecto).
- **Exportar MIDI**: arrastra la barra morada directo a FL Studio (al Playlist o al Channel Rack), o usa "Guardar .mid".

## Cómo usarlo en FL Studio
1. Copia `Escala Lab.vst3` a `C:\Program Files\Common Files\VST3\`.
2. En FL Studio: *Options > Manage plugins > Find more plugins*.
3. Agrega **Escala Lab** como instrumento en el Channel Rack.
4. Elige tu escala, dale **Generar melodías**, escucha las variaciones y arrastra la que te guste.
5. Suelta el MIDI en otro instrumento (piano, synth, 808...) para probar sonidos.

## Compilar
Necesitas CMake 3.22+ y un compilador de C++17 (Visual Studio 2022 en Windows, Xcode en Mac).

```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Pruebas automáticas: `cmake -B build -DESCALALAB_TESTS=ON` y luego corre `EscalaLabTests`.

## Próximas fases
- Fase 2: detectar tonalidad y tempo de un WAV/MP3.
- Fase 3: separar instrumentos (app acompañante, porque necesita IA pesada).
