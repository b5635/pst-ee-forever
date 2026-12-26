// SPDX-License-Identifier: GPL-2.0-or-later
// [sound] surround: the game plays through OpenAL Soft (pst_forever\openal\soft_oal.dll) instead of the OpenAL of 2009
// that Windows has from the game's installer: surround speakers, headphone filters, a layout the player picks ([sound]
// speakers), and a listener that faces the map (surround_depth; rules in spatial_logic.h). The engine still decides what
// plays, where and how loud. The native Linux game uses the system's OpenAL Soft: only layout and listener change there.
#include "modules/sound/surround.h"

#include <string>

#include "core/live_options.h"
#include "core/log.h"
#include "core/options_catalog.h"
#include "core/text_en.h"
#include "core/tick.h"
#include "engine/lua.h"
#include "engine/speakers.h"
#include "modules/dev/lua_bridge.h"
#include "modules/sound/spatial_logic.h"
#include "platform/platform.h"

namespace pstf::sound {
namespace {

bool g_on = false;       // the library is in place
Speakers g_speakers = Speakers::Auto;
Orientation g_listener{};
int g_depth = 30;
bool g_asked = false;    // the running device was asked for a layout (going back to auto has to ask again)
bool g_ask = false;      // a new choice of the player's
int g_restarts = 0;      // mixers seen (the engine starts a new one after world map travel)

// What the device plays on now; when it is not what the player picked, the game says so (`tell`: they have just picked it).
void Report(bool tell) {
  const engine::SpeakerState s = engine::ReadSpeakers();
  const std::string got = OptionValueName("sound.speakers", SpeakersOf(s.mode));
  const bool ok = GotSpeakers(g_speakers, s.mode);
  Log("sound: speakers: asked %d, the device plays %d (mode 0x%X, headphone filters %s, %d Hz) on %s, OpenAL %s%s", static_cast<int>(g_speakers),
      SpeakersOf(s.mode), s.mode, s.hrtf ? "on" : "off", s.frequency, s.name.c_str(), s.version.c_str(),
      ok ? "" : ": NOT what was asked for, see the speaker setup of the system");
  if (tell && !ok && SpeakersOf(s.mode) != 0)
    engine::LuaDoString(("if Infinity_DisplayString then Infinity_DisplayString(" +
                         engine::LuaQuote(Txf(T::sound_speakers_refused, {OptionValueName("sound.speakers", static_cast<int>(g_speakers)), got})) + ") end").c_str());
}

void Tick(uint64_t) {
  Orientation now;
  if (!engine::ReadListener(&now)) return;
  // the mixer has just started (a test that asks for the engine's listener has it on every tick)
  const bool fresh = SameOrientation(now, kEngineListener) && !SameOrientation(g_listener, kEngineListener);
  if (!SameOrientation(now, g_listener)) engine::SetListener(g_listener);
  if (!fresh && !g_ask) return;
  const bool tell = g_ask;
  g_ask = false;
  if (fresh) ++g_restarts;
  if (g_speakers != Speakers::Auto || (g_asked && !fresh)) {
    const bool done = engine::ResetSpeakers(DeviceAttributes(g_speakers, engine::ReadSpeakers().has_mode));
    g_asked = true;
    if (!done) Log("sound: speakers: the device took no new layout");
  }
  Report(tell);
}

void Live(std::string_view id, int v) {
  if (id == "sound.speakers") {
    if (SpeakersFrom(v) != g_speakers) g_ask = true;
    g_speakers = SpeakersFrom(v);
  } else {
    g_depth = v;
    g_listener = v < 0 ? kEngineListener : ListenerOrientation(v);  // below 0 = the engine's (tests: the A/B)
    engine::SetListener(g_listener);
  }
  Log("sound: %.*s = %d", static_cast<int>(id.size()), id.data(), v);
}

// Probe: PSTF_Speakers([speakers[, depth]]) -> on, asked, what the device plays on (same numbers, 0 = other), OpenAL's mode
// number, headphone filters, depth, listener faces the map, mixers seen, OpenAL version. A new choice counts from the next tick;
// depth -1 = the engine's own listener, its back to the map (the A/B).
int __cdecl LuaSpeakers(engine::LuaState* L) {
  if (g_on && engine::LuaTop(L) >= 1) Live("sound.speakers", static_cast<int>(engine::LuaNumberArg(L, 1, 0)));
  if (g_on && engine::LuaTop(L) >= 2) Live("sound.surround_depth", static_cast<int>(engine::LuaNumberArg(L, 2, 0)));
  const engine::SpeakerState s = engine::ReadSpeakers();
  Orientation now{};
  const bool faces = engine::ReadListener(&now) && SameOrientation(now, g_listener);
  const double v[] = {g_on ? 1.0 : 0.0, double(static_cast<int>(g_speakers)), double(SpeakersOf(s.mode)), double(s.mode), double(s.hrtf),
                      double(g_depth), g_on && faces ? 1.0 : 0.0, double(g_restarts)};
  for (double x : v) engine::LuaPushNumber(L, x);
  engine::LuaPushString(L, s.version.c_str());
  return 9;
}

}  // namespace

bool SurroundOn() { return g_on; }

void InstallSurround(const IniMap& ini) {
  dev::AddLuaFunction("PSTF_Speakers", &LuaSpeakers);
  if (IniInt(ini, "sound.surround", 0) == 0) {
    Log("sound: surround 0: the game's own OpenAL and listener");
    return;
  }
  std::string why;
  if (!engine::UseOpenAlSoft((plat::GameDir() / "pst_forever" / "openal" / "soft_oal.dll").wstring(), &why)) {
    Log("sound: surround off, the game keeps its own OpenAL: %s", why.c_str());
    return;
  }
  g_speakers = SpeakersFrom(IniInt(ini, "sound.speakers", 0));
  g_depth = IniInt(ini, "sound.surround_depth", 30);
  g_listener = ListenerOrientation(g_depth);
  if (!AddTickHandler(&Tick, "speakers")) {
    Log("sound: no tick hook, so no speaker layout");
    return;
  }
  g_on = true;
  RegisterLive("sound.speakers", &Live);
  RegisterLive("sound.surround_depth", &Live);
  Log("sound: surround on: OpenAL Soft, speakers=%d, surround_depth=%d", static_cast<int>(g_speakers), g_depth);
}

}  // namespace pstf::sound
