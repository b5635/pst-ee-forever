// SPDX-License-Identifier: GPL-2.0-or-later
// Text numbers of our own: CTlkTable::Fetch answers them from us, so an item file of ours can have a name and a description
// without an entry in the player's dialog.tlk, and a creature file of ours spoken lines.
#pragma once
#include <cstdint>

namespace pstf::engine {

// fn(number) = the text for it and the WAV that goes with it (both kept by the caller, sound nullptr = none); text nullptr = not
// ours: the engine's own answer.
struct OwnText {
  const char* text = nullptr;
  const char* sound = nullptr;
};
using OwnTextFn = OwnText (*)(uint32_t number);
bool InstallOwnText(OwnTextFn fn);

}  // namespace pstf::engine
