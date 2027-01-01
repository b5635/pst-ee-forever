// SPDX-License-Identifier: GPL-2.0-or-later
// [sound] same_sound_once: a sound that starts again cuts its earlier copy (hook in engine/sound.cpp);
// [sound] same_sound_copies lets up to 3 copies of one file play together before the oldest is cut.
// [sound] container_sounds: container_sounds.cpp, [sound] duck: duck.cpp,
// [sound] needle_sound: needle_sound.cpp, [sound] footsteps: footsteps.cpp (installed from here).
// [sound] max_voices. The mixer starts with 12 voices and is restarted with 8 by world map travel; when they are all in
// use a new sound replaces one of lower priority or is never heard. We change the two numbers, the rest is the engine's.
#include "modules/sound/sound_module.h"

#include "core/live_options.h"
#include "core/log.h"
#include "core/tick.h"
#include "engine/lua.h"
#include "engine/sound.h"
#include "engine/sprites.h"
#include "modules/dev/lua_bridge.h"
#include "modules/sound/cast_chants.h"
#include "modules/sound/container_sounds.h"
#include "modules/sound/duck.h"
#include "modules/sound/footsteps.h"
#include "modules/sound/needle_sound.h"
#include "modules/sound/sound_logic.h"
#include "modules/sound/sound_space.h"
#include "modules/sound/ui_sounds.h"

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

// Probe: PSTF_PlaySound(resref, channel[, creature, x, y]) -> length in ms, 0 = it did not play (no such WAV, or no voice
// free). With a creature: at point x, y of the area it is in, as the engine plays a creature's sound.
int __cdecl LuaPlaySound(engine::LuaState* L) {
  const std::string res = engine::LuaStringArg(L, 1);
  const int channel = static_cast<int>(engine::LuaNumberArg(L, 2, 0));
  engine::SpriteInfo s;
  uint32_t ms = 0;
  if (engine::LuaTop(L) < 5) {
    ms = engine::PlaySoundFile(res.c_str(), channel);
  } else if (engine::GetSprite(static_cast<int32_t>(engine::LuaNumberArg(L, 3, -1)), &s)) {
    const int xyz[3] = {static_cast<int>(engine::LuaNumberArg(L, 4, 0)), static_cast<int>(engine::LuaNumberArg(L, 5, 0)), 0};
    ms = engine::PlaySoundFileAt(res.c_str(), channel, s.area, xyz, nullptr);
  }
  engine::LuaPushNumber(L, ms);
  return 1;
}

void LiveSameSound(std::string_view id, int v) {
  const bool ok = !v || engine::InstallSameSoundCut();
  engine::SetSameSoundCut(v && ok);
  if (!ok) LiveFailed();
  Log("sound: %.*s = %d", static_cast<int>(id.size()), id.data(), v);
}

void LiveSameCopies(std::string_view id, int v) {
  engine::SetSameSoundCopies(v);
  Log("sound: %.*s = %d (%d copies of one sound at once)", static_cast<int>(id.size()), id.data(), v,
      engine::SameSoundState().copies);
}

// Probe: PSTF_SameSound([on[, copies]]) -> on, hook in, copies cut so far, the last one's file, copies allowed at once.
int __cdecl LuaSameSound(engine::LuaState* L) {
  if (engine::LuaTop(L) >= 1) engine::SetSameSoundCut(engine::LuaNumberArg(L, 1, 1) != 0);
  if (engine::LuaTop(L) >= 2) engine::SetSameSoundCopies(static_cast<int>(engine::LuaNumberArg(L, 2, 1)));
  const engine::SameSoundStats s = engine::SameSoundState();
  engine::LuaPushNumber(L, s.on && s.installed ? 1 : 0);
  engine::LuaPushNumber(L, s.installed ? 1 : 0);
  engine::LuaPushNumber(L, static_cast<double>(s.cuts));
  engine::LuaPushString(L, s.last);
  engine::LuaPushNumber(L, s.copies);
  return 5;
}

// Probe: PSTF_SoundCopies(resref) -> how many voices play this file now (-1 = the hook is not in).
int __cdecl LuaSoundCopies(engine::LuaState* L) {
  const std::string res = engine::LuaStringArg(L, 1);
  engine::LuaPushNumber(L, engine::CopiesPlaying(res.c_str()));
  return 1;
}

// Probe: PSTF_SoundStarts() -> "RES:times started;.." of every sound the mixer was given (the same-sound hook).
int __cdecl LuaSoundStarts(engine::LuaState* L) {
  engine::LuaPushString(L, engine::SoundStartList().c_str());
  return 1;
}

// Probe: PSTF_SoundRestart() -> the mixer goes down and up again as in world map travel.
int __cdecl LuaSoundRestart(engine::LuaState* L) {
  engine::LuaPushBool(L, engine::RestartSound());
  return 1;
}

