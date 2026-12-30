// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/voice/narration.h"

#include <algorithm>
#include <cstdio>

#include "core/live_options.h"
#include "core/log.h"
#include "core/tick.h"
#include "engine/cinematic.h"
#include "engine/combat.h"
#include "engine/dialog.h"
#include "engine/lua.h"
#include "engine/menu.h"
#include "engine/regions.h"
#include "engine/sound.h"
#include "engine/sound_ahead.h"
#include "engine/symbols.h"
#include "engine/world.h"
#include "modules/dev/lua_bridge.h"
#include "modules/hires/hires_module.h"
#include "modules/voice/narration_queue.h"
#include "modules/voice/text_voice.h"
#include "platform/files.h"
#include "platform/platform.h"

namespace pstf::voice {
namespace {

struct G {
  bool installed = false, on = false, journal = true, bestiary = true;
  NarrQueue q;
  engine::SoundHandle h;
  AreaWatch area;
  bool screen = false;      // Lua: not on the world screen, or a speaking / rolling menu is up
  bool tbc_fight = false;   // Lua: a turn-based fight runs (pstfTbc.on), held even if the battle state drops
  bool hide_in_fight = true;  // Lua: the panel hides in a fight ([tbc] hide_journal; off only in a turn-based fight)
  uint64_t yield_until = 0;  // NarrationYield: hold while the other voice starts
  uint32_t last_holds = 0;
  std::wstring dir;
  int seek_checks = 0;
} g;

const char* KindName(NarrKind k) { return k == NarrKind::kBestiary ? "bestiary" : "journal"; }

std::string HoldNames(uint32_t h) {
  static const char* kNames[] = {"pause", "dialogue", "fight", "other voice on the channel", "menu screen", "area change",
                                 "cinematic", "mod voice"};
  std::string s;
  for (int i = 0; i < 8; ++i)
    if (h & (1u << i)) s += (s.empty() ? "" : ", ") + std::string(kNames[i]);
  return s.empty() ? "nothing" : s;
}

std::wstring VoicePath(const std::string& name) { return g.dir + L"\\override\\" + std::wstring(name.begin(), name.end()) + L".WAV"; }

bool HasVoice(int32_t text) {
  const std::string name = TextVoiceName(text);
  return !name.empty() && plat::Exists(VoicePath(name));
}

void Carry(const NarrCommand& c, uint64_t now, const char* stop_why = nullptr) {
  if (c.op == NarrCommand::kStop) {
    engine::StopSound(g.h);
    if (stop_why)
      Log("voice: narration of strref %d stopped (%s)", c.text, stop_why);
    else
      Log("voice: narration of strref %d held at %llu ms (%s)", c.text, static_cast<unsigned long long>(g.q.Pos(now)),
          HoldNames(g.q.Holds()).c_str());
    // g.h stays: the stopped voice is ours while the mixer still lists it (Step's channel count)
  } else if (c.op == NarrCommand::kPlay) {
    const std::string name = TextVoiceName(c.text);
    const int served = engine::SoundAheadState().served;
    const uint32_t ms = engine::PlaySoundFileHandle(name.c_str(), sym::kChannelNarration, &g.h);
    bool seek = true;
    const uint32_t from = SameSpot(c.offset_ms, g.q.LengthMs(), ms);  // [voice] speed may have been moved while it was held
    if (ms && from) seek = engine::SeekSound(g.h, from);
    const int at = engine::SoundOffsetMs(g.h);
    Log("voice: narration %s strref %d (%s, %u ms) %s at %u ms (source %u, offset now %d ms%s%s)", KindName(g.q.Current().kind),
        c.text, name.c_str(), ms, ms ? (from ? "goes on" : "starts") : "NOT played", from, g.h.source, at,
        engine::SoundAheadState().served > served ? ", decoded ahead" : "", seek ? "" : ", seek failed: from the start");
    g.q.Started(ms, now);
  }
}

void Step(uint64_t now) {
  uint32_t holds = 0;
  if (engine::DialogActive()) holds |= kHoldDialogue;
  if (engine::VisibleBattleCounter() > 0 || g.tbc_fight) holds |= kHoldCombat;
  if (StepAreaWatch(g.area, engine::VisibleAreaKey(), now, 2000)) holds |= kHoldTravel;
  if (engine::SpellFrozen() || engine::CutsceneMode()) holds |= kHoldScene;
  if (g.screen) holds |= kHoldScreen;
  if (now < g.yield_until) holds |= kHoldVoice;
  const bool audible = g.q.Playing() && engine::SoundAudible(g.h);
  // our own voice stays in the mixer's list a moment after it stops: it is not another voice
  // (once we stopped it, a playing source is somebody else's: OpenAL gives its source and buffer numbers to the next sound)
  const bool ours = engine::SoundOwned(g.h) && (g.q.Playing() || !engine::SoundAudible(g.h));
  if (engine::VoicesOn(sym::kChannelNarration) > (ours ? 1 : 0)) holds |= kHoldChannel;
  Carry(g.q.Step(now, holds, audible), now);
  const uint32_t all = g.q.Holds();
  if (g.q.HasCurrent() && all != g.last_holds)
    Log("voice: narration held by %s", HoldNames(all).c_str());
  g.last_holds = g.q.HasCurrent() ? all : 0;
}

void Tick(uint64_t) {
  if (!g.on) return;
  const std::string err = engine::LuaDoString("if pstfNqTick then pstfNqTick() end");
  static int reported = 0;
  if (!err.empty() && reported++ < 5) Log("voice: narration update failed: %s", err.c_str());
  Step(plat::TickMs());
}

// PSTF_NarrJournal(id, recvTime, stateType, title, world, gameTicks, fromSetGlobal) -> queued? From the wrapped
// updateJournalEntry. The times are only logged.
int __cdecl LuaJournal(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  const auto recv = static_cast<int64_t>(engine::LuaNumberArg(L, 2, -1));
  const int type = static_cast<int>(engine::LuaNumberArg(L, 3, 0));
  const auto title = static_cast<int32_t>(engine::LuaNumberArg(L, 4, -1));
  const bool world = engine::LuaNumberArg(L, 5, 0) != 0;
  const auto ticks = static_cast<int64_t>(engine::LuaNumberArg(L, 6, -1));
  const bool set_global = engine::LuaNumberArg(L, 7, 0) != 0;
  const bool fresh = g.on && IsNewJournalEntry(world, set_global, type == 0);
  bool added = false;
  const bool voiced = HasVoice(id);
  if (fresh && g.journal && voiced) {
    NarrItem it;
    it.kind = NarrKind::kJournal;
    it.text = id;
    it.title = title;
    added = g.q.Add(it, plat::TickMs());
    if (added) engine::DecodeSoundAhead(VoicePath(TextVoiceName(id)));
  }
  if (fresh)
    Log("voice: journal entry strref %d (type %d, quest %d, time %lld, now %lld) %s", id, type, title,
        static_cast<long long>(recv), static_cast<long long>(ticks),
        added ? "queued for the narration panel" : !voiced ? "has no voice" : !g.journal ? "not read (journal off)" : "already queued");
  engine::LuaPushBool(L, added);
  return 1;
}

// PSTF_NarrBeast(text, name, image, why) -> queued? From the bestiary scan (a creature newly known, or its text changed).
int __cdecl LuaBeast(engine::LuaState* L) {
  const auto text = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  NarrItem it;
  it.kind = NarrKind::kBestiary;
  it.text = text;
  it.title = static_cast<int32_t>(engine::LuaNumberArg(L, 2, -1));
  it.image = engine::LuaStringArg(L, 3);
  const bool voiced = HasVoice(text);
  const bool added = g.bestiary && voiced && g.q.Add(it, plat::TickMs());
  if (added) engine::DecodeSoundAhead(VoicePath(TextVoiceName(text)));
  if (added) hires::PictureSoon(it.image);  // the panel shows it when the entry's turn comes
  Log("voice: bestiary entry %d (%s, text %d, picture %s) %s", it.title, engine::LuaStringArg(L, 4).c_str(), text,
      it.image.empty() ? "-" : it.image.c_str(),
      added ? "queued for the narration panel" : !voiced ? "has no voice" : !g.bestiary ? "not read (bestiary off)" : "already queued");
  engine::LuaPushBool(L, added);
  return 1;
}

// PSTF_NarrScreen(held, tbcFight, hideInFight): the Lua side's hold (menu screens, our rolling / speaking menus), whether
// a turn-based fight runs, and whether the panel hides in a fight.
int __cdecl LuaScreen(engine::LuaState* L) {
  g.screen = engine::LuaNumberArg(L, 1, 0) != 0;
  const bool fight = engine::LuaNumberArg(L, 2, 0) != 0;
  const bool hide = engine::LuaNumberArg(L, 3, 1) != 0;
  if (fight != g.tbc_fight && g.q.HasCurrent())
    Log("voice: narration panel %s (turn-based fight %s)", fight && hide ? "hidden" : fight ? "stays, held" : "back",
        fight ? "starts" : "over");
  g.tbc_fight = fight;
  g.hide_in_fight = hide;
  return 0;
}

// PSTF_NarrState() -> current?, kind, text, title, image, waiting, pos ms, length ms, holds, user paused, panel hidden
int __cdecl LuaState(engine::LuaState* L) {
  const uint64_t now = plat::TickMs();
  const bool cur = g.q.HasCurrent();
  engine::LuaPushBool(L, cur);
  engine::LuaPushNumber(L, cur ? static_cast<int>(g.q.Current().kind) : -1);
  engine::LuaPushNumber(L, cur ? g.q.Current().text : -1);
  engine::LuaPushNumber(L, cur ? g.q.Current().title : -1);
  engine::LuaPushString(L, cur ? g.q.Current().image.c_str() : "");
  engine::LuaPushNumber(L, static_cast<double>(g.q.Waiting()));
  engine::LuaPushNumber(L, static_cast<double>(g.q.Pos(now)));
  engine::LuaPushNumber(L, g.q.LengthMs());
  engine::LuaPushNumber(L, g.q.Holds());
  engine::LuaPushBool(L, g.q.UserPaused());
  engine::LuaPushBool(L, g.q.PanelHidden(now, g.hide_in_fight));
  return 11;
}

// PSTF_NarrControl('pause' | 'skip' | 'close' | 'reset', why)
int __cdecl LuaControl(engine::LuaState* L) {
  const std::string op = engine::LuaStringArg(L, 1), why = engine::LuaStringArg(L, 2);
  const uint64_t now = plat::TickMs();
  const int32_t text = g.q.HasCurrent() ? g.q.Current().text : -1;
  if (op == "pause") {
    g.q.TogglePause();
  } else if (op == "skip") {
    Carry(g.q.Skip(now), now, "skipped");
  } else if (op == "close") {
    Carry(g.q.Close(now), now, "closed");
  } else if (op == "reset") {
    engine::StopSound(g.h);
    g.h = {};
    g.q.Reset();
  }
  Log("voice: narration %s (strref %d, %zu waiting, %s)", op == "pause" ? (g.q.UserPaused() ? "paused" : "goes on") : op.c_str(),
      text, g.q.Waiting(), why.empty() ? "button" : why.c_str());
  return 0;
}

// PSTF_NarrFirstLine(lines, shown, progress, at_least) -> the first text line the panel shows (NarrFirstLine)
int __cdecl LuaFirstLine(engine::LuaState* L) {
  auto n = [L](int i) { return engine::LuaNumberArg(L, i, 0); };
  engine::LuaPushNumber(L, NarrFirstLine(static_cast<int>(n(1)), static_cast<int>(n(2)), n(3), static_cast<int>(n(4))));
  return 1;
}

// Probe: PSTF_Narration() -> "cur=TEXT kind=K play=0|1 pos=MS len=MS wait=N holds=0xH audible=0|1 offset=MS
// cuts=N paused=0|1 source=S"
int __cdecl LuaProbe(engine::LuaState* L) {
  const uint64_t now = plat::TickMs();
  char buf[256];
  std::snprintf(buf, sizeof buf, "cur=%d kind=%d play=%d pos=%llu len=%u wait=%zu holds=0x%X audible=%d offset=%d cuts=%u paused=%d source=%u",
                g.q.HasCurrent() ? g.q.Current().text : -1, g.q.HasCurrent() ? static_cast<int>(g.q.Current().kind) : -1,
                g.q.Playing() ? 1 : 0, static_cast<unsigned long long>(g.q.Pos(now)), g.q.LengthMs(), g.q.Waiting(),
                g.q.Holds(), engine::SoundAudible(g.h) ? 1 : 0, engine::SoundOffsetMs(g.h), g.q.Cuts(),
                g.q.UserPaused() ? 1 : 0, g.h.source);
  if (engine::LuaNumberArg(L, 1, 0) == 0) Log("lua: PSTF_Narration -> %s", buf);
  engine::LuaPushString(L, buf);
  return 1;
}

// The options panel. Off: the voice stops, the panel closes, the queue is empty. On: what the player knows by now is not news.
void LiveNarration(std::string_view id, int v) {
  if (id == "voice.narration_journal") g.journal = v != 0;
  else if (id == "voice.narration_bestiary") g.bestiary = v != 0;
  else if (id == "voice.narration_delay_ms") g.q.SetDelay(static_cast<uint32_t>(std::max(0, v)));
  else if (id == "voice.narration" && g.on != (v != 0)) {
    engine::StopSound(g.h);
    g.h = {};
    g.q.Reset();
    g.on = v != 0;
    const std::string err = engine::LuaDoString("if pstfNqRestart then pstfNqRestart() end");
    if (!err.empty()) LiveFailed(), Log("voice: narration switch failed: %s", err.c_str());
  }
  Log("voice: %.*s = %d from the options panel", static_cast<int>(id.size()), id.data(), v);
}

}  // namespace

bool NarrationInstalled() { return g.installed; }

void NarrationYield(const char* why) {
  if (!g.on) return;
  const uint64_t now = plat::TickMs();
  g.yield_until = now + 500;
  if (!g.q.Playing()) return;
  Log("voice: narration makes way for %s", why);
  Carry(g.q.Step(now, kHoldVoice, true), now);
}

void InstallNarration(const IniMap& ini) {
  const bool on = IniBool(ini, "voice.narration", false);
  if (!on && !IniBool(ini, "menu.ingame_options", false)) {  // with the options panel its menu is there, waiting
    Log("voice: narration panel disabled in ini");
    return;
  }
  g.journal = IniBool(ini, "voice.narration_journal", true);
  g.bestiary = IniBool(ini, "voice.narration_bestiary", true);
  NarrTiming t;
  t.delay_ms = static_cast<uint32_t>(IniInt(ini, "voice.narration_delay_ms", 3000));
  g.q = NarrQueue(t);
  g.dir = plat::GameDir().wstring();
  if (plat::FileNames(g.dir + L"\\override", L"VT", L".WAV", 1).empty()) {
    Log("voice: no VT*.WAV in override; narration panel off");
    return;
  }
  if (!engine::PlayFileAvailable() || !engine::LuaApiAvailable() || !engine::InstallMenuHook()) {
    Log("voice: engine functions differ from the manifest; narration panel off");
    return;
  }
  dev::AddLuaFunction("PSTF_NarrJournal", &LuaJournal);
  dev::AddLuaFunction("PSTF_NarrBeast", &LuaBeast);
  dev::AddLuaFunction("PSTF_NarrScreen", &LuaScreen);
  dev::AddLuaFunction("PSTF_NarrState", &LuaState);
  dev::AddLuaFunction("PSTF_NarrControl", &LuaControl);
  dev::AddLuaFunction("PSTF_Narration", &LuaProbe);
  dev::AddLuaFunction("PSTF_NarrFirstLine", &LuaFirstLine);
  if (!AddTickHandler(&Tick, "narration")) return;
  engine::AddMenuText(NarrationLua(g.journal, g.bestiary));
  g.installed = true;
  g.on = on;
  for (const char* id : {"voice.narration", "voice.narration_journal", "voice.narration_bestiary", "voice.narration_delay_ms"})
    RegisterLive(id, &LiveNarration);
  Log("voice: narration panel installed, %s (journal %d, bestiary %d, delay %u ms)", on ? "on" : "off", g.journal, g.bestiary, t.delay_ms);
}

}  // namespace pstf::voice
