// SPDX-License-Identifier: GPL-2.0-or-later
// A voice line decoded before it plays. The engine decodes a whole Ogg file on the game thread as it starts (a read-aloud
// journal entry: 12 to 17 ms, one visible jerk). Told about a line ahead, a thread reads and decodes it with the engine's
// own decoder, and the engine's decode of the same file becomes a copy. What plays, and when, stays the engine's.
#pragma once
#include <string>

namespace pstf::engine {

// Game thread. path = the loose file the engine will load. Cheap; does nothing when the engine's code differs.
void DecodeSoundAhead(const std::wstring& path);

struct SoundAheadStats {
  int decoded = 0, served = 0, missed = 0;  // files decoded ahead, handed over, Ogg files the engine decoded itself since
};
SoundAheadStats SoundAheadState();

}  // namespace pstf::engine
