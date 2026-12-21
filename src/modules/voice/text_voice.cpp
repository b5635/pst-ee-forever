// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/voice/text_voice.h"

#include <windows.h>

#include <memory>

#include "core/gameres.h"
#include "core/log.h"
#include "core/tick.h"
#include "engine/lua.h"
#include "engine/menu.h"
#include "engine/sound.h"
#include "engine/symbols.h"
#include "modules/dev/lua_bridge.h"
#include "modules/voice/narration.h"

namespace pstf::voice {
namespace {

TextVoiceOptions g_opt;
bool g_on = false;
std::wstring g_dir;  // the game folder, no trailing slash
std::unique_ptr<GameRes> g_res;

bool Installed(const std::string& name) {
  if (name.empty()) return false;
  const std::wstring path = g_dir + L"\\override\\" + std::wstring(name.begin(), name.end()) + L".WAV";
  return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

// PSTF_TextVoiceHas(strref) -> its audio is installed
int __cdecl LuaHas(engine::LuaState* L) {
  engine::LuaPushBool(L, Installed(TextVoiceName(static_cast<int64_t>(engine::LuaNumberArg(L, 1, -1)))));
  return 1;
}

// PSTF_TextVoice(strref, what) -> length in ms, 0 when it did not play. Cuts what plays on NARRATIO.
int __cdecl LuaPlay(engine::LuaState* L) {
  const auto ref = static_cast<int64_t>(engine::LuaNumberArg(L, 1, -1));
  const std::string name = TextVoiceName(ref), what = engine::LuaStringArg(L, 2);
  uint32_t ms = 0;
  if (Installed(name)) {
    NarrationYield("a screen text");  // the read-aloud panel stops and keeps its place
    engine::ClearChannel(sym::kChannelNarration);
    ms = engine::PlayNarrationFile(name.c_str());
  }
  Log("voice: text %s strref %lld (%s, %u ms) %s", what.c_str(), static_cast<long long>(ref), name.c_str(), ms,
      ms ? "played" : "NOT played");
  engine::LuaPushNumber(L, ms);
  return 1;
}

// PSTF_TextVoiceStop(strref, why)
int __cdecl LuaStop(engine::LuaState* L) {
  engine::ClearChannel(sym::kChannelNarration);
  Log("voice: text strref %lld stopped (%s)", static_cast<long long>(engine::LuaNumberArg(L, 1, -1)),
      engine::LuaStringArg(L, 2).c_str());
  return 0;
}

// PSTF_ItemDescription(res, identified) -> the strref of the description the engine shows, -1 unknown
int __cdecl LuaItemDescription(engine::LuaState* L) {
  const ItemFacts* it = g_res->Item(engine::LuaStringArg(L, 1));
  engine::LuaPushNumber(L, it ? ItemDescription(it->desc, it->desc_identified, engine::LuaNumberArg(L, 2, 0) != 0) : -1);
  return 1;
}

std::string Transform(const std::string& ui) {
  int done = 0;
  std::vector<std::string> menus;
  const std::string out = TextVoiceMenu(ui, g_opt, &done, &menus);
  const int want = int(g_opt.quests) + int(g_opt.journal) + int(g_opt.bestiary);
  std::string where;
  for (const auto& m : menus) where += (where.empty() ? "" : ", ") + m;
  Log("voice: UI.MENU: %d journal screen change(s) made (vanilla: %d) in %zu menu(s)%s%s", done, want, menus.size(),
      where.empty() ? "" : ": ", where.c_str());
  return out;
}

void Tick(uint64_t) {
  const std::string err = engine::LuaDoString("if pstfTvTick then pstfTvTick() end");
  static int reported = 0;
  if (!err.empty() && reported++ < 5) Log("voice: text voice update failed: %s", err.c_str());
}

bool AnyAudio() {
  WIN32_FIND_DATAW fd;
  const HANDLE h = FindFirstFileW((g_dir + L"\\override\\VT*.WAV").c_str(), &fd);
  if (h == INVALID_HANDLE_VALUE) return false;
  FindClose(h);
  return true;
}

}  // namespace

bool TextVoiceInstalled() { return g_on; }

void InstallTextVoice(const IniMap& ini) {
  g_opt.quests = IniBool(ini, "voice.quests", false);
  g_opt.journal = IniBool(ini, "voice.journal", false);
  g_opt.bestiary = IniBool(ini, "voice.bestiary", false);
  g_opt.items = IniBool(ini, "voice.items", false);
  g_opt.spells = IniBool(ini, "voice.spells", false);
  g_opt.biography = IniBool(ini, "voice.biography", false);
  if (!g_opt.Any()) {
    Log("voice: screen texts disabled in ini");
    return;
  }
  wchar_t exe[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  g_dir = exe;
  g_dir.resize(g_dir.find_last_of(L'\\'));
  if (!AnyAudio()) {
    Log("voice: no VT*.WAV in override; screen texts stay silent");
    return;
  }
  if (!engine::PlayFileAvailable() || !engine::ClearChannelAvailable() || !engine::LuaApiAvailable() ||
      !engine::InstallMenuHook()) {
    Log("voice: engine functions differ from the manifest; screen texts stay silent");
    return;
  }
  g_res = std::make_unique<GameRes>(g_dir);
  dev::AddLuaFunction("PSTF_TextVoiceHas", &LuaHas);
  dev::AddLuaFunction("PSTF_TextVoice", &LuaPlay);
  dev::AddLuaFunction("PSTF_TextVoiceStop", &LuaStop);
  dev::AddLuaFunction("PSTF_ItemDescription", &LuaItemDescription);
  if (!AddTickHandler(&Tick, "text voice")) return;
  g_on = true;
  engine::AddMenuTransform(&Transform);
  engine::AddMenuText(TextVoiceLua(g_opt));
  Log("voice: screen texts installed (quests %d, journal %d, bestiary %d, items %d, spells %d, biography %d)", g_opt.quests,
      g_opt.journal, g_opt.bestiary, g_opt.items, g_opt.spells, g_opt.biography);
}

}  // namespace pstf::voice
