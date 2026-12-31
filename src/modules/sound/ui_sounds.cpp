// SPDX-License-Identifier: GPL-2.0-or-later
// Before 0.6.2 these sounds went past the game: Windows' PlaySound (the system's mixer, always at full volume whatever the
// game's sliders said) and, in the Linux library, a source of our own straight into OpenAL at gain 1. Now the engine plays
// them like any sound of its own on the GUI channel (CBaldurEngine::PlayGUISound's SetChannel(6, 0)), from
// override\PF*.WAV (tools/make_ui_sounds.py): volume sliders, voice limit, pausing and the speaker setup are the game's.
#include "modules/sound/ui_sounds.h"

#include <cstdio>
#include <string>

#include "core/log.h"
#include "engine/lua.h"
#include "engine/sound.h"
#include "engine/symbols.h"
#include "modules/dev/lua_bridge.h"
#include "platform/files.h"
#include "platform/platform.h"

namespace pstf::sound {
namespace {

engine::SoundHandle g_playing[kUiSoundSlots];
UiSoundStats g_stats;
unsigned g_missing_told = 0;  // one bit per sound

bool InOverride(const char* resref) { return plat::Exists(plat::GameDir() / "override" / (std::string(resref) + ".WAV")); }

uint32_t Start(const UiSoundFile& f) {
  std::snprintf(g_stats.last, sizeof g_stats.last, "%s", f.resref);
  engine::SoundHandle& playing = g_playing[UiSoundSlot(f.id)];
  engine::StopSound(playing);  // the one still playing, as PlaySound cut its last one
  playing = {};
  const uint32_t ms = engine::PlaySoundFileHandle(f.resref, sym::kChannelGui, &playing);
  if (ms) {
    ++g_stats.played;
    g_stats.gain = engine::SoundGain(playing);
    return ms;
  }
  ++g_stats.failed;
  const unsigned bit = 1u << static_cast<unsigned>(f.id);
  if (!(g_missing_told & bit)) {
    g_missing_told |= bit;
    if (!engine::PlayFileAvailable()) Log("sound: %s did not play: the game's sound functions differ from the manifest", f.resref);
    else if (!InOverride(f.resref)) Log("sound: override\\%s.WAV is missing (%s): install the mod's override files", f.resref, f.file);
    else Log("sound: %s did not play (every voice busy?)", f.resref);
  }
  return 0;
}

// Probe: PSTF_UiSound(name) -> ms (0 = not played), the volume the game gave it (-1 = not the game's), sounds played, failed.
// name = the recording ("check_success.wav") or the resource ("PFRLOK").
int __cdecl LuaUiSound(engine::LuaState* L) {
  const UiSoundFile* f = UiSoundNamed(engine::LuaStringArg(L, 1));
  const uint32_t ms = f ? Start(*f) : 0;
  engine::LuaPushNumber(L, ms);
  engine::LuaPushNumber(L, ms ? g_stats.gain : -1.0);
  engine::LuaPushNumber(L, static_cast<double>(g_stats.played));
  engine::LuaPushNumber(L, static_cast<double>(g_stats.failed));
  return 4;
}

// Probe: PSTF_ChannelGain(resref, channel) -> ms (0 = not played), the volume the game gave it. What a sound of the game's
// own on that channel gets from the sliders now: the yardstick for PSTF_UiSound.
int __cdecl LuaChannelGain(engine::LuaState* L) {
  const std::string res = engine::LuaStringArg(L, 1);
  engine::SoundHandle h;
  const uint32_t ms = engine::PlaySoundFileHandle(res.c_str(), static_cast<int>(engine::LuaNumberArg(L, 2, sym::kChannelGui)), &h);
  engine::LuaPushNumber(L, ms);
  engine::LuaPushNumber(L, ms ? engine::SoundGain(h) : -1.0);
  return 2;
}

}  // namespace

bool PlayUiSound(UiSound s) {
  const UiSoundFile* f = UiSoundInfo(s);
  return f && Start(*f) != 0;
}

UiSoundStats UiSoundState() { return g_stats; }

void RegisterUiSoundProbes() {
  dev::AddLuaFunction("PSTF_UiSound", &LuaUiSound);
  dev::AddLuaFunction("PSTF_ChannelGain", &LuaChannelGain);
}

}  // namespace pstf::sound
