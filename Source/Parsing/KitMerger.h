#pragma once

#include "IKitParser.h"
#include "Core/KitRecipe.h"

namespace kumdrums
{

/**
    Builds the kit of a recipe: parses the base kit and every kit a slot
    takes pieces from, then merges them into one KitModel with a single
    SamplePool (no audio is read here, like the parsers).

    - Every instrument goes to the mixer channel its name gives it; a slot's
      instruments come from its source kit, the rest from the base kit.
    - Each kit keeps its own mics (its overheads and room hear its pieces).
    - Choke groups of each kit stay separate (offset per source kit).
    - Notes: the base kit's notes win; another kit's instruments keep their
      notes when free, otherwise take a free one (the Superior Drummer and
      GM maps find instruments by name, so this only affects the "Kit" map).
    - A slot whose kit lacks that piece (or fails to parse) keeps the base
      kit's, with a warning.
*/
ParseResult buildKit (const KitRecipe& recipe, const ParseOptions& options = {});

} // namespace kumdrums
