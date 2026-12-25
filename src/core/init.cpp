// SPDX-License-Identifier: GPL-2.0-or-later
// Core entry: called once by the version.dll loader on the main thread, before the CRT starts.
#include <windows.h>

#include "core/config.h"
#include "core/crashlog.h"
#include "core/log.h"
#include "core/text_load.h"
#include "core/version_guard.h"
#include "modules/atmosphere/atmosphere_module.h"
#include "modules/cinematic/cinematic_module.h"
#include "modules/dev/autoload.h"
#include "modules/dev/input_probe.h"
#include "engine/floater_owner.h"
#include "engine/occlusion.h"
#include "engine/walls.h"
#include "modules/dlgroll/dlgroll_module.h"
#include "modules/locks/locks_module.h"
#include "modules/lighting/lighting_module.h"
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
#include "modules/statusfx/statusfx_module.h"
#include "modules/tbc/tbc_module.h"
#include "modules/dev/lua_bridge.h"
#include "core/perf.h"
#include "modules/voice/examine_voice.h"
#include "modules/voice/narration.h"
#include "modules/spellarea/spell_area_module.h"
#include "modules/voice/text_voice.h"
#include "modules/worldtext/world_text.h"

extern "C" __declspec(dllexport) int __cdecl PSTF_Init() {
  static bool done = false;
  if (done) return 0;
  done = true;
  pstf::LogOpen();
  pstf::Log("pst_forever " __DATE__ " " __TIME__);
  pstf::InstallCrashLog();
  if (!pstf::IsSupportedExe()) return 1;
  pstf::LogOtherModules();
  const auto& ini = pstf::Config();
  {  // the player's language for every text we show (core/text.h): before any module builds its menus
    wchar_t exe[MAX_PATH] = {};
    const std::wstring path(exe, GetModuleFileNameW(nullptr, exe, MAX_PATH));
    const auto it = ini.find("text.language");
    const pstf::LanguageLoad lang = pstf::LoadLanguage(path.substr(0, path.find_last_of(L'\\')),
                                                       it == ini.end() ? "auto" : it->second,
                                                       pstf::ReadGameBaldurLua(), pstf::EmbeddedIni());
    pstf::Log("%s", lang.Line().c_str());
    for (const std::string& n : lang.notes) pstf::Log("text: %s", n.c_str());
  }
  pstf::party::InstallParty(ini);  // first: it rewrites engine code other modules check
  pstf::engine::InstallFloaterOwnerFix();  // an engine crash, no switch
  if (pstf::IniBool(ini, "voice.examine", false)) {
    pstf::voice::InstallExamineVoice();
  } else {
    pstf::Log("voice: examine voice disabled in ini");
  }
  if (pstf::IniBool(ini, "voice.cut", false)) {
    pstf::voice::InstallVoiceCuts();
  } else {
    pstf::Log("voice: voice cuts disabled in ini");
  }
  pstf::voice::RegisterVoiceProbes();
  pstf::voice::InstallTextVoice(ini);
  pstf::voice::InstallNarration(ini);
  pstf::sound::InstallSound(ini);
  // The tbc HUD and End Turn button call PSTF_* functions, so tbc needs the Lua bridge too.
  if (pstf::IniBool(ini, "dev.lua", false) || pstf::IniBool(ini, "tbc.enabled", false) ||
      pstf::voice::TextVoiceInstalled() || pstf::voice::NarrationInstalled() || pstf::IniBool(ini, "smooth.interpolation", false) || pstf::IniBool(ini, "dialogue.rolls", false) ||
      pstf::IniBool(ini, "menu.ingame_options", false) || pstf::IniBool(ini, "menu.bio_picture", false) || pstf::IniBool(ini, "party.enabled", false) ||
      pstf::IniBool(ini, "mp.enabled", false)) {
    pstf::dev::InstallLuaBridge();
  } else {
    pstf::Log("dev: Lua bridge disabled in ini");
  }
  pstf::dev::InstallAutoload(ini);
  pstf::dev::InstallRemote();  // env PSTF_CMD_DIR (tools\\mp): tests from the start screen on
  pstf::dev::RegisterInputProbe();
  pstf::engine::RegisterOcclusionProbes();  // creature occlusion map: gore and statusfx anchor to it
  pstf::engine::RegisterWallProbes();       // ... and are cut by the walls in front of their owner
  pstf::spellarea::RegisterSpellAreaProbes();
  pstf::worldtext::RegisterWorldTextProbes();
  pstf::perf::InstallProbe();
  pstf::smooth::InstallSmooth(ini);
  pstf::net::InstallNetBus(ini);  // before the modules that talk to the other PCs of a multiplayer game
  pstf::tbc::InstallTbc(ini);
  pstf::net::InstallSpellSync(ini);
  pstf::party::InstallPartyBar();  // after tbc: its BG3 layout takes the bar's portraits first
  pstf::atmosphere::InstallAtmosphere(ini);  // the lighting draws its air
  pstf::lighting::InstallLighting(ini);
  pstf::gore::InstallGore(ini);
  pstf::statusfx::InstallStatusFx(ini);
  pstf::cinematic::InstallCinematic(ini);
  pstf::spellarea::InstallSpellArea(ini);
  pstf::dlgroll::InstallDialogueRolls(ini);
  pstf::locks::InstallLockRolls(ini);
  pstf::locks::InstallContainerColors(ini);
  pstf::hires::InstallHires(ini);
  pstf::menu::InstallMenuTitle(ini);
  pstf::menu::InstallRevealButton(ini);
  pstf::menu::InstallBioPicture(ini);
  pstf::worldtext::InstallWorldText(ini);
  pstf::mp::InstallMultiplayer(ini);  // after the others: its UI.MENU edits run on their result
  pstf::chargen::InstallChargen(ini);
  pstf::options::InstallOptions(ini);  // last: the modules above register their live keys
  return 0;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(inst);
  return TRUE;
}
