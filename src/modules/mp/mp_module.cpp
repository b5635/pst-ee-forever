// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/mp/mp_module.h"

#include <windows.h>
#include <shlobj.h>

#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

#include "core/config.h"
#include "core/log.h"
#include "core/patch.h"
#include "engine/menu.h"
#include "engine/party.h"
#include "engine/symbols.h"
#include "modules/mp/lobby_rows.h"
#include "modules/mp/mp_bark.h"
#include "modules/mp/mp_home.h"
#include "modules/mp/mp_hud.h"
#include "modules/mp/mp_menu.h"
#include "modules/mp/mp_patches.h"

namespace pstf::mp {
namespace {

bool g_installed = false;
bool g_have_ui = false;
std::string g_ui;  // pst_forever\mp\mp_ui.menu

const sym::Symbol* Find(uint32_t rva) {
  for (const auto& s : sym::kAll)
    if (s.rva == rva) return &s;
  return nullptr;
}

bool AllZero(uint32_t rva, size_t n) {
  const uint8_t* p = Va(rva);
  for (size_t i = 0; i < n; ++i)
    if (p[i] != 0) return false;
  return true;
}

// A whole-function rewrite: the manifest head checked, then `n` bytes written.
bool Rewrite(uint32_t rva, const uint8_t* bytes, size_t n, const char* what) {
  const sym::Symbol* s = Find(rva);
  if (!s || !CheckSymbol(*s) || !WriteBytesAt(rva, bytes, n)) {
    Log("mp: %s: not installed (the bytes differ)", what);
    return false;
  }
  Log("mp: %s installed", what);
  return true;
}

// A jump/call at a site into a routine in the zero tail of .text (both written; the cave must be empty).
bool SiteAndCave(uint32_t site, const uint8_t* site_new, size_t site_n, uint32_t cave, const uint8_t* code, size_t code_n,
                 const char* what) {
  const sym::Symbol* s = Find(site);
  if (cave + code_n > sym::kRvaMpCaveEnd || Rel32(site, cave) != ReadRel32(site_new)) {
    Log("mp: %s: internal error (the routine does not fit or the jump misses it)", what);
    return false;
  }
  if (!s || !CheckSymbol(*s)) {
    Log("mp: %s: not installed (the bytes at the site differ)", what);
    return false;
  }
  if (!AllZero(cave, code_n)) {
    Log("mp: %s: not installed (the space for its routine at %X is in use: another mod?)", what, cave);
    return false;
  }
  if (!WriteBytesAt(cave, code, code_n) || !WriteBytesAt(site, site_new, site_n)) {
    Log("mp: %s: write failed", what);
    return false;
  }
  Log("mp: %s installed", what);
  return true;
}

std::wstring GameDir() {
  wchar_t exe[MAX_PATH] = {};
  const std::wstring p(exe, GetModuleFileNameW(nullptr, exe, MAX_PATH));
  return p.substr(0, p.find_last_of(L'\\'));
}

bool ReadAll(const std::wstring& path, std::string* out) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return false;
  std::ostringstream ss;
  ss << f.rdbuf();
  *out = ss.str();
  return true;
}

// <home>\\mpsave\\default: a joining client saves the host's game there and the engine does not make missing folders.
void MakeSaveFolder() {
  std::string lua;
  ReadAll(GameDir() + L"\\engine.lua", &lua);
  const std::string name = EngineName(lua);
  wchar_t* docs = nullptr;
  std::wstring home;
  if (!name.empty() && SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &docs)))
    home = std::wstring(docs) + L"\\" + std::wstring(name.begin(), name.end());
  CoTaskMemFree(docs);
  if (home.empty()) {
    Log("mp: no user folder (engine.lua's engine_name): mpsave\\default not made, a joining player may fail to load");
    return;
  }
  const int r = SHCreateDirectoryExW(nullptr, (home + L"\\mpsave\\default").c_str(), nullptr);
  const bool there = r == ERROR_ALREADY_EXISTS || r == ERROR_FILE_EXISTS;
  Log("mp: %s\\mpsave\\default %s", name.c_str(), r == ERROR_SUCCESS ? "made" : there ? "is there" : "could not be made");
}

std::string Transform(const std::string& ui) {
  if (!g_have_ui) return ui;
  MenuEdit e = EditMenu(ui, true);
  static bool logged = false;  // the debug UI reload runs it again: one report per game
  if (!logged) {
    logged = true;
    for (const auto& d : e.done) Log("mp: UI.MENU: %s", d.c_str());
    for (const auto& d : e.skipped) Log("mp: UI.MENU: skipped %s", d.c_str());
  }
  const std::string t = AddPlayersButton(e.text);
  static bool said = false;
  if (!said) said = true, Log("mp: the Players button is %s", t.empty() ? "NOT on the options screen (no such screen)" : "on the options screen");
  return t.empty() ? e.text : t;
}

}  // namespace

bool Installed() { return g_installed; }

bool InstallMultiplayer(const IniMap& ini) {
  if (!IniBool(ini, "mp.enabled", false)) {
    Log("mp: multiplayer disabled in ini");
    return false;
  }
  if (!engine::BigParty()) Log("mp: the party has six slots here: a host with a bigger party cannot be joined");
  int ok = 0;
  ok += Rewrite(sym::kRvaMpResrefCompare, kMpResrefCompareNew, sizeof(kMpResrefCompareNew), "resref compare (NULL-safe)");
  ok += Rewrite(sym::kRvaMpResrefCopy, kMpResrefCopyNew, sizeof(kMpResrefCopyNew), "resref copy (NULL-safe)");
  ok += SiteAndCave(sym::kRvaMpAnimColorsSite, kMpAnimColorsSiteNew, sizeof(kMpAnimColorsSiteNew), sym::kRvaMpCaveColors,
                    kMpAnimColorsCave, sizeof(kMpAnimColorsCave), "animation colours on rebuild");
  ok += SiteAndCave(sym::kRvaMpBarkQueue, kMpBarkQueueNew, sizeof(kMpBarkQueueNew), sym::kRvaMpCaveBark, kMpBarkCave,
                    sizeof(kMpBarkCave), "chat barks at once");
  Log("mp: %d of 4 engine fixes in (the area-change guard is engine/floater_owner)", ok);

  if (ReadAll(GameDir() + L"\\pst_forever\\mp\\mp_ui.menu", &g_ui) && !g_ui.empty()) {
    g_have_ui = true;
    engine::AddMenuTransform(&Transform);
    if (engine::BigParty()) {
      std::string why;
      g_ui = LobbyLayout(g_ui, &why);
      if (why.empty()) Log("mp: the lobby has %d character rows", kLobbyRows);
      else Log("mp: the lobby keeps six character rows: %s", why.c_str());
    }
    HudEdit hud = MoveHud(g_ui);
    if (!hud.why.empty()) Log("mp: the world screen's bar: not changed: %s", hud.why.c_str());
    g_ui = std::move(hud.text);
    engine::AddMenuText(g_ui);
    engine::AddMenuText("`\n" + BarkLua() + HudLua() + "`\n");
    Log("mp: multiplayer screens added (%u bytes)", static_cast<unsigned>(g_ui.size()));
  } else {
    Log("mp: no pst_forever\\mp\\mp_ui.menu: engine fixes only (build it with tools\\mp\\build_mp_menu.ps1)");
  }
  MakeSaveFolder();
  g_installed = true;
  return true;
}

}  // namespace pstf::mp
