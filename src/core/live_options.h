// SPDX-License-Identifier: GPL-2.0-or-later
// Settings a module can change while the game runs. A module registers a setter for an ini id; the in-game options
// panel calls it when the player changes the value. An id with no setter is saved to the ini and takes effect at the
// next start. A setting that is off at the start has no hooks yet: its setter installs them the first time it is
// switched on (so everything off is still the plain game), and calls LiveFailed when that does not work.
#pragma once
#include <string>
#include <string_view>

namespace pstf {

// Gets the whole id, so one setter can serve a module's many keys.
using LiveSetter = void (*)(std::string_view id, int value);

// Same id twice: the later setter wins. Call from the game thread (module install).
void RegisterLive(const char* id, LiveSetter fn);
bool IsLive(std::string_view id);
// Calls the setter (game thread). False = no setter for this id, or the setter called LiveFailed.
bool ApplyLive(std::string_view id, int value);
// For a setter that could not apply the value now (a hook that did not go in): the value waits for the next start.
void LiveFailed();
size_t LiveCount();

}  // namespace pstf
