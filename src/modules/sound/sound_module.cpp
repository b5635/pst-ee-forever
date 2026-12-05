// SPDX-License-Identifier: GPL-2.0-or-later
// [sound] max_voices. The mixer starts with 12 voices and is restarted with 8 by world map travel; when they are all in
// use a new sound replaces one of lower priority or is never heard. We change the two numbers, the rest is the engine's.
#include "modules/sound/sound_module.h"

#include "core/log.h"
#include "core/tick.h"
#include "engine/lua.h"
#include "engine/sound.h"
#include "modules/dev/lua_bridge.h"
#include "modules/sound/sound_logic.h"

namespace pstf::sound {
namespace {

int g_peak = 0;        // most voices in use so far
bool g_full = false;   // all in use on the last tick
int g_full_logs = 20;  // log lines left

void Tick(uint64_t) {
  const engine::MixerVoices v = engine::ReadMixerVoices();
  if (v.limit <= 0) return;
  if (v.used > g_peak) g_peak = v.used;
  const bool full = v.used >= v.limit;
  if (full && !g_full && g_full_logs > 0) {
    --g_full_logs;
    Log("sound: all %d voices in use, sounds of low priority are left out", v.limit);
  }
  g_full = full;
}

// Probe: PSTF_SoundVoices() -> limit, voices in use, most in use so far, OpenAL sources still free (256 at most).
int __cdecl LuaSoundVoices(engine::LuaState* L) {
  const engine::MixerVoices v = engine::ReadMixerVoices();
  engine::LuaPushNumber(L, v.limit);
  engine::LuaPushNumber(L, v.used);
  engine::LuaPushNumber(L, g_peak);
  engine::LuaPushNumber(L, engine::FreeSoundSources());
  return 4;
}

// Probe: PSTF_PlaySound(resref, channel) -> length in ms, 0 = it did not play (no such WAV, or no voice free).
int __cdecl LuaPlaySound(engine::LuaState* L) {
  const std::string res = engine::LuaStringArg(L, 1);
  engine::LuaPushNumber(L, engine::PlaySoundFile(res.c_str(), static_cast<int>(engine::LuaNumberArg(L, 2, 0))));
  return 1;
}

// Probe: PSTF_SoundRestart() -> the mixer goes down and up again as in world map travel.
int __cdecl LuaSoundRestart(engine::LuaState* L) {
  engine::LuaPushBool(L, engine::RestartSound());
  return 1;
}

}  // namespace

void InstallSound(const IniMap& ini) {
  dev::AddLuaFunction("PSTF_SoundVoices", &LuaSoundVoices);
  dev::AddLuaFunction("PSTF_PlaySound", &LuaPlaySound);
  dev::AddLuaFunction("PSTF_SoundRestart", &LuaSoundRestart);
  const int asked = IniInt(ini, "sound.max_voices", 0);
  const int n = VoiceLimit(asked);
  if (n == 0) {
    Log("sound: max_voices 0, the engine's own limit (12, 8 after world map travel)");
    return;
  }
  if (!engine::SetStartVoices(MovEdx(static_cast<uint32_t>(n)).data())) {
    Log("sound: the mixer start differs from the manifest; max_voices off");
    return;
  }
  AddTickHandler(&Tick, "sound voices");
  Log("sound: up to %d sounds at once (max_voices=%d)", n, asked);
}

}  // namespace pstf::sound
