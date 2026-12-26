// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/engine_names.h"
#include "mini_test.h"

using namespace pstf;

TEST_CASE("engine names: resource names of other mods") {
  CHECK(ResName("AR0500\0\0") == "AR0500");
  CHECK(ResName("arg-k1\0\0") == "ARG-K1");
  CHECK(ResName("A_B#1!~$") == "A_B#1!~$");
  CHECK(ResName("ABCDEFGHIJ") == "ABCDEFGH");  // eight bytes, no end mark
  CHECK(ResName("").empty());
  for (const char* bad : {"..\\AR05", "AR/05", "C:AR05", "AR 05", "AR05.", "AR\x01", "AR\xFF"}) CHECK_MSG(ResName(bad).empty(), bad);
}

TEST_CASE("engine names: an animation id's RESDATA section") {
  CHECK(AnimSection(0xF024) == 36 && AnimSection(36) == 36 && AnimSection(0xF22E) == 558 && AnimSection(558) == 558);
  CHECK(AnimSection(0xF124) == 0x124);  // Blizzard in Baator's, not Ignus
  CHECK(AnimSection(0xE240) == 0xE240 && AnimSection(-1) == -1);
}

TEST_CASE("engine names: the light map is never read past its last row") {
  // the crash of 2026-12-26: 171 rows of 12 px, row 171 asked for
  CHECK(LightMapInside(170 * 12 + 6, 12, 171) == 170 * 12 - 1);
  bool inside = true;
  for (int y = -20; y < 171 * 12 + 400; ++y) inside = inside && LightMapInside(y, 12, 171) / 12 + 1 <= 170;
  CHECK(inside);
  CHECK(LightMapInside(100, 12, 171) == 100 && LightMapInside(-5, 12, 171) == 0);
  CHECK(LightMapInside(5, 12, 1) == -1 && LightMapInside(5, 0, 10) == -1);
}
