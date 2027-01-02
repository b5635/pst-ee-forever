// SPDX-License-Identifier: GPL-2.0-or-later
// The mod's modules in the order they go in: one list for both games (core/init.cpp, linux/init_linux.cpp).
#include "core/modules.h"

#include "core/log.h"
#include "core/text_load.h"
#include "modules/atmosphere/atmosphere_module.h"
#include "modules/cinematic/cinematic_module.h"
#include "modules/dev/autoload.h"
#include "modules/dev/input_probe.h"
#include "engine/engine_fixes.h"
#include "engine/floater_owner.h"
#include "engine/object_ids.h"
#include "engine/occlusion.h"
#include "engine/walls.h"
#include "modules/dlgroll/dlgroll_module.h"
#include "modules/gameplay/foe_items_module.h"
#include "modules/gameplay/gameplay_module.h"
#include "modules/locks/locks_module.h"
#include "modules/lighting/lighting_module.h"
#include "modules/deaths/deaths_module.h"
#include "modules/gore/gore_module.h"
#include "modules/hires/hires_module.h"
#include "modules/menu/menu_title.h"
#include "modules/dev/remote.h"
#include "modules/chargen/chargen_module.h"
#include "modules/mp/mp_module.h"
#include "modules/net/net_bus.h"
#include "modules/net/spell_sync.h"
#include "modules/options/options_module.h"
#include "modules/party/party_module.h"
#include "modules/smooth/smooth_module.h"
#include "modules/sound/sound_module.h"
#include "modules/sound/surround.h"
#include "modules/statusfx/statusfx_module.h"
#include "modules/tbc/tbc_module.h"
#include "modules/dev/lua_bridge.h"
#include "core/perf.h"
#include "modules/voice/examine_voice.h"
#include "modules/voice/narration.h"
#include "modules/spellarea/spell_area_module.h"
#include "modules/voice/text_voice.h"
#include "modules/voice/voice_speed.h"
#include "modules/worldtext/world_text.h"
#include "platform/platform.h"

namespace pstf {

void InstallModules(const IniMap& ini) {
  {  // the player's language for every text we show (core/text.h): before any module builds its menus
    const auto it = ini.find("text.language");
    const LanguageLoad lang = LoadLanguage(plat::GameDir().wstring(),
                                                       it == ini.end() ? "auto" : it->second,
                                                       ReadGameBaldurLua(), plat::EmbeddedIni());
    Log("%s", lang.Line().c_str());
    for (const std::string& n : lang.notes) Log("text: %s", n.c_str());
  }
  sound::InstallSurround(ini);  // before anything asks OpenAL for a function; changes no engine code
  party::InstallParty(ini);  // first: it rewrites engine code other modules check
  engine::InstallFloaterOwnerFix();  // an engine crash, no switch
  if (IniBool(ini, "voice.examine", false)) {
    voice::InstallExamineVoice();
  } else {
    Log("voice: examine voice disabled in ini");
  }
  if (IniBool(ini, "voice.cut", false)) {
    voice::InstallVoiceCuts();
  } else {
    Log("voice: voice cuts disabled in ini");
  }
  voice::RegisterVoiceProbes();
  voice::InstallTextVoice(ini);
  voice::InstallNarration(ini);
  sound::InstallSound(ini);
  voice::InstallVoiceSpeed(ini);  // after surround and the sound module: it builds on their OpenAL and their AddSound hook
  // The tbc HUD and End Turn button call PSTF_* functions, so tbc needs the Lua bridge too.
  if (IniBool(ini, "dev.lua", false) || IniBool(ini, "tbc.enabled", false) ||
      voice::TextVoiceInstalled() || voice::NarrationInstalled() || IniBool(ini, "smooth.interpolation", false) || IniBool(ini, "dialogue.rolls", false) ||
      IniBool(ini, "dialogue.show_locked", false) ||
      IniBool(ini, "menu.ingame_options", false) || IniBool(ini, "menu.bio_picture", false) || IniBool(ini, "menu.save_search", false) || IniBool(ini, "menu.wait_instead", false) || IniBool(ini, "party.enabled", false) ||
      IniBool(ini, "mp.enabled", false)) {
    dev::InstallLuaBridge();
  } else {
    Log("dev: Lua bridge disabled in ini");
  }
  dev::InstallAutoload(ini);
  dev::InstallRemote();  // env PSTF_CMD_DIR (tools\\mp): tests from the start screen on
  dev::RegisterInputProbe();
  engine::RegisterOcclusionProbes();  // creature occlusion map: gore and statusfx anchor to it
  engine::RegisterWallProbes();       // ... and are cut by the walls in front of their owner
  spellarea::RegisterSpellAreaProbes();
  worldtext::RegisterWorldTextProbes();
  perf::InstallProbe();
  smooth::InstallSmooth(ini);
  net::InstallNetBus(ini);  // before the modules that talk to the other PCs of a multiplayer game
  engine::InstallObjectIds();  // always; before the spells of other players, which listen on its hook
  tbc::InstallTbc(ini);
  net::InstallSpellSync(ini);
  gameplay::InstallGameplay(ini);
  foe::InstallFoeItems(ini);
  party::InstallPartyBar();  // after tbc: its BG3 layout takes the bar's portraits first
  atmosphere::InstallAtmosphere(ini);  // the lighting draws its air
  lighting::InstallLighting(ini);
  gore::InstallGore(ini);
  deaths::InstallDeaths(ini);  // after gore: its blood asks how a creature died
  statusfx::InstallStatusFx(ini);
  cinematic::InstallCinematic(ini);
  spellarea::InstallSpellArea(ini);
  dlgroll::InstallDialogueRolls(ini);
  locks::InstallLockRolls(ini);
  locks::InstallContainerColors(ini);
  hires::InstallHires(ini);
  engine::InstallMusicFix();    // always: an engine crash, no switch
  engine::InstallLinuxFixes();  // always: a bandage used on the inventory screen ran into one of them in single player
  menu::InstallMenuTitle(ini);
  menu::InstallRevealButton(ini);
  menu::InstallBioPicture(ini);
  menu::InstallLevelIcon(ini);  // after tbc and the party bar: they place the portraits
  menu::InstallSaveSearch(ini);  // after the party module: its save rows get the extra portraits first
  menu::InstallWait(ini);
  worldtext::InstallWorldText(ini);
  mp::InstallMultiplayer(ini);  // after the others: its UI.MENU edits run on their result
  chargen::InstallChargen(ini);
  options::InstallOptions(ini);  // last: the modules above register their live keys
}

}  // namespace pstf
