// SPDX-License-Identifier: GPL-2.0-or-later
// The mod's own interface sounds (roll results, saving throws, the spell mantle, the combat mode button,
// a buff or debuff wearing off, paralysis): which recording
// in sounds/ each is, and the game resource it ships as (data/override/PF*.WAV, made by tools/make_ui_sounds.py, which reads
// this table). Pure: unit-tested, no engine access.
#pragma once
#include <cstddef>
#include <string_view>

namespace pstf::sound {

enum class UiSound { CheckSuccess, CheckFailed, CheckSuccessSkipped, CheckFailedSkipped, SaveSuccess, SaveFailed, SpellResist,
                     TurnBasedEnter, TurnBasedExit, WearOff, Paralyze };

struct UiSoundFile {
  UiSound id;
  const char* file;    // the recording in sounds/ (also shipped in pst_forever\sounds for the options window's samples)
  const char* resref;  // override\RESREF.WAV: what the game's mixer plays
};

inline constexpr UiSoundFile kUiSounds[] = {
    {UiSound::CheckSuccess, "check_success.wav", "PFRLOK"},
    {UiSound::CheckFailed, "check_failed.wav", "PFRLNO"},
    {UiSound::CheckSuccessSkipped, "check_success_skipped.wav", "PFRLOKS"},
    {UiSound::CheckFailedSkipped, "check_failed_skipped.wav", "PFRLNOS"},
    {UiSound::SaveSuccess, "save_success.wav", "PFSAVOK"},
    {UiSound::SaveFailed, "save_failed.wav", "PFSAVNO"},
    {UiSound::SpellResist, "spell_resist.wav", "PFRESIST"},
    {UiSound::TurnBasedEnter, "turn_based_enter.wav", "PFTBON"},
    {UiSound::TurnBasedExit, "turn_based_exit.wav", "PFTBOFF"},
    {UiSound::WearOff, "buff_wear_off.wav", "PFWEAR"},
    {UiSound::Paralyze, "paralyze.wav", "PFPARLYZ"},
};

// Sounds of one slot cut each other. A status sound comes right after a failed save's or in the middle of a roll, so each has
// a slot of its own and never cuts a verdict short.
inline constexpr int kUiSoundSlots = 3;
constexpr int UiSoundSlot(UiSound s) { return s == UiSound::WearOff ? 1 : s == UiSound::Paralyze ? 2 : 0; }

inline const UiSoundFile* UiSoundInfo(UiSound s) {
  for (const UiSoundFile& f : kUiSounds)
    if (f.id == s) return &f;
  return nullptr;
}
// By the recording's name ("check_success.wav") or the resource's ("PFRLOK"), any case; null if none.
inline const UiSoundFile* UiSoundNamed(std::string_view name) {
  auto ieq = [](std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t k = 0; k < a.size(); ++k) {
      char x = a[k], y = b[k];
      if (x >= 'a' && x <= 'z') x = static_cast<char>(x - 32);
      if (y >= 'a' && y <= 'z') y = static_cast<char>(y - 32);
      if (x != y) return false;
    }
    return true;
  };
  for (const UiSoundFile& f : kUiSounds)
    if (ieq(name, f.file) || ieq(name, f.resref)) return &f;
  return nullptr;
}

}  // namespace pstf::sound
