# KUMDRUMS // MANIFIESTO DEL PROYECTO

Ficha para publicar KumDrums en kumodev. Los datos salen del repositorio al 9 de noviembre de 2026.

**Versión en desarrollo: 0.1.0. Todavía no hay versión descargable.**

---

## 1. Identidad

| Dato | Valor |
|---|---|
| Nombre | KumDrums |
| Tipo | Batería virtual con lectura desde el disco, salidas múltiples y canales por cuerpo |
| Autor | Kumo Caro |
| Web | https://www.kumodev.com |
| Formatos | VST3, AU y aplicación independiente |
| Sistemas | macOS 12 o posterior (Apple Silicon). Intel y Windows: el proyecto está preparado, pero todavía no se compiló ni se probó en ellos |
| Licencia | Software libre, GNU GPLv3 |
| Tecnología | C++, JUCE 8 |

## 2. Enlaces

Pendientes: todavía no existen los repositorios públicos ni la página de descargas.
Siguiendo lo hecho con KumAmp, serían un repositorio de código y otro de descargas, con el botón
de descarga apuntando siempre a `releases/latest`.

## 3. Texto para la web

**Título:** KUMDRUMS

**Bajada:** Una batería entera, leída del disco, con cada cuerpo en su canal.

**Descripción corta:**
Batería virtual que abre kits SFZ y DrumGizmo y los toca desde el disco, sin llenar la memoria. Cada cuerpo tiene su canal con ecualizador, compresor, saturador y reverb, y el kit sale por Directos, Overheads y Room.

**Descripción larga:**
KumDrums carga kits multi-micrófono enormes sin ocupar toda la RAM: guarda el comienzo de cada golpe y lee el resto del disco mientras suena. Dibuja la batería vista desde arriba con los cuerpos del kit que cargues, para tocarla con el mouse y verla responder a tu MIDI. Entiende los mapas de General MIDI y de Superior Drummer 3, así que los grooves que ya tenés suenan sin reasignar notas. Cada cuerpo tiene su canal con EQ, compresor, saturador y envío a reverb, y los micrófonos de ambiente salen por sus propios buses. Es software libre y funciona dentro de tu DAW o por su cuenta.

## 4. Funciones

- Lectura desde el disco en tiempo real, con precarga ajustada a un presupuesto de memoria (256 MB por kit).
- Kits SFZ (capas de velocidad, round-robin, grupos de choke, `#define` / `#include`) y DrumGizmo (todos los micrófonos de cada golpe y elección automática del midimap).
- Tres salidas estéreo: Directos, Overheads y Room, con opción de mezclar todo en la principal.
- Mapas MIDI: Superior Drummer 3 (por defecto), General MIDI y el del kit. Cada nota va a la articulación más parecida del kit cargado, y las notas que no suenan se avisan en pantalla.
- Biblioteca de kits con descarga e instalación desde el plugin (kits gratuitos de drumgizmo.org y Naked Drums de Wilkinson Audio) y carga automática del kit por defecto.
- Sonido de cada cuerpo, como en un módulo de batería: afinación (±12 semitonos), volumen y decay, aplicados a todos sus micrófonos.
- Dos páginas: KIT (la batería y el sonido de cada cuerpo) y MIXER (la consola con los doce canales, los buses y la reverb).
- Doce canales por cuerpo (bombo, caja, hi-hat, cuatro toms, ride, dos crashes, platillos y percusión), cada uno con gate, EQ paramétrico de 8 bandas con analizador y escucha de banda (el de KumAmp), transient shaper, compresor, saturador, nivel, paneo, mute, solo y envío a reverb.
- Reverb compartida con tamaño, damping, ancho y retorno, con envíos desde cada canal y desde los buses de overheads y room.
- Master bus en la salida principal: EQ de tres bandas, compresor de bus con mezcla paralela, saturador, fader y limitador.
- Mute y solo por cuerpo, en todos sus micrófonos (directo, overheads y room).
- Kit builder: cada cuerpo (o el juego de toms / platos) puede salir de otro kit instalado.
- Refuerzo sintetizado de bombo (CLICK, SUB) y caja (CRACK, BODY) y BOOST de velocidad por cuerpo, todo sin samples.
- Gate y transient shaper por canal; EQ y compresor con mezcla paralela en los buses de overheads y room.
- Presets de mezcla (Modern metal, Crushed rooms, Dry and tight, Saturated, Natural rock).
- Polifonía con robo de voces y chokes con fundido (hi-hat abierto silenciado por el cerrado).
- Remuestreo automático cuando el kit está grabado a otra frecuencia que la sesión.
- Batería dibujada que se toca con el mouse (el centro suena más fuerte que el borde) y se ilumina con cada golpe.
- Arrastrar y soltar un kit sobre la ventana para cargarlo.

## 5. Kits

| Formato | Archivo que se abre | Notas |
|---|---|---|
| SFZ | `.sfz` | Salida por bus con `output=0/1/2`, `kumdrums_bus=direct\|oh\|room` o el nombre del micrófono. Las condiciones por CC y keyswitch toman su valor por defecto |
| DrumGizmo | `drumkit.xml` | Los micrófonos se asignan a cada bus según su nombre (OH, Amb, Room...) |

No trae muestras incluidas. Los kits que instala desde el plugin (drumgizmo.org y Naked Drums de Wilkinson Audio) son gratuitos y Creative Commons Attribution 4.0.

## 6. Avisos para la página de descarga

- **Es una versión de prueba.** Todavía no hay instaladores. Cuando los haya y no estén firmados, el sistema va a avisar al abrirlos, igual que con KumAmp.
- **Kits:** no vienen incluidos. Cada kit tiene la licencia de su autor; los de DrumGizmo piden crédito si se usan en una producción.
- **Superior Drummer 3:** KumDrums lee la numeración de notas de su mapa MIDI, pero no usa ni incluye sonidos de Toontrack.

## 7. Datos para integrarlo

```json
{
  "id": "kumdrums",
  "name": "KumDrums",
  "author": "Kumo Caro",
  "tagline": "Una batería entera, leída del disco, con cada cuerpo en su canal.",
  "summary": "Batería virtual que abre kits SFZ y DrumGizmo y los toca desde el disco, sin llenar la memoria. Cada cuerpo tiene su canal con ecualizador, compresor, saturador y reverb, y el kit sale por Directos, Overheads y Room.",
  "license": "GPL-3.0",
  "stack": ["C++", "JUCE 8"],
  "formats": ["VST3", "AU", "Standalone"],
  "platforms": [
    { "os": "macOS", "minimum": "12", "architectures": ["arm64"], "formats": ["VST3", "AU", "Standalone"] }
  ],
  "links": {
    "author": "https://www.kumodev.com"
  },
  "publishedVersion": null,
  "kitFormats": ["SFZ", "DrumGizmo"],
  "midiMaps": ["Kit", "General MIDI", "Superior Drummer 3"]
}
```

## 8. Créditos

Usa JUCE y el SDK de VST3. Tipografías Jost e IBM Plex Mono. La lista completa con sus licencias está en [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).
