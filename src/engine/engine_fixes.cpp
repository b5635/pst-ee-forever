// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/engine_fixes.h"

#include "core/log.h"
#include "core/patch.h"
#include "engine/sprite_ptr.h"
#include "engine/symbols.h"

namespace pstf::engine {

namespace {

template <typename T>
T& At(uint64_t p, uint32_t off) { return *reinterpret_cast<T*>(p + off); }

bool g_sound_fix = true;
uint64_t g_sound_caught = 0;

// GetActionSoundExists (lin 49CE60 / win 140392A70) returns this field; AIUpdate asks it before it takes one of the sounds.
int __fastcall ActionSoundExists(uint64_t anim) {
  const int count = At<int32_t>(anim, sym::kOffAnimActionSounds);
  if (g_sound_fix && (count < 0 || count > sym::kActionSoundsMax)) {
    if (++g_sound_caught <= 5) Log("engine: a new body with no action yet has no action sound (its number of sounds was %d)", count);
    At<int32_t>(anim, sym::kOffAnimActionSounds) = 0;
    At<int32_t>(anim, sym::kOffAnimActionSoundOn) = 0;
  }
  return At<int32_t>(anim, sym::kOffAnimActionSoundOn);
}

using SndWalkFn = char*(__fastcall*)(uint64_t anim, char* name, int16_t terrain);
SndWalkFn g_snd_walk = nullptr;
StepFn g_step = nullptr;
int g_step_walk = 1, g_step_run = 1;

bool g_music_fix = true;
uint64_t g_music_caught = 0;
int g_music_hz = 44100;  // of the last song file
#ifdef PSTF_LINUX_GAME
using MusicFile = int64_t;
#else
using MusicFile = uint32_t;
#endif
using MusicAskFn = int64_t(__fastcall*)(MusicFile file);
MusicAskFn g_music_hz_of = nullptr, g_music_tell_of = nullptr;

bool NoMusicFile(MusicFile file) {
  if (file || !g_music_fix) return false;
  if (++g_music_caught == 1) Log("engine: music with no song file (stopped with no song loaded, or the file did not open): silence");
  return true;
}

int64_t __fastcall MusicFrequency(MusicFile file) {
  if (NoMusicFile(file)) return g_music_hz;
  const int64_t hz = g_music_hz_of(file);
  if (file && static_cast<int32_t>(hz) > 0) g_music_hz = static_cast<int32_t>(hz);
  return hz;
}

int64_t __fastcall MusicTell(MusicFile file) { return NoMusicFile(file) ? 0 : g_music_tell_of(file); }

char* __fastcall SndWalk(uint64_t anim, char* name, int16_t terrain) {
  return g_step(At<uint16_t>(anim, sym::kOffAnimId), terrain, name) ? name : g_snd_walk(anim, name, terrain);
}

// By the cycle on screen, not the running flag: a body with no run animation runs with its walk's frames.
int __fastcall SndWalkFreq(uint64_t anim) {
  return At<int16_t>(anim, sym::kOffAnimCycle) == sym::kAnimCycleRun ? g_step_run : g_step_walk;
}

}  // namespace

bool InstallSteps(StepFn step, int walk, int run) {
  g_step = step;
  g_step_walk = walk;
  g_step_run = run;
  for (const auto& s : sym::kData)
    if (s.rva == sym::kRvaSlotSndWalk) g_snd_walk = reinterpret_cast<SndWalkFn>(ReplacePointer(s, reinterpret_cast<void*>(&SndWalk)));
  if (!g_snd_walk) return false;
  bool paced = false;
  for (const auto& s : sym::kData)
    if (s.rva == sym::kRvaSlotSndWalkFreq) paced = ReplacePointer(s, reinterpret_cast<void*>(&SndWalkFreq)) != 0;
  if (!paced) Log("engine: footsteps: the step interval's bytes differ, a step on every tick");
  return true;
}

bool InstallActionSoundFix() {
  bool ok = false;
  for (const auto& s : sym::kData)
    if (s.rva == sym::kRvaSlotActionSoundExists) ok = ReplacePointer(s, reinterpret_cast<void*>(&ActionSoundExists)) != 0;
  Log("engine: action sounds of a new body %s", ok ? "checked" : "as the game has them (the bytes differ)");
  return ok;
}

void ActionSoundFix(int set, bool* on, uint64_t* caught) {
  if (set >= 0) g_sound_fix = set != 0;
  *on = g_sound_fix;
  *caught = g_sound_caught;
}

bool SpoilActionSounds(int32_t id, int32_t count, int32_t frame) {
  const uint64_t sprite = LookupSprite(id);
  const uint64_t anim = PlausiblePtr(sprite) ? At<uint64_t>(sprite, sym::kOffSpriteAnim) : 0;
  if (!PlausiblePtr(anim) || At<uint64_t>(anim, 0) != sym::kVaAnimPstVtable) return false;
  At<int32_t>(anim, sym::kOffAnimActionSounds) = count;
  At<int32_t>(anim, sym::kOffAnimActionSoundFrame) = frame;
  At<int32_t>(anim, sym::kOffAnimActionSoundOn) = 1;
  return true;
}

bool InstallMusicFix() {
  const auto redirect = [](uint32_t rva, MusicAskFn ours) {
    for (const auto& s : sym::kAll)
      if (s.rva == rva)
        return reinterpret_cast<MusicAskFn>(s.bytes[0] == 0xE9 ? RedirectJump(s, reinterpret_cast<void*>(ours))
                                                               : RedirectCall(s, reinterpret_cast<void*>(ours)));
    return MusicAskFn(nullptr);
  };
  g_music_hz_of = redirect(sym::kRvaMusicFrequencyCall, &MusicFrequency);
  g_music_tell_of = redirect(sym::kRvaMusicTellCall, &MusicTell);
  const bool ok = g_music_hz_of && g_music_tell_of;
  Log("engine: music with no song file %s", ok ? "checked" : "NOT checked everywhere (the bytes differ)");
  return ok;
}

void MusicFix(int set, bool* on, uint64_t* caught) {
  if (set >= 0) g_music_fix = set != 0;
  *on = g_music_fix;
  *caught = g_music_caught;
}

#ifdef PSTF_LINUX_GAME
namespace {

template <typename F>
F Virtual(uint64_t obj, uint32_t slot) { return reinterpret_cast<F>(At<uint64_t>(At<uint64_t>(obj, 0), slot)); }

// CMessageColorReset::Run: another player's creature gets its own colours back, as the Windows game does it (140234060).
void ColourResetRun(uint64_t msg) {
  const uint64_t sprite = LookupSprite(At<int32_t>(msg, 8));
  const uint64_t anim = PlausiblePtr(sprite) ? At<uint64_t>(sprite, sym::kOffSpriteAnim) : 0;
  if (!PlausiblePtr(anim)) return;
  for (int i = 0; i < 8; ++i)
    Virtual<void (*)(uint64_t, uint8_t, uint8_t)>(anim, sym::kVtAnimColourRange)(anim, static_cast<uint8_t>(i),
                                                                              At<uint8_t>(sprite, sym::kOffSpriteColourBytes + i));
  Virtual<void (*)(uint64_t)>(anim, sym::kVtAnimClearColours)(anim);
  static bool told = false;
  if (!told) Log("mp: colours of another player's creature put back (%X)", At<uint32_t>(msg, 8));
  told = true;
}

}  // namespace

bool InstallLinuxFixes() {
  bool colours = false, slot = false;
  for (const auto& s : sym::kData)
    if (s.rva == sym::kRvaColourResetRun) colours = ReplacePointer(s, reinterpret_cast<void*>(&ColourResetRun)) != 0;
  for (const auto& s : sym::kAll)
    if (s.rva == sym::kRvaSlotReplyCopyLen) {
      const uint8_t two[] = {0xBA, 0x02, 0x00, 0x00, 0x00};  // mov edx, 2: the bytes the number has and the game reads
      slot = CheckSymbol(s) && PatchCode(s, two, sizeof(two));
    }
  Log("engine: the Linux game's own faults: colour reset without an end %s, slot reply that closes the game %s", colours ? "fixed" : "NOT fixed",
      slot ? "fixed" : "NOT fixed");
  return colours && slot;
}
#else
bool InstallLinuxFixes() { return true; }
#endif

}  // namespace pstf::engine
