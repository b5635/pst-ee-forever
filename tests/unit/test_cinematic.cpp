// SPDX-License-Identifier: GPL-2.0-or-later
#include "mini_test.h"
#include "modules/cinematic/cinematic_logic.h"

using namespace pstf::cinematic;

TEST_CASE("cinematic: flash frames follow CGameArea::Render") {
  // Ax of Torment: SetScreenFlash(1, 0, blue) = one frame
  CHECK(FlashDraws(1, 0));
  CHECK(FlashAfter(1) == 0);
  CHECK(!FlashDraws(0, 0));
  // count below fade never draws on Windows (no fading branch)
  CHECK(!FlashDraws(2, 3));
  CHECK(FlashDraws(3, 3));
  CHECK(!FlashDraws(-1, 0));
}

TEST_CASE("cinematic: flash strength") {
  CHECK(FlashAlpha(70) == 0.7f);
  CHECK(FlashAlpha(100) == 1.0f);
  CHECK(FlashAlpha(250) == 1.0f);
  CHECK(FlashAlpha(0) == 0.05f);
  CHECK(FlashSoftened(true, 70));
  CHECK(!FlashSoftened(true, 100));
  CHECK(!FlashSoftened(false, 70));
}

TEST_CASE("cinematic: zoom from spell code only") {
  const uint64_t lo = 0x14025F000ull, hi = 0x140286000ull;
  CHECK(FromSpellCode(0x140276C10ull, lo, hi));   // inside CPsSpellRuneOfTorment::AIUpdate
  CHECK(!FromSpellCode(0x140353C00ull, lo, hi));  // CScreenWorld::AsynchronousUpdate
  CHECK(!FromSpellCode(0x1401A40F0ull, lo, hi));  // CGameArea::ZoomIn
  CHECK(SkipZoom(true, true, 2.0f));
  CHECK(!SkipZoom(true, true, 0.0f));
  CHECK(!SkipZoom(false, true, 2.0f));
  CHECK(!SkipZoom(true, false, 2.0f));
}

TEST_CASE("cinematic: UI kept only during the spell freeze") {
  CHECK(ShowUi(true, true, true));
  CHECK(!ShowUi(true, false, true));  // a dialogue or container hides it: left alone
  CHECK(!ShowUi(true, true, false));
  CHECK(!ShowUi(false, true, true));
}
