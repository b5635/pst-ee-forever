// SPDX-License-Identifier: GPL-2.0-or-later
// The mod's own interface sounds go through the game's mixer as override\PF*.WAV (ui_sound_logic.h); tests/tools/test_ui_sounds.py
// checks the files and that nothing plays past the mixer.
#include <set>
#include <string>

#include "mini_test.h"
#include "modules/sound/ui_sound_logic.h"

using namespace pstf::sound;

TEST_CASE("ui sounds: every sound has a game resource of its own") {
  std::set<std::string> names;
  for (UiSound s : {UiSound::CheckSuccess, UiSound::CheckFailed, UiSound::CheckSuccessSkipped, UiSound::CheckFailedSkipped,
                    UiSound::SaveSuccess, UiSound::SaveFailed, UiSound::SpellResist, UiSound::TurnBasedEnter, UiSound::TurnBasedExit,
                    UiSound::WearOff, UiSound::Paralyze}) {
    const UiSoundFile* f = UiSoundInfo(s);
    CHECK(f != nullptr);
    if (!f) continue;
    const std::string res = f->resref;
    CHECK(res.size() <= 8 && res.rfind("PF", 0) == 0);
    names.insert(res);
  }
  CHECK(names.size() == sizeof kUiSounds / sizeof kUiSounds[0]);  // no two share one
}

TEST_CASE("ui sounds: a status sound never cuts a roll's or a save's, nor the other one") {
  for (const UiSoundFile& f : kUiSounds) {
    CHECK(UiSoundSlot(f.id) >= 0 && UiSoundSlot(f.id) < kUiSoundSlots);
    if (f.id != UiSound::WearOff) CHECK(UiSoundSlot(f.id) != UiSoundSlot(UiSound::WearOff));
    if (f.id != UiSound::Paralyze) CHECK(UiSoundSlot(f.id) != UiSoundSlot(UiSound::Paralyze));
  }
  CHECK(UiSoundSlot(UiSound::CheckSuccess) == UiSoundSlot(UiSound::CheckSuccessSkipped));  // a skipped roll cuts the full one
}

TEST_CASE("ui sounds: found by the recording's name or the resource's, any case") {
  CHECK(UiSoundNamed("check_success.wav") == UiSoundInfo(UiSound::CheckSuccess));
  CHECK(UiSoundNamed("CHECK_FAILED_SKIPPED.WAV") == UiSoundInfo(UiSound::CheckFailedSkipped));
  CHECK(UiSoundNamed("pftbon") == UiSoundInfo(UiSound::TurnBasedEnter));
  CHECK(std::string(UiSoundInfo(UiSound::SpellResist)->resref) == "PFRESIST");
  CHECK(UiSoundNamed("check_success") == nullptr);
  CHECK(UiSoundNamed("") == nullptr);
}
