// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/engine_names.h"
#include "modules/sound/footstep_logic.h"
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

TEST_CASE("footsteps: who has no feet on the floor") {
  using sound::NoFeet;
  for (int id : {0xF02E, 0xF024, 0xF00C, 0xF00E, 0xF027, 0xF041, 0xF046, 0xF80E}) CHECK_MSG(NoFeet(id), std::to_string(id));
  // 77 = Fell, a dabus who walks; 52 Nordom; 0xF12E and 0xE224 are other mods' creatures
  for (int id : {0xF04D, 0xF034, 0xF12E, 0xE224, 0x0B00, 0xF03E}) CHECK_MSG(!NoFeet(id), std::to_string(id));
}

TEST_CASE("footsteps: the floor and the armour pick the sound") {
  using sound::StepName;
  CHECK(StepName(0xF002, 7, 0) == "PFSS1" && StepName(0xF002, 3, 5) == "PFSW6" && StepName(0xF002, 1, 6) == "PFSD1");  // Annah
  CHECK(StepName(0xF00D, 7, 2) == "PFSSC3");                                        // Dak'kon rings like mail when hit
  CHECK(StepName(0xF047, 4, 1) == "PFSTP2" && StepName(0xF034, 15, 0) == "PFSGP1");  // Vhailor, Nordom: plate
  CHECK(StepName(0xF002, 6, 4) == "PFSA5" && StepName(0xF002, 6, 5) == "PFSA1");     // five takes of water
  CHECK(StepName(0xF02E, 7, 0).empty() && StepName(0xF024, 1, 3).empty());           // Morte, Ignus
  for (int terrain : {0, 8, 10, 13, -1, 99}) CHECK_MSG(StepName(0xF002, terrain, 0).empty(), std::to_string(terrain));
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
