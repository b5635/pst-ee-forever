// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/menu/menu_title.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "core/log.h"
#include "core/live_options.h"
#include "core/tick.h"
#include "engine/hires_tiles.h"
#include "engine/lua.h"
#include "engine/menu.h"
#include "engine/sprites.h"
#include "modules/dev/lua_bridge.h"
#include "modules/menu/bio_picture.h"
#include "modules/menu/level_icon.h"
#include "modules/menu/reveal_menu.h"
#include "modules/menu/save_search.h"
#include "modules/mp/mp_home.h"
#include "platform/files.h"
#include "platform/platform.h"

namespace pstf::menu {

void InstallMenuTitle(const IniMap& ini) {
  if (!IniBool(ini, "menu.title", false)) {
    Log("menu: title disabled in ini");
    return;
  }
  const std::wstring dir = plat::GameDir().wstring() + L"\\pst_forever\\assets\\menu\\";
  // Both or nothing: a STARTBG.MOS without its page would leave a hole in the picture.
  for (const wchar_t* f : {L"STARTBG.MOS", L"MOS9500.PVRZ"}) {
    if (!plat::Exists(dir + f)) {
      Log("menu: %ls is missing in pst_forever\\assets\\menu; the game's own title stays", f);
      return;
    }
  }
  if (!engine::InstallHiresFolder("pstf_menu", "install:/pst_forever/assets/menu")) return;
  Log("menu: title on (STARTBG.MOS, MOS9500.PVRZ)");
}

namespace {

std::string RevealTransform(const std::string& ui) {
  bool added = false;
  std::string out = AddRevealPush(ui, &added);
  Log("menu: Reveal details button %s", added ? "added above the bottom bar's right end"
                                               : "NOT added (WORLD_ACTIONBAR differs: another UI mod?)");
  return out;
}

void LiveReveal(std::string_view, int v) { engine::LuaDoString(v ? "PSTF_REVEAL = 1" : "PSTF_REVEAL = 0"); }

// PSTF_SpriteBestiary(id) -> the bestiary index of the creature's animation (-1: none, or not readable).
int __cdecl LuaSpriteBestiary(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  engine::SpriteInfo s;
  const bool ok = id >= 0 && engine::HudAvailable() && engine::GetSprite(id, &s);
  engine::LuaPushNumber(L, ok ? s.bestiary : -1);
  return 1;
}

// Keeps PSTF_BIOPIC on the stack while the Biography window is (bio_picture.h pstfBioTick).
void BioTick(uint64_t) {
  const std::string err = engine::LuaDoString("if pstfBioTick then pstfBioTick() end");
  static int reported = 0;
  if (!err.empty() && reported++ < 5) Log("menu: biography picture update failed: %s", err.c_str());
}

void LiveBioPicture(std::string_view, int v) { engine::LuaDoString(v ? "PSTF_BIOPIC = 1" : "PSTF_BIOPIC = 0"); }

std::string LevelIconTransform(const std::string& ui) {
  bool ok = false;
  std::string why;
  std::string out = AddLevelIcon(ui, &ok, &why);
  Log("menu: level-up icon %s: %s", ok ? "can go in the portrait's corner" : "stays where it is", why.c_str());
  return out;
}

void LiveLevelIcon(std::string_view, int v) { engine::LuaDoString(v ? "PSTF_LVLTOP = 1" : "PSTF_LVLTOP = 0"); }

bool g_save_search_menus = false;  // the LOAD/SAVE transform ran at the start (the band exists)

std::string SaveSearchTransform(const std::string& ui) {
  std::string why, done;
  std::string out = AddSaveSearch(ui, &why, &done);
  g_save_search_menus = g_save_search_menus || !done.empty();
  Log("menu: save search box %s%s%s", done.empty() ? "NOT added" : ("added to " + done).c_str(), why.empty() ? "" : ": ",
      why.c_str());
  return out;
}

void LiveSaveSearch(std::string_view, int v) {
  if (v && !g_save_search_menus) return LiveFailed();  // off at the start: the menus have no band until the next start
  engine::LuaDoString(v ? "PSTF_SAVEFIND = 1" : "PSTF_SAVEFIND = 0");
}

void LiveSaveScroll(std::string_view, int v) {
  if (v && !g_save_search_menus) return LiveFailed();  // the lists have no scroll function until the next start
  engine::LuaDoString(v ? "PSTF_SAVESCROLL = 1" : "PSTF_SAVESCROLL = 0");
}

std::string SaveSearchPath() { return std::string(DataDir()) + plat::kSep + "save_search.txt"; }

// PSTF_SaveFold(text) -> the text in lower case (save_search.h FoldCase).
int __cdecl LuaSaveFold(engine::LuaState* L) {
  engine::LuaPushString(L, FoldCase(engine::LuaStringArg(L, 1)).c_str());
  return 1;
}

// PSTF_SaveSearch(menu) -> text, sort, place in the list (px, 0 or less) as last kept; PSTF_SaveSearch(menu, text, sort[, place])
// keeps them (save_search.txt; no place = the kept one stays).
int __cdecl LuaSaveSearch(engine::LuaState* L) {
  const std::string menu = engine::LuaStringArg(L, 1);
  std::string file;
  {
    std::ifstream f(plat::Local(SaveSearchPath()), std::ios::binary);
    std::ostringstream ss;
    ss << f.rdbuf();
    file = ss.str();
  }
  auto all = ParseSaveSearches(file);
  if (engine::LuaTop(L) >= 3) {
    const int top = static_cast<int>(engine::LuaNumberArg(L, 4, all[menu].top));
    all[menu] = {static_cast<int>(engine::LuaNumberArg(L, 3, 0)), engine::LuaStringArg(L, 2), top};
    std::ofstream f(plat::Local(SaveSearchPath()), std::ios::binary | std::ios::trunc);
    f << FormatSaveSearches(all);
    if (!f) Log("menu: save search: %s could not be written", SaveSearchPath().c_str());
    return 0;
  }
  const auto it = all.find(menu);
  engine::LuaPushString(L, it == all.end() ? "" : it->second.text.c_str());
  engine::LuaPushNumber(L, it == all.end() ? 0 : it->second.sort);
  engine::LuaPushNumber(L, it == all.end() ? 0 : it->second.top);
  return 3;
}

// PSTF_SaveTime(folder name) -> when the save was written (seconds, only for comparing; 0 = not found). Looks in the
// game's save and mpsave folders of its user folder (engine.lua's engine_name).
int __cdecl LuaSaveTime(engine::LuaState* L) {
  static std::filesystem::path home;
  static bool looked = false;
  if (!looked) {
    looked = true;
    std::ifstream f(plat::Local(plat::GameDir() / "engine.lua"), std::ios::binary);
    std::ostringstream ss;
    ss << f.rdbuf();
    const std::string name = mp::EngineName(ss.str());
    if (!name.empty()) home = plat::UserDir(name);
    Log("menu: save search: save folders under %s", home.empty() ? "(unknown)" : home.u8string().c_str());
  }
  const std::string folder = engine::LuaStringArg(L, 1);
  double t = 0;
  if (!home.empty() && !folder.empty() && folder.find_first_of("/\\:") == std::string::npos && folder.find("..") == std::string::npos) {
    for (const char* sub : {"save", "mpsave"}) {
      const std::filesystem::path dir = home / sub / std::filesystem::u8path(folder);
      for (const std::filesystem::path& p0 : {dir / "BALDUR.GAM", dir}) {
        std::error_code e;
        const std::filesystem::path p = plat::LocalAnyCase(p0);
        const auto w = std::filesystem::last_write_time(p, e);
        if (e) continue;
        t = static_cast<double>(std::chrono::duration_cast<std::chrono::seconds>(w.time_since_epoch()).count());
        break;
      }
      if (t != 0) break;
    }
  }
  engine::LuaPushNumber(L, t);
  return 1;
}

}  // namespace

void InstallSaveSearch(const IniMap& ini) {
  const bool on = IniBool(ini, "menu.save_search", false);
  if (!on) {  // the list gives up room for the band: only when it is on at the start (the panel: next start)
    Log("menu: save search disabled in ini");
    if (IniBool(ini, "menu.ingame_options", false)) {
      RegisterLive("menu.save_search", &LiveSaveSearch);
      RegisterLive("menu.save_scroll", &LiveSaveScroll);
    }
    return;
  }
  if (!engine::LuaApiAvailable() || !engine::InstallMenuHook()) {
    Log("menu: Lua/menu functions differ from the manifest; no save search");
    return;
  }
  dev::AddLuaFunction("PSTF_SaveFold", &LuaSaveFold);
  dev::AddLuaFunction("PSTF_SaveSearch", &LuaSaveSearch);
  dev::AddLuaFunction("PSTF_SaveTime", &LuaSaveTime);
  engine::AddMenuText(SaveSearchLua(on, IniBool(ini, "menu.save_scroll", false)));
  engine::AddMenuTransform(&SaveSearchTransform);
  RegisterLive("menu.save_search", &LiveSaveSearch);
  RegisterLive("menu.save_scroll", &LiveSaveScroll);
}

void InstallRevealButton(const IniMap& ini) {
  const bool on = IniBool(ini, "menu.reveal_button", false);
  if (!on && !IniBool(ini, "menu.ingame_options", false)) {  // with the options panel it is made ready, hidden
    Log("menu: Reveal details button disabled in ini");
    return;
  }
  if (!engine::LuaApiAvailable() || !engine::InstallMenuHook()) {
    Log("menu: Lua/menu functions differ from the manifest; no Reveal details button");
    return;
  }
  engine::AddMenuText(RevealMenu(on));
  engine::AddMenuTransform(&RevealTransform);
  RegisterLive("menu.reveal_button", &LiveReveal);
}

void InstallBioPicture(const IniMap& ini) {
  const bool on = IniBool(ini, "menu.bio_picture", false);
  if (!on && !IniBool(ini, "menu.ingame_options", false)) {  // with the options panel it is made ready, hidden
    Log("menu: biography picture disabled in ini");
    return;
  }
  if (!engine::LuaApiAvailable() || !engine::InstallMenuHook()) {
    Log("menu: Lua/menu functions differ from the manifest; no biography picture");
    return;
  }
  if (!engine::HudAvailable()) Log("menu: biography picture: sprite reads differ from the manifest; pictures found by name only");
  dev::AddLuaFunction("PSTF_SpriteBestiary", &LuaSpriteBestiary);
  if (!AddTickHandler(&BioTick, "bio picture")) return;
  engine::AddMenuText(BioPictureMenu(on));
  RegisterLive("menu.bio_picture", &LiveBioPicture);
  Log("menu: biography picture %s (the member's bestiary picture beside the Biography window)", on ? "on" : "off");
}

void InstallLevelIcon(const IniMap& ini) {
  const bool on = IniBool(ini, "menu.level_up_corner", false);
  if (!on && !IniBool(ini, "menu.ingame_options", false)) {  // with the options panel it is made ready, switched off
    Log("menu: level-up icon in the portrait's corner disabled in ini");
    return;
  }
  if (!engine::LuaApiAvailable() || !engine::InstallMenuHook()) {
    Log("menu: Lua/menu functions differ from the manifest; the level-up icon stays where it is");
    return;
  }
  engine::AddMenuText(LevelIconLua(on));
  engine::AddMenuTransform(&LevelIconTransform);
  RegisterLive("menu.level_up_corner", &LiveLevelIcon);
}

}  // namespace pstf::menu
