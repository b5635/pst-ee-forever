// SPDX-License-Identifier: GPL-2.0-or-later
// Settings a module can change while the game runs. A module registers a setter for an ini id once it is
// installed (only for settings whose hooks are in place); the in-game options panel calls it when the player
// changes the value. An id with no setter is saved to the ini and takes effect at the next start.
#pragma once
#include <string>
#include <string_view>

namespace pstf {

// Gets the whole id, so one setter can serve a module's many keys.
using LiveSetter = void (*)(std::string_view id, int value);

// Same id twice: the later setter wins. Call from the game thread (module install).
void RegisterLive(const char* id, LiveSetter fn);
bool IsLive(std::string_view id);
// Calls the setter (game thread). False = no setter for this id.
bool ApplyLive(std::string_view id, int value);
size_t LiveCount();

}  // namespace pstf
