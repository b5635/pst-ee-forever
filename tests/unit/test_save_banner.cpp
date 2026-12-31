// SPDX-License-Identifier: GPL-2.0-or-later
// L0 tests for the saving-throw banner (src/modules/tbc/save_banner.h). Timings from the reference clip at 30 fps:
// visible from 0, verdict (frame turns red / cyan) at frame 21 = 0.70 s, hand settled by 0.9 s, fade-out over the
// last 0.2 s of 3.0 s; frames of tools/make_save_bams.py (32: 0..30 at 30 fps, 31 settled).
#include "engine/save_rolls.h"
#include "mini_test.h"
#include "modules/tbc/save_banner.h"

using namespace pstf::tbc;

TEST_CASE("save banner text: success and failure, the engine's number, the save's name") {
  CHECK(SaveBannerText(true, 18, 2) == "Save Success: 18 (Death)");
  CHECK(SaveBannerText(false, 12, 2) == "Save Failed: 12 (Death)");
  CHECK(SaveBannerText(false, 3, 0) == "Save Failed: 3 (Spell)");
  CHECK(SaveBannerText(true, 20, 1) == "Save Success: 20 (Breath)");
  CHECK(SaveBannerText(true, 9, 3) == "Save Success: 9 (Wands)");
  CHECK(SaveBannerText(true, 15, 4) == "Save Success: 15 (Polymorph)");
  CHECK(SaveBannerText(true, 15, -1) == "Save Success: 15 (Save)");
}

TEST_CASE("save banner icon frames follow the clip at 30 fps, then hold") {
  CHECK(SaveIconFrame(0) == 0);
  CHECK(SaveIconFrame(kSaveVerdictMs) == 21);
  CHECK(SaveIconFrame(1000) == 30);
  CHECK(SaveIconFrame(1034) == 31);
  CHECK(SaveIconFrame(2500) == 31);
}

TEST_CASE("save banner sound: at once by default, else after the delay") {
  CHECK(SaveSoundDue(0, 0));
  CHECK(SaveSoundDue(0, -5));
  CHECK(!SaveSoundDue(699, 700));
  CHECK(SaveSoundDue(700, 700));
}

TEST_CASE("save banner: fades in, holds still, fades out, gone at 3 s") {
  CHECK(SaveBannerAlpha(0) == 0.0);
  CHECK(SaveBannerAlpha(75) == 0.5);
  CHECK(SaveBannerAlpha(150) == 1.0);
  CHECK(SaveBannerAlpha(2799) == 1.0);
  CHECK(SaveBannerAlpha(2900) == 0.5);
  CHECK(SaveBannerAlpha(3000) == 0.0);
  CHECK(SaveBannerAlpha(5000) == 0.0);
}

TEST_CASE("save banner: one spell's effects share a roll, a later save gets its own banner") {
  CHECK(SaveBannerSameRoll(0, true));
  CHECK(SaveBannerSameRoll(299, true));
  CHECK(!SaveBannerSameRoll(300, true));
  CHECK(!SaveBannerSameRoll(0, false));  // another number: another roll
}

TEST_CASE("save banner: one throw checked with several bonuses is one banner, failed if any part got through") {
  CHECK(MergeSave(true, 0, true, true, true, false) == SaveMerge::TurnFailed);  // Litany: 18 saved, then 18 - 3 = 15 failed
  CHECK(MergeSave(true, 0, true, true, false, true) == SaveMerge::Keep);        // the other way round
  CHECK(MergeSave(true, 299, true, true, true, true) == SaveMerge::Keep);
  CHECK(MergeSave(true, 300, true, true, true, false) == SaveMerge::New);  // a later throw
  CHECK(MergeSave(true, 0, false, true, true, false) == SaveMerge::New);   // another kind of save
  CHECK(MergeSave(true, 0, true, false, true, false) == SaveMerge::New);   // another d20
  CHECK(MergeSave(false, 0, true, true, true, false) == SaveMerge::New);   // the option off
}

// One CheckSave call as the engine makes it: rolls in argument order death, wands, poly, breath, spell.
static std::string BannerOf(uint32_t flags, int made_arg) {
  uint8_t before[5] = {11, 12, 13, 14, 15}, after[5] = {11, 12, 13, 14, 15};
  if (made_arg >= 0) after[made_arg] |= 0x80;
  const auto r = pstf::engine::ReadSaveRoll(flags, before, after);
  return SaveBannerText(made_arg >= 0, r.roll, r.bit);
}

TEST_CASE("save rolls: each save bit reads its own CheckSave argument") {
  CHECK(BannerOf(0x04, 0) == "Save Success: 11 (Death)");  // was shown as Polymorph
  CHECK(BannerOf(0x04, -1) == "Save Failed: 11 (Death)");  // was the polymorph roll, 13
  CHECK(BannerOf(0x08, 1) == "Save Success: 12 (Wands)");
  CHECK(BannerOf(0x10, 2) == "Save Success: 13 (Polymorph)");
  CHECK(BannerOf(0x10, -1) == "Save Failed: 13 (Polymorph)");
  CHECK(BannerOf(0x02, 3) == "Save Success: 14 (Breath)");
  CHECK(BannerOf(0x01, 4) == "Save Success: 15 (Spell)");
  uint8_t b[5] = {11, 12, 13, 14, 15};
  CHECK(pstf::engine::ReadSaveRoll(0x04, b, b).arg == 3);
  CHECK(pstf::engine::ReadSaveRoll(0x01, b, b).arg == 7);
  CHECK(pstf::engine::ReadSaveRoll(0, b, b).bit == -1);
}
