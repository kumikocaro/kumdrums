Batería virtual gratis y de código abierto: VST3 / AU / Standalone para **Windows** (x64) y **macOS** (Apple Silicon e Intel, macOS 12 o más nuevo).

Lee kits **SFZ** y **DrumGizmo** desde el disco en tiempo real, tiene mixer con canales por pieza y buses Directos / Overheads / Room, y un kit builder para armar la batería con piezas de distintos kits. El botón **KITS** descarga e instala kits gratis (DRSKit, MuldjordKit, Aasimonster, CrocellKit, Naked Drums y más).

## Descargar

| Sistema | Archivo |
|---|---|
| Windows 10 / 11 (64 bits) | `KumDrums-Windows.zip` |
| macOS 12+ (Apple Silicon e Intel) | `KumDrums-Mac.zip` |

## Instalar

**Windows**
1. Copiá `KumDrums.vst3` a `C:\Program Files\Common Files\VST3\`.
2. En el DAW, volvé a escanear los plugins (Reaper: Options > Preferences > Plug-ins > VST > Re-scan).
3. Si Windows avisa "editor desconocido": *Más información* > *Ejecutar de todos modos*.

**macOS**
1. Copiá `KumDrums.vst3` a `~/Library/Audio/Plug-Ins/VST3/` y `KumDrums.component` a `~/Library/Audio/Plug-Ins/Components/`.
2. El plugin no está firmado por Apple, así que macOS lo bloquea. Habilitalo desde la Terminal:
   ```
   xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/KumDrums.vst3
   xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/KumDrums.component
   ```
3. Reiniciá el DAW.

Los kits van en la carpeta `Música/KumDrums/Kits` de tu usuario.

Licencia GPLv3. Hecho con JUCE 8 (AGPLv3).
