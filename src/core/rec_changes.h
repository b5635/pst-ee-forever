// SPDX-License-Identifier: GPL-2.0-or-later
// Recommended settings a build changed (pure). A player whose ini still has the old recommendation keeps it, and
// both options windows offer the new one once: take it, or keep theirs and never be asked about it again. The
// answers live in pst_forever\config_tool.ini ([ui] rec_answered), shared by the options window and the game.
#pragma once
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "core/ini_doc.h"
#include "core/text_en.h"

namespace pstf {

struct RecChange {
  const char* id;    // ini id
  const char* old;   // the value we used to ship
  const char* unit;  // "%", ... after both numbers
  T why;             // one sentence for the player
};
// New change of a shipped default: a row here (ini_doc.cpp kOldDefaults is for values that must not stay, like one
// that crashed the game).
const std::vector<RecChange>& RecChanges();

struct RecOffer {
  std::string id, name;  // name = what the windows call the setting
  std::string value;     // the new recommendation, as the ini takes it
  std::string head;      // "New recommended setting: ..."
  std::string why;
  std::string mark;      // what AddAnswer remembers: id=value, so a later change of the same setting asks again
};

// The changes to offer: the ini still has the old value and the player has not answered. `get` gives an ini id's
// value, `answered` the list from config_tool.ini.
std::vector<RecOffer> RecOffers(const std::vector<RecChange>& changes, const std::vector<IniEntry>& entries,
                                const std::function<std::string(const std::string&)>& get, std::string_view answered);

// The list with `mark` in it (once).
std::string AddAnswer(std::string_view list, std::string_view mark);
bool HasAnswer(std::string_view list, std::string_view mark);
// The mark of a setting the player changed by hand ("" = no change is listed for it): that is an answer too.
std::string MarkFor(const std::vector<RecChange>& changes, const std::vector<IniEntry>& entries, std::string_view id);

}  // namespace pstf
