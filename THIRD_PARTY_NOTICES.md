# Componentes de terceros

KumDrums se distribuye bajo la **GNU General Public License v3** (ver `LICENSE`).
Incluye o usa estos componentes, cada uno con su propia licencia:

| Componente | Uso en KumDrums | Licencia |
|---|---|---|
| [JUCE 8](https://juce.com) | Framework de audio y de interfaz, formatos VST3 / AU / Standalone, lectura de WAV / AIFF / FLAC | AGPLv3 (opción de código abierto de JUCE) |
| VST3 SDK (incluido en JUCE) | Formato de plugin VST3 | Licencia del SDK de Steinberg (incluida en JUCE) |

VST es una marca comercial de Steinberg Media Technologies GmbH.
Superior Drummer es una marca comercial de Toontrack Music AB. KumDrums no está asociado a Toontrack:
solo entiende la numeración de notas de su mapa MIDI para poder tocar archivos escritos para él.
La tabla de notas sale de una referencia publicada por la comunidad
([Studio One drum maps](https://github.com/chad-ramos/studio-one-drum-maps)), no de material de Toontrack.

## Tipografías de la interfaz

Las mismas que KumAmp.

- **Jost** — Copyright 2020 The Jost Project Authors (https://github.com/indestructible-type/Jost). SIL Open Font License 1.1, ver [`Resources/Fonts/OFL-Jost.txt`](Resources/Fonts/OFL-Jost.txt). Se incluyen instancias estáticas (pesos 400, 650 y 850) del subconjunto latino.
- **IBM Plex Mono** — Copyright 2017 IBM Corp. SIL Open Font License 1.1, ver [`Resources/Fonts/OFL-IBMPlexMono.txt`](Resources/Fonts/OFL-IBMPlexMono.txt). Se incluyen los pesos 400 y 500 del subconjunto latino.

## Kits de batería

KumDrums no incluye muestras. Abre kits SFZ y DrumGizmo que cada persona descarga aparte, y cada kit
tiene la licencia de su autor. Por ejemplo, los kits de [drumgizmo.org](https://drumgizmo.org)
(DRSKit, CrocellKit, MuldjordKit, The Aasimonster...) son Creative Commons Attribution 4.0:
si se usan en una producción, hay que acreditarlos ("Drum samples provided by DrumGizmo.org").
[Naked Drums](https://sfzinstruments.github.io/drums/naked_drums) de Wilkinson Audio (versión SFZ de
[SFZ Instruments](https://github.com/sfzinstruments/WilkinsonAudio.NakedDrums)) también es Creative Commons
Attribution 4.0: hay que acreditar a Wilkinson Audio.

El EQ paramétrico de cada canal (diseño de bandas, biquads RBJ, analizador y escucha de banda) está portado de
KumAmp, del mismo autor y con la misma licencia (GPLv3).
