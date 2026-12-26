// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/voice/text_voice.h"

#include <memory>

#include "core/gameres.h"
#include "core/live_options.h"
#include "core/log.h"
#include "core/tick.h"
#include "engine/lua.h"
#include "engine/menu.h"
#include "engine/sound.h"
#include "engine/symbols.h"
#include "modules/dev/lua_bridge.h"
#include "modules/voice/narration.h"
#include "platform/files.h"
#include "platform/platform.h"

namespace pstf::voice {
namespace {

TextVoiceOptions g_opt;
TextVoiceOptions g_menu;  // what the menus are made for: all of it while the options panel can switch the rest on
bool g_on = false;
std::wstring g_dir;  // the game folder, no trailing slash
std::unique_ptr<GameRes> g_res;

bool Installed(const std::string& name) {
  if (name.empty()) return false;
  const std::wstring path = g_dir + L"\\override\\" + std::wstring(name.begin(), name.end()) + L".WAV";
  return plat::Exists(path);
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
  const std::string out = TextVoiceMenu(ui, g_menu, &done, &menus);
  const int want = int(g_menu.quests) + int(g_menu.journal) + int(g_menu.bestiary);
  std::string where;
  for (const auto& m : menus) where += (where.empty() ? "" : ", ") + m;
  Log("voice: UI.MENU: %d journal screen change(s) made (vanilla: %d) in %zu menu(s)%s%s", done, want, menus.size(),
      where.empty() ? "" : ": ", where.c_str());
  return out;
}

void Tick(uint64_t) {
  if (!g_opt.Any()) return;
  const std::string err = engine::LuaDoString("if pstfTvTick then pstfTvTick() end");
  static int reported = 0;
  if (!err.empty() && reported++ < 5) Log("voice: text voice update failed: %s", err.c_str());
}

bool AnyAudio() {
  return !plat::FileNames(g_dir + L"\\override", L"VT", L".WAV", 1).empty();
}

const struct {
  const char *id, *kind;  // ini id, its name in pstfTvOn
  bool TextVoiceOptions::*on;
} kKinds[] = {{"voice.quests", "quest", &TextVoiceOptions::quests},   {"voice.journal", "journal", &TextVoiceOptions::journal},
              {"voice.bestiary", "beast", &TextVoiceOptions::bestiary}, {"voice.items", "item", &TextVoiceOptions::items},
              {"voice.spells", "spell", &TextVoiceOptions::spells},     {"voice.biography", "bio", &TextVoiceOptions::biography}};

void LiveTexts(std::string_view id, int v) {
  for (const auto& k : kKinds) {
    if (id != k.id) continue;
    g_opt.*k.on = v != 0;
    const std::string err = engine::LuaDoString((std::string("if pstfTvSet then pstfTvSet('") + k.kind + (v ? "', true) end" : "', false) end")).c_str());
    if (!err.empty()) LiveFailed();
    Log("voice: %s = %d from the options panel%s%s", k.id, v, err.empty() ? "" : ": ", err.c_str());
  }
}

}  // namespace

bool TextVoiceInstalled() { return g_on; }

void InstallTextVoice(const IniMap& ini) {
  for (const auto& k : kKinds) g_opt.*k.on = IniBool(ini, k.id, false);
  // The menus are built once, when the game reads them: with the options panel they get every part, and pstfTvOn decides.
  const bool panel = IniBool(ini, "menu.ingame_options", false);
  g_menu = panel ? TextVoiceOptions{} : g_opt;
  if (!g_menu.Any()) {
    Log("voice: screen texts disabled in ini");
    return;
  }
  g_dir = plat::GameDir().wstring();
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
  for (const auto& k : kKinds) RegisterLive(k.id, &LiveTexts);
  Log("voice: screen texts installed (quests %d, journal %d, bestiary %d, items %d, spells %d, biography %d)", g_opt.quests,
      g_opt.journal, g_opt.bestiary, g_opt.items, g_opt.spells, g_opt.biography);
}

}  // namespace pstf::voice
