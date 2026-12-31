// SPDX-License-Identifier: GPL-2.0-or-later
// The options tool's model: the ini (schema = the shipped ini), Baldur.lua rows, and what is installed.
// No window code here; main.cpp (command line) and ui.cpp (window) both use it.
#pragma once
#include <windows.h>

#include <string>
#include <string_view>
#include <vector>

#include "core/ini_doc.h"
#include "core/rec_changes.h"
#include "core/install_check.h"
#include "core/text_en.h"

namespace cfg {

using pstf::IniKind;

struct Row {
  std::string section;      // ini section ("game" for Baldur.lua rows)
  std::string key;          // ini key, or the Baldur.lua key
  std::string lua_section;  // Baldur.lua section ("" = ini row)
  std::string help;
  IniKind kind = IniKind::Text;
  std::string def, value, saved;  // def = shipped default (Baldur.lua rows: our recommendation)
  std::string unset = "0";  // Baldur.lua rows: the engine's value with no line there
  bool available = true;
  std::string Id() const { return lua_section.empty() ? section + "." + key : "lua:" + lua_section + "/" + key; }
};

struct LuaOption {
  const char* section;
  const char* key;
  const char* recommended;
  const char* unset;  // what the engine takes when Baldur.lua has no such line
  pstf::T help;  // core/text_en.h
};
extern const LuaOption kLuaOptions[];
extern const size_t kLuaOptionCount;

extern std::wstring g_game, g_ini, g_lua;
extern std::string g_tmpl, g_user_ini_text, g_lua_text;
extern bool g_lua_found;
extern std::vector<Row> g_rows;
extern bool g_wasd_want;  // staged: the recommended key bindings on/off, written by SaveModel

#ifdef _WIN32
constexpr wchar_t kGameExe[] = L"Torment.exe", kToolExe[] = L"pst_forever_config.exe";
#else
constexpr wchar_t kGameExe[] = L"Torment", kToolExe[] = L"pst_forever_config";
#endif

std::wstring W(std::string_view s);
std::string U8(std::wstring_view w);
bool ReadText(const std::wstring& path, std::string* out);
bool WriteFileAtomic(const std::wstring& path, const std::string& text);

bool LoadTemplate();
std::wstring ExeDir();
// Baldur.lua: the first of core/lua_locate's candidates that exists (env PSTF_BALDUR_LUA, the path picked in the
// window / --lua-path, Documents, Proton/Wine prefixes, any compatdata\<id> of the game's Steam library), else the
// Documents one. Needs g_game.
std::wstring FindBaldurLua();
// Use `path` (a file or its folder) from now on: kept in config_tool.ini, the game rows read again. false = not readable.
bool UseBaldurLua(const std::wstring& path);
bool GameRunning();
void LoadModel();
bool Dirty();
bool WasdApplied();                   // what Baldur.lua has now
bool SaveModel(std::wstring* err);    // both files (+ keymap if staged); *err names what failed
bool ApplyKeymapToLua(std::wstring* err);
Row* FindRow(std::string_view section, std::string_view key, bool lua);
Row* FindById(std::string_view id);  // "section.key" or "lua:Section/Key"
std::string ShowValue(const Row& r, const std::string& v);

// ---- what is installed ----
struct Install {
  pstf::ExeKind exe = pstf::ExeKind::Supported;
  bool eeex = false;
  size_t baked = 0;      // lit area folders
  int hd_areas = 0;      // .TIS files in assets\hires
  int hd_sprites = 0, hd_effects = 0, hd_anims = 0, hd_portraits = 0;  // files in the matching folder
  int voice_files = 0;   // VT*.WAV in override (PST Revoiced), capped
  bool operator==(const Install& o) const {
    return exe == o.exe && eeex == o.eeex && baked == o.baked && hd_areas == o.hd_areas && hd_sprites == o.hd_sprites &&
           hd_effects == o.hd_effects && hd_anims == o.hd_anims && hd_portraits == o.hd_portraits && voice_files == o.voice_files;
  }
};
extern Install g_inst;
extern std::string g_inst_time;  // when the install was last checked ("YYYY-MM-DD HH:MM")
// What is installed, read at every start. Only the answer about Torment.exe (its hash is the slow part) is kept in
// config_tool.ini until the exe changes or force = true (the Recheck button, --check). The downloads must never come from
// there: they get unzipped after the window's first run, and it went on saying "not installed".
void ProbeInstall(bool force = false);
// The downloads and loaders alone (a few ms); true = something changed. The window asks again when it comes to the front.
bool ProbeFiles();
std::vector<std::string> CurrentWarnings();
// Changed recommendations this player has not answered (core/rec_changes.h), by the values in the window now.
std::vector<pstf::RecOffer> CurrentOffers();
void AnswerOffer(const std::string& mark);  // never offered again

// ---- the tool's own small settings (pst_forever\config_tool.ini) ----
std::string UiGet(const char* key, const char* fallback);
void UiSet(const char* key, const char* value);

}  // namespace cfg
