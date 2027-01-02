# MonoBoy-Lab

Plugin VST3 para FL Studio (y otros DAW) que te ayuda a hacer melodías sin saber teoría musical.

## Nuevo en 0.17
- **Línea de tiempo** arriba del piano roll: se ve por dónde va la música. Un clic hace que Play empiece ahí; arrastrar marca la parte que se repite.
- **Pausa y Play vuelven a empezar** desde el principio, desde la parte marcada o desde donde diste clic. ■ quita ese lugar.
- **La nota nueva sale del tamaño de la última que tocaste.**
- **Copiar y pegar** notas (botones, o Ctrl + C / X / V). Lo pegado queda seleccionado para moverlo junto; un clic en una parte vacía lo suelta. Si ya no cabe, la melodía crece (hasta 16 compases).

## Nuevo en 0.16
- **Piano roll blanco mate**, con el nombre de la nota en cada tecla (Do C4, Do# C#4...).
- **Mover, alargar y acortar** notas de todas las capas prendidas: una, varias (arrastra un cuadro en una parte vacía, o Ctrl + clic) o todas (*Seleccionar todas* / Ctrl + A). Se jalan de las orillas, o con los botones *Mas cortas* / *Mas largas*. Flechas = mover, Shift + flechas = largo u octava, Supr = borrar.
- **Deshacer y Rehacer** (Ctrl + Z / Ctrl + Y).
- **Barra Repetir**: jala el inicio y el fin para escuchar solo esa parte (Shift = ajuste fino, doble clic = toda). No cambia el MIDI que exportas, y con el Play de FL suena la melodía completa.
- **Botón ▶ / ⏸**, igual que la barra espaciadora. Las explicaciones de los botones aparecen al dejar el mouse encima.

## Nuevo en 0.15
- **Muchísimas más melodías**: el plugin inventa los ritmos (antes elegía entre 5 por estilo), usa 12 ideas distintas para armar la melodía (riff, secuencia, cascada, pregunta y respuesta...), más formas, más progresiones de acordes, bajos y arpegios. Todo dentro de la escala que elijas.
- **No se repite**: cada tanda evita parecerse a las anteriores.
- **Variar esta / Otro ritmo / Otras notas**: 7 melodías nuevas a partir de la que estás viendo. La original queda en la 1.
- **◀ ▶**: regresa a las melodías de antes (guarda las últimas 40 tandas mientras el plugin esté abierto).

## Nuevo en 0.14
- **Arrastrar a FL**: mientras arrastras un MIDI, la ventana de MonoBoy-Lab se hace chiquita para dejar a la vista el Channel Rack y el Piano roll. Al soltar regresa a su tamaño. El MIDI va en una sola pista.
- Los avisos ya no son ventanas aparte que podían quedarse detrás de FL y bloquear el plugin.

## Nuevo en 0.13
- **Script para FL**: "Copiar para FL" también deja las notas en un script del piano roll. En FL: *Tools > Script > MonoBoy-Lab*, y después **Ctrl + Alt + Y** para repetirlo. No usa el portapapeles ni arrastrar, y cada capa llega con su color. Se guarda en `Documentos\Image-Line\FL Studio\Settings\Piano roll scripts`.

## Nuevo en 0.12
- **Copiar para FL** (Windows): copia todo o una sola capa, y pégala en el piano roll de FL con **Ctrl + Shift + V** (*Paste from MIDI clipboard*). Ya no hace falta arrastrar archivos.

## Nuevo en 0.11
- **Capas de verdad**: "Todo en capas" y "Sacar MIDI" de cada pista ahora usan el lector de MIDI con IA (oye varias notas a la vez) y separan melodía, acordes, bajo y arpegio, cada uno con su color. Antes usaban un detector de una sola nota, aunque el paquete de IA estuviera instalado.
- **El compás empieza donde debe**: se corrige el "uno" y el tempo según las notas.
- **Mejor detección de escala**, y un botón con la segunda opción más probable.
- **Play y ■**: ■ detiene y regresa al inicio; lo que pegas se escucha desde el principio. En Voz a MIDI puedes escuchar las notas (Espacio) antes de pegarlas.
- **Suelta un archivo .mid** encima del plugin para abrirlo separado en capas.
- El lector de canciones dice si el lector de MIDI con IA está funcionando.
- El instalador crea un acceso directo en el escritorio y puede abrir la app al terminar.

## Nuevo en 0.10

- Lector de canciones: **Sacar MIDI de toda la canción** detecta las notas de todos los instrumentos y la batería, y las deja en un `.mid` con una pista por instrumento para arrastrarlo a FL. Necesita el paquete opcional de IA y tarda varios minutos.
- Usa [Dettato](https://github.com/kobimusic/dettato) de KobiMusic (Apache-2.0) con [dettato.cpp](https://github.com/DamRsn/dettato.cpp). Corre en un programa aparte (`helper/`), con prioridad baja para que FL siga sonando bien.

## Nuevo en 0.9

- Estilos nuevos: Dembow, Hip Hop / Rap, Funk brasileño y Caribeño (soca, calypso).
- Sonidos nuevos: steel pan, metales / brass, piano boom bap y synth funk.
- Capas en el piano roll: melodía, acordes, bajo y arpegio, cada una con su color. Clic = prender / apagar, clic derecho = escuchar solo esa, arrastrar = el MIDI de esa capa. Cada capa sale por su propio canal MIDI (1 a 4).
- Lector de canciones: "Todo en capas al piano roll" saca melodía (voz), acordes, bajo y arreglos de la parte que elijas (o la más fuerte) y los pone en el piano roll.
- 9 presets nuevos por género.

## Nuevo en 0.8
- **Voz a MIDI**: graba tu tarareo (o una guitarra, flauta... una nota a la vez) con el micrófono, o suelta un audio, y las notas aparecen en el piano roll para corregirlas. Acomoda al ritmo (libre, 1/16, 1/8), ajusta a tu escala, cambia de octava y adivina la tonalidad de lo que cantaste.
- **Separación con IA** (Demucs de Meta, licencia MIT, corre en tu compu con ONNX Runtime): **Voz**, **Instrumental (sin voz)**, **Batería**, **Bajo** y **Melodía y acordes**. Desde el lector, "Melodía de la voz al piano roll" saca lo que canta la voz.
- El instalador pone la IA en `C:\ProgramData\MonoBoy-Lab\IA`. Sin esa carpeta, el plugin usa la separación básica.

## Qué hace (versión 0.7)
- **Pantalla de inicio**, logo y diseño verde neón.
- **Acordes**: progresiones en la misma escala según el estilo; la melodía se acomoda a los acordes. Exporta melodía y acordes juntos o por separado.
- **Swing** y **Humanizar** para que el MIDI no suene robótico.
- **Presets**: 9 listos (reggaetón, trap, drill, afrobeat, dancehall, corridos, R&B) y puedes guardar los tuyos.
- **Me gusta / No me gusta**: las siguientes melodías se parecen a las que te gustan.
- **MIDI directo a FL**: el plugin manda melodía (canal 1) y acordes (canal 2) por su salida MIDI.

- **Piano roll horizontal** con las filas de la escala pintadas de color.
  - Morado = tónica (la nota "casa"), azul = Escala 1, naranja = Escala 2, verde = nota que está en las dos.
- **15 escalas** con una descripción del sentimiento (alegre, triste, trap, reggaetón, árabe...).
- **Combinar 2 escalas** (por ejemplo Pentatónica menor + Blues).
- **Sonidos para escuchar** (11): pluck, campanas, piano eléctrico, flauta, lead reggaetón, 808, marimba/kalimba, guitarra afro, órgano, pad y bajo synth. El MIDI que exportas es el mismo.
- **Estilos**: Libre, Pop pegajoso, Trap/Drill, Reggaetón, R&B/Lo-fi, Arpegio, Balada, Regional/Corridos, Electrónica/Hook, Dancehall, Afrobeat, y *Sorpresa* (cada variación de un estilo distinto). Cada melodía tiene una forma de frase (AABA, ABAB...) y una dirección (sube, baja, en ola...).
- **Generar melodías**: crea 8 variaciones de una vez (teclas 1-8 para cambiar). Puedes controlar compases, octava, cuántas notas y qué tan grandes son los saltos.
- **Ritmo de ejemplo**: marca un ritmo en los 16 cuadros, activa "Usar mi ritmo" y las melodías lo siguen.
- **Editar a mano**: clic = poner nota, arrastrar = mover, orillas = alargar o acortar, clic derecho o doble clic = borrar.
- **Escuchar**: **barra espaciadora** = play/pausa, o dale Play en FL Studio.
- **BPM**: elige el tempo, o activa "Seguir FL" para usar el de tu proyecto.
- **Exportar MIDI**: arrastra la barra morada directo a FL Studio (al Playlist o al Channel Rack), o usa "Guardar .mid".

## Lector de canciones (nuevo en 0.4)
- Botón **Analizar cancion** (o arrastra un WAV/MP3 encima del plugin).
- Detecta **tonalidad, escala y BPM**, y el **ritmo principal**.
- **Usar todo** pone la escala, el BPM y el ritmo en el plugin y genera 8 melodías nuevas.
- Separa la canción en **Batería**, **Bajo** y **Melodía y acordes** (separación básica sin IA) para arrastrarlas a FL.

## Cómo usarlo en FL Studio
0. Lo más fácil: corre el instalador `MonoBoy-Lab-Instalador-x.x.x.exe`.
1. Copia `MonoBoy-Lab.vst3` a `C:\Program Files\Common Files\VST3\`.
2. En FL Studio: *Options > Manage plugins > Find more plugins*.
3. Agrega **MonoBoy-Lab** como instrumento en el Channel Rack.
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

## Modelo de IA
`tools/export_demucs_onnx.py` exporta HTDemucs a ONNX (la STFT se hace en C++, `Source/AiSeparator.cpp`). GitHub Actions lo genera solo para el instalador.
