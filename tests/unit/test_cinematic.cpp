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
  CHECK(SkipZoom(true, true, false, 2.0f));
  CHECK(!SkipZoom(true, true, false, 0.0f));
  CHECK(!SkipZoom(false, true, false, 2.0f));
  CHECK(!SkipZoom(true, false, false, 2.0f));
  CHECK(!SkipZoom(true, true, true, 0.47f));  // a painted scene always zooms
}

TEST_CASE("cinematic: scenes painted for the zoomed view") {
  // return addresses of SetZoom calls seen in the log
  CHECK(FindPaintedScene(0x14026EDD9ull) != nullptr);  // Deathbolt
  CHECK(FindPaintedScene(0x140269315ull) != nullptr);  // Celestial Host
  CHECK(FindPaintedScene(0x14026C461ull) != nullptr);
  const PaintedScene* ice = FindPaintedScene(0x140277D94ull);
  CHECK(ice != nullptr);
  CHECK(FindPaintedScene(0x140276C10ull) == nullptr);  // Rune of Torment
  CHECK(FitZoom(ice, 0.5f, 0.47f) == 0.47f);  // 640 px of ice fill the width
  CHECK(FitZoom(ice, 0.5f, 0.7f) == 0.5f);
  CHECK(FitZoom(ice, 0.87f, 0.47f) == 0.87f);  // the way back
  CHECK(FitZoom(FindPaintedScene(0x14026EDD9ull), 0.5f, 0.47f) == 0.5f);
  CHECK(FitZoom(nullptr, 0.5f, 0.47f) == 0.5f);
}

TEST_CASE("cinematic: the way back to the player's zoom") {
  CHECK(ZoomBackStep(0.5f, 1.0f, 0.1f) == 0.55f);
  CHECK(ZoomBackStep(0.99f, 1.0f, 0.1f) == 1.0f);  // exactly there
  CHECK(ZoomBackStep(1.01f, 1.0f, 0.1f) == 1.0f);
  CHECK(ZoomBackStep(0.5f, 1.0f, 5.0f) == 0.55f);  // a long frame is no jump
}

TEST_CASE("cinematic: white-outs as a veil") {
  CHECK(WhiteOut(0, 1.0f, 0, 1.0f) == 0.0f);
  CHECK(WhiteOut(20, 1.2f, 20, 1.2f) == 0.0f);  // the player's own brighter setting
  const float w = WhiteOut(64, 1.0f, 0, 1.0f);  // 9 x
  CHECK(w > 0.88f && w < 0.90f);
  CHECK(WhiteOut(64, 2.0f, 0, 1.0f) > w);
  CHECK(WhiteOut(0, 2.0f, 0, 1.0f) == 0.5f);
  CHECK(WhiteOut(0, 0.5f, 0, 1.0f) == 0.0f);  // darker: not ours
}

TEST_CASE("cinematic: a screen tint always gets back to the light") {
  // Infernal Orb at night: 0x0064FF -> 0xC86464, the spell's step for red was 0
  CHECK(TintStep(0, 0xFF, 0x64) == -4);
  CHECK(TintStep(0, 0x00, 0xC8) == 4);
  CHECK(TintStep(0, 0x64, 0x64) == 0);
  CHECK(TintStep(-8, 0xFF, 0x64) == -8);
}

TEST_CASE("cinematic: UI kept only during the spell freeze") {
  CHECK(ShowUi(true, true, true));
  CHECK(!ShowUi(true, false, true));  // a dialogue or container hides it: left alone
  CHECK(!ShowUi(true, true, false));
  CHECK(!ShowUi(false, true, true));
}

TEST_CASE("cinematic: a missile's floor light takes the missile's colour") {
  CHECK(TintFloorLight(0xFFFFFF, FindFloorLight("FRBLYLLO")) == 0x59CCFF);  // 0x00BBGGRR: orange
  CHECK(TintFloorLight(0x808080, FindFloorLight("FRBLBLUE")) == 0x805339);
  CHECK(TintFloorLight(0xFFFF83, FindFloorLight("FRBLYLLO")) == 0x4AAAD5);  // the engine's cyan on a red-lit floor: still orange
  CHECK(FindFloorLight("SPMAGMIS") != nullptr);
  CHECK(FindFloorLight("ARROWX") == nullptr);
  CHECK(TintFloorLight(0x123456, nullptr) == 0x123456);  // any other projectile: the engine's own
}