// Probe: PSTF_ListenGuard([on[, unexplored]]) -> on, engine calls, guarded calls, cells past the end not read, the last guarded
// scan's largest index, the map's cells, then the last call's view x, y, rect w, h, map w, h. on = 0 hands every call
// to the engine (the toggle check; the crash comes back); unexplored = 1: every cell reads as unexplored to the guard.
int __cdecl LuaListenGuard(engine::LuaState* L) {
  if (engine::LuaTop(L) >= 1) engine::SetListenGuardOn(engine::LuaNumberArg(L, 1, 1) != 0);
  if (engine::LuaTop(L) >= 2) engine::SetListenGuardUnexplored(engine::LuaNumberArg(L, 2, 0) != 0);
  const engine::ListenGuardStats s = engine::ListenGuardState();
  const double v[] = {s.on ? 1.0 : 0.0, double(s.calls), double(s.guarded), double(s.past), double(s.last_index),
                      double(s.map_cells), double(s.view_x), double(s.view_y), double(s.rect_w), double(s.rect_h),
                      double(s.vis_w), double(s.vis_h)};
  for (double x : v) engine::LuaPushNumber(L, x);
  Log("lua: PSTF_ListenGuard -> on %d, calls %llu, guarded %llu, past %lld, last index %d of %d, view %d,%d rect %dx%d, "
      "map %dx%d", s.on ? 1 : 0, static_cast<unsigned long long>(s.calls), static_cast<unsigned long long>(s.guarded),
      static_cast<long long>(s.past), s.last_index, s.map_cells, s.view_x, s.view_y, s.rect_w, s.rect_h, s.vis_w,
      s.vis_h);
  return 12;
}

// Probe: PSTF_VisGuardPage(on) -> the visibility map's bytes (0 = nothing done). on = 1 puts the visible area's
// visibility map at the end of a page followed by a no-access page (a read past its end faults at once: the reporter's
// crash, every time); 0 puts it back. Tests only; turn it off before the area changes.
int __cdecl LuaVisGuardPage(engine::LuaState* L) {
  const bool on = engine::LuaNumberArg(L, 1, 1) != 0;
  const int n = engine::VisMapGuardPage(on);
  Log("lua: PSTF_VisGuardPage(%d) -> %d bytes", on ? 1 : 0, n);
  engine::LuaPushNumber(L, n);
  return 1;
}

}  // namespace

void InstallSound(const IniMap& ini) {
  InstallCastChants(ini);
  InstallContainerSounds(ini);
  InstallNeedleSound(ini);
  InstallFootsteps(ini);
  dev::AddLuaFunction("PSTF_VisGuardPage", &LuaVisGuardPage);
  dev::AddLuaFunction("PSTF_ListenGuard", &LuaListenGuard);
  if (IniInt(ini, "sound.listen_guard", 1) == 0) {
    Log("sound: listen_guard 0: the listener scan is the engine's (it can read past the visibility map)");
  } else if (engine::InstallListenGuard()) {
    Log("sound: listen guard installed (CGameArea::SetListenPosition reads no cell past the visibility map)");
  } else {
    Log("sound: SetListenPosition differs from the manifest; listen_guard off");
  }
  dev::AddLuaFunction("PSTF_SoundVoices", &LuaSoundVoices);
  dev::AddLuaFunction("PSTF_PlaySound", &LuaPlaySound);
  dev::AddLuaFunction("PSTF_SoundRestart", &LuaSoundRestart);
  dev::AddLuaFunction("PSTF_SameSound", &LuaSameSound);
  dev::AddLuaFunction("PSTF_SoundCopies", &LuaSoundCopies);
  dev::AddLuaFunction("PSTF_SoundStarts", &LuaSoundStarts);
  RegisterUiSoundProbes();
  engine::SetSameSoundCopies(IniInt(ini, "sound.same_sound_copies", 3));
  RegisterLive("sound.same_sound_once", &LiveSameSound);
  RegisterLive("sound.same_sound_copies", &LiveSameCopies);
  if (IniInt(ini, "sound.same_sound_once", 1) == 0) {
    Log("sound: same_sound_once 0, copies of one sound play over each other");
  } else if (engine::InstallSameSoundCut()) {
    engine::SetSameSoundCut(true);
    Log("sound: a sound that starts again cuts its earlier copy once %d copies play (same_sound_once, "
        "same_sound_copies=%d)", engine::SameSoundState().copies, IniInt(ini, "sound.same_sound_copies", 3));
  } else {
    Log("sound: AddSound differs from the manifest or OpenAL is missing; same_sound_once off");
  }
  InstallDuck(ini);
  InstallSoundSpace(ini);  // after the listener guard and the AddSound hook: it hooks what they check and builds on them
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
