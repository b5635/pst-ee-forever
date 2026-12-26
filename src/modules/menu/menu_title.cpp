// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/menu/menu_title.h"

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

}  // namespace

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
