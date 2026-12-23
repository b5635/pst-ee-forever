// SPDX-License-Identifier: GPL-2.0-or-later
// Chat lines over the speaker's head. PassCoop starts the engine's own "text over the head" action at once, but that
// action travels as a text number only: each window fills the words in from the last chat line it got. The number
// overtakes the chat line, so the other window showed the line before (the first one read "183 days 16 hours").
// We start the action kBarkDelayMs later. Both go the same way over the network, so the chat line is there first.
// A second line within that time takes the first one's words in every window.
// The chunk comes after mp_ui.menu and replaces its mpBarkEval; unit test test_mp.cpp, in game tools\mp\test_play.ps1 (M6).
#pragma once
#include <string>

namespace pstf::mp {

inline constexpr int kBarkDelayMs = 300;

// Without the backticks (the unit test runs it as it is).
inline std::string BarkLua() {
  return "local start = mpBarkEval\n"
         "local cue = mpPlayersCueOpacity\n"
         "mpBarkWaiting = {}\n"
         "mpBarkDelayMs = " + std::to_string(kBarkDelayMs) + "\n"
         "function mpBarkEval(action, slot)\n"
         "\tif mpBarkDelayMs <= 0 then return start(action, slot) end\n"
         "\ttable.insert(mpBarkWaiting, {at = Infinity_GetClockTicks() + mpBarkDelayMs, action = action, slot = slot})\n"
         "\treturn true, 'starts in '..mpBarkDelayMs..' ms'\n"
         "end\n"
         // asked for every drawn frame by the Players button on the world screen
         "function mpPlayersCueOpacity()\n"
         "\twhile mpBarkWaiting[1] and Infinity_GetClockTicks() >= mpBarkWaiting[1].at do\n"
         "\t\tlocal b = table.remove(mpBarkWaiting, 1)\n"
         "\t\tlocal ok, res = start(b.action, b.slot)\n"
         "\t\tif not ok then mpBarkNote(res) end\n"
         "\tend\n"
         "\treturn cue()\n"
         "end\n";
}

}  // namespace pstf::mp
