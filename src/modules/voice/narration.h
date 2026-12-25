// SPDX-License-Identifier: GPL-2.0-or-later
// Read-aloud panel ([voice] narration): a new journal entry or bestiary entry (a creature or companion learned, or
// its text grown) is read out a few seconds later in a small panel with its title, picture and text, which the
// player can drag (the place is kept), pause, look ahead in, skip or close. Entries that come while one is read wait
// in line ("+N"). Dialogues, fights, area changes, cinematics, menu screens and the mod's other voices hold it; it
// goes on where it stopped. In a dialogue, a cinematic or a fight (a turn-based one too) the panel is hidden as well,
// and comes back as it was when the hold ends. Audio: the same VT<strref>.WAV files as the screen-text voices; an entry without one is
// not read. Queue rules: narration_queue.h; the Lua (detection, panel): narration.cpp.
#pragma once
#include <cstdint>
#include <string>

#include "core/ini.h"

namespace pstf::voice {

// The Lua updateJournalEntry (UTIL.LUA) is called by the engine for a new entry (CGameJournal::AddEntry, the one that
// says "Journal updated"), by the engine for every saved entry while a game loads (not on the world screen), and by
// BGEE.LUA's onSetGlobal for the Quests tab whenever a quest variable is set (also for every variable a load sets).
// Only the first kind is read: on the world screen, not from onSetGlobal, and not a player's own note.
inline bool IsNewJournalEntry(bool world, bool from_set_global, bool user_note) {
  return world && !from_set_global && !user_note;
}

void InstallNarration(const IniMap& ini);
bool NarrationInstalled();  // its Lua needs the Lua bridge

// The mod's other voices on the narration channel call this before they play: the panel's voice stops and keeps its
// place, and goes on when the channel is free again. `why` goes into the log.
void NarrationYield(const char* why);

// The read-aloud panel's Lua chunk and menu (narration_lua.cpp, pure text).
std::string NarrationLua(bool journal, bool bestiary);

}  // namespace pstf::voice
