// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/voice/voice_speed.h"

#include "core/live_options.h"
#include "core/log.h"
#include "engine/lua.h"
#include "engine/voice_speed.h"
#include "modules/dev/lua_bridge.h"
#include "modules/voice/voice_speed_logic.h"

namespace pstf::voice {
namespace {

bool Set(int asked) {
  const int percent = SpeedPercent(asked);
  const bool ok = percent == kSpeedNormal || engine::InstallVoiceSpeed();  // no hook goes in while it is off
  engine::SetVoiceSpeed(ok ? percent : kSpeedNormal);
  return ok;
}

void Live(std::string_view id, int v) {
  if (!Set(v)) LiveFailed();
  Log("voice: %.*s = %d: lines play at %d %% from the next one on", static_cast<int>(id.size()), id.data(), v, engine::VoiceSpeed());
}

// Probe: PSTF_VoiceSpeed([percent]) -> percent lines get now, hooks in, lines made shorter, lines whose samples were not seen,
// lines OpenAL refused, the last line's length in ms as recorded and as played, ms of work. percent sets [voice] speed as the
// options do (100 = the toggle check: lines play as recorded).
int __cdecl LuaSpeed(engine::LuaState* L) {
  if (engine::LuaTop(L) >= 1) Live("voice.speed", static_cast<int>(engine::LuaNumberArg(L, 1, kSpeedNormal)));
  const engine::VoiceSpeedStats s = engine::VoiceSpeedState();
  const double v[] = {double(engine::VoiceSpeed()), s.installed ? 1.0 : 0.0, double(s.sped), double(s.unseen), double(s.failed),
                      double(s.from_ms), double(s.to_ms), s.work_ms};
  for (double x : v) engine::LuaPushNumber(L, x);
  return 8;
}

}  // namespace

void InstallVoiceSpeed(const IniMap& ini) {
  dev::AddLuaFunction("PSTF_VoiceSpeed", &LuaSpeed);
  RegisterLive("voice.speed", &Live);
  const int asked = IniInt(ini, "voice.speed", kSpeedNormal);
  Set(asked);
  Log("voice: speed=%d (dialogue, examine and reading voices play at %d %% of their speed)", asked, engine::VoiceSpeed());
}

}  // namespace pstf::voice
