// SPDX-License-Identifier: GPL-2.0-or-later
// Loads the player's language at start (Windows file reads; the rules are core/text.h). Shared by the DLL and the
// options window: <game>\pst_forever\lang\<code>\strings.tra, the code from [text] language or the game's Baldur.lua.
#pragma once
#include <string>
#include <vector>

namespace pstf {

struct LanguageLoad {
  std::string lang;                 // what Tr() now answers in ("en_US": the built-in texts)
  std::string game;                 // the game's language from Baldur.lua ("" = not found)
  std::string setting;              // [text] language as read
  std::vector<std::string> folders; // language folders found
  size_t texts = 0;                 // texts the language file replaces
  std::vector<std::string> notes;   // parse errors and refused keys, one line each
  std::string Line() const;         // one log line: "text: de_DE (game de_DE, setting auto): 812 texts, 2 notes"
};

// `game_dir` = the folder with Torment.exe; `setting` = [text] language; `baldur_lua` = its text ("" = none);
// `schema` = the shipped pst_forever.ini (core/text.h SetIniSchema).
LanguageLoad LoadLanguage(const std::wstring& game_dir, const std::string& setting, const std::string& baldur_lua,
                          const std::string& schema);

// The game's Baldur.lua as this process finds it (env PSTF_BALDUR_LUA, then Documents\Planescape Torment -
// Enhanced Edition\Baldur.lua); "" when there is none.
std::string ReadGameBaldurLua();

}  // namespace pstf
