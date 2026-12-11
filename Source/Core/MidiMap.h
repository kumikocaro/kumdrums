#pragma once

#include "KitModel.h"

#include <array>

namespace kumdrums
{

/**
    How incoming MIDI notes are read.

    Kit: the kit's own mapping (its midimap.xml or SFZ keys).
    General MIDI / Superior Drummer 3: each note means a drum sound ("38 =
    snare centre", "22 = hi-hat closed edge"...) and is sent to the closest
    articulation the loaded kit has, so MIDI written for those maps plays
    any kit. Notes a map doesn't define keep the kit's own mapping.
*/
enum class MidiMapPreset : int
{
    Kit = 0,
    GeneralMidi = 1,
    SuperiorDrummer3 = 2
};

constexpr int numMidiMapPresets = 3;

const char* getMidiMapPresetName (MidiMapPreset preset);

/** note -> instrument index (-1 = silent). */
using NoteMap = std::array<int16_t, 128>;
using NoteMaps = std::array<NoteMap, numMidiMapPresets>;

NoteMap buildNoteMap (const KitModel& kit, MidiMapPreset preset);
NoteMaps buildAllNoteMaps (const KitModel& kit);

} // namespace kumdrums
