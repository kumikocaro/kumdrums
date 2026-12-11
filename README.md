# KumDrums

Batería virtual VST3 / AU / Standalone para Windows y macOS, construida con JUCE 8.
Lee los kits del disco en tiempo real, abre SFZ y DrumGizmo, y tiene salidas separadas para
Directos, Overheads y Room.

## Descargar

Bajá la última versión desde [Releases](../../releases/latest): `KumDrums-Windows.zip` (Windows 10/11, 64 bits)
o `KumDrums-Mac.zip` (macOS 12+, Apple Silicon e Intel). Cada zip trae un `LEEME.txt` con los pasos para instalar.

## Compilar

```bash
brew install cmake ninja
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/KumDrumsTests_artefacts/Release/KumDrumsTests
```

JUCE 8 se descarga solo la primera vez. Opciones:
- `-DKUMDRUMS_COPY_AFTER_BUILD=ON`: copia el plugin a `~/Library/Audio/Plug-Ins/{VST3,Components}`.
- `-DKUMDRUMS_UNIVERSAL=ON`: binario universal (arm64 + x86_64).
- `-DKUMDRUMS_JUCE_PATH=/ruta/JUCE`: usar un JUCE local.

Para validar el plugin instalado:

```bash
auval -strict -v aumu KDrm Kumo
```

## Herramientas

| Programa | Para qué |
|---|---|
| `KumDrumsTests` | Todos los tests: streaming, parsers, mapas MIDI, voces, canales, plugin |
| `KumDrumsKitProbe <kit> [salida] [--speed N] [--budget MB] [--midi archivo.mid] [--map 0/1/2]` | Carga un kit real, muestra el mapeo y la memoria, y renderiza un patrón (o un archivo MIDI) a WAV, un archivo por bus |
| `KumDrumsSnapshot <salida.png> [kit] [--default] [--browser] [--size WxH] [--notes 38:120,...]` | Dibuja la interfaz a PNG con un kit cargado |
| `KumDrumsHostCheck <kit> <archivo.mid> [--map 0/1/2] [--speed N] [--piece kick=<kit>] [--preset N] [--set id=valor] [--wav salida.wav]` | Corre el plugin completo como un DAW con un MIDI y dice qué sonó y qué notas quedaron mudas; puede armar un kit con piezas de otros, fijar parámetros y grabar la salida |

## Kits

- **SFZ:** `.sfz` con `<global>`, `<master>`, `<group>`, `<region>`, `#define`, `#include`, capas
  (`lovel`/`hivel`), round-robin (`seq_length`/`seq_position`, `lorand`/`hirand`), chokes
  (`group`/`off_by`, también regiones `*silence` que solo cortan), y salida con `output=0/1/2` o
  `kumdrums_bus=direct|oh|room`. Sin `output`, el bus sale del nombre del micrófono (OH, Room, CloseRoom, MidSide...).
  Las condiciones de CC y keyswitch se resuelven con sus valores por defecto (`set_cc`, `sw_default`).
- **DrumGizmo:** `drumkit.xml` con sus instrumentos y el `midimap` que corresponde al kit.
  Las capas de velocidad salen del "power" de cada golpe.

Las muestras no se cargan enteras: de cada archivo se precarga el comienzo (hasta 256 MB por kit)
y el resto se lee del disco mientras suena.

**Biblioteca:** `~/Music/KumDrums/Kits`. Cada carpeta es un kit. El botón **KITS** del plugin lista los
instalados y descarga e instala kits gratuitos de drumgizmo.org y Naked Drums (SFZ, Wilkinson Audio); verifica el
MD5 y los descomprime solo.
Si no hay un kit guardado en la sesión, se carga el kit por defecto de la biblioteca.

**Páginas:** KIT muestra la batería, las articulaciones del cuerpo elegido y su sonido (afinación ±12 semitonos,
volumen y decay, que afectan a todos sus micrófonos: directos, overheads y room; BOOST, que nivela la velocidad
acercando cada golpe a 127).

**Kit builder:** en DRUM SOUND, **FROM** elige de qué kit instalado sale cada cuerpo (bombo, caja, hi-hat, toms,
ride, platos; los toms y los platos se mueven en conjunto, la percusión queda en el kit base). Cada pieza trae sus
propios micrófonos, sus chokes quedan separados y la elección se guarda con la sesión. Cargar otro kit la borra.
Si el kit elegido no tiene esa pieza, queda la del kit base con un aviso.

**Refuerzo sintetizado:** bombo y caja tienen una capa sintetizada debajo de la muestra, sin samples:
CLICK (ataque del parche) y SUB (seno con caída de afinación) en el bombo, CRACK (ruido: palo y bordona) y BODY
(tono del casco) en la caja, con TONE para afinarla. Pasa por el canal del cuerpo (EQ, compresor, mute / solo) y
sigue a TUNE y VOLUME. No se suma a sidestick / cross stick. MIXER tiene los doce canales
(pan, envío a reverb, mute / solo, fader y medidor), el procesamiento del canal elegido (gate, EQ paramétrico de 8
bandas, transient shaper, compresor, saturador, en ese orden, cada uno en su caja), los buses (clic en OH o ROOM para su HPF / EQ / compresor con MIX, el
"room aplastado")
y el master bus: EQ, compresor de bus con mezcla paralela, saturador, fader y limitador (1,5 ms de look-ahead, sin
compensar), más la reverb compartida con envíos desde cada canal y desde los buses de overheads y room.
Mute y solo actúan sobre el cuerpo entero: su micrófono directo, sus overheads y sus room.

**EQ por canal:** el EQ paramétrico de KumAmp (bell, shelves, cortes de 12 a 48 dB/oct, notch, band pass), con
analizador. Doble clic en la curva agrega una banda; al seleccionarla aparece un cuadrito con un parlante: al hacerle
clic se escucha solo la zona de esa banda, en ese cuerpo solo (el resto del kit, los overheads y el room se callan).
Abajo, en MIXER, se edita lo que se elige arriba: un canal, OH, ROOM o MASTER.

**Presets de mezcla** (MIX PRESET, arriba a la derecha): Clean, Modern metal, Crushed rooms, Dry and tight,
Saturated, Natural rock. Salen a nivel de mezcla terminada (unos -14 dBFS RMS con picos a -0,5) gracias al master
bus y el limitador; Clean deja todo neutro. Reemplazan toda la mezcla (canales, buses y su procesamiento, reverb, master bus, BOOST y
capas sintetizadas); no tocan el kit, el mapa MIDI ni la afinación / volumen / decay de cada cuerpo.

**Mapa MIDI:** por defecto Superior Drummer 3; también General MIDI y el mapa propio del kit. Las notas que
llegan y no suenan en el mapa elegido aparecen en rojo al pie de la ventana.

## Arquitectura

```
Source/
  Streaming/   Lectura del disco: precarga, anillos lock-free, hilos lectores
  Parsing/     SFZ, DrumGizmo, carga de kits en segundo plano
  Core/        Modelo del kit, cuerpos de la batería, mapas MIDI, canales
  Engine/      Voces, polifonía y chokes, remuestreo, canales con EQ / comp / saturador / reverb
  GUI/         Páginas KIT (batería, articulaciones, sonido del cuerpo) y MIXER (canales, channel strip, buses)
Tests/         Tests de cada capa
Tools/         KitProbe y Snapshot
```

Licencia: GNU GPLv3. Componentes de terceros en [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).
