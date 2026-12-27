// SPDX-License-Identifier: GPL-2.0-or-later
// [sound] duck: music and background sounds under voice lines (duck_logic.h).
#include "mini_test.h"
#include "modules/sound/duck_logic.h"

using namespace pstf::sound;

namespace {
bool Near(double a, double b, double by = 0.001) { return std::fabs(a - b) <= by; }
// Steps of 10 ms for `ms`, a voice playing or not; the level after.
float Run(Ducker* d, bool voice, int percent, int ms) {
  for (int t = 0; t < ms; t += 10) d->Step(voice, percent, 10);
  return d->level;
}
}  // namespace

TEST_CASE("duck: the shipped default lowers music and background sounds to 40 %") {
  CHECK(kDuckDefault == 60);
  CHECK(Near(DuckFloor(kDuckDefault), 0.4));
  CHECK(DuckFloor(0) == 1.0f && DuckFloor(100) == 0.0f);
  CHECK(DuckFloor(-5) == 1.0f && DuckFloor(250) == 0.0f);  // out of range is clamped
}

TEST_CASE("duck: down in 300 ms while a voice plays, held, then up in 1.2 s after the hold") {
  Ducker d;
  CHECK(d.Resting());
  CHECK(Near(Run(&d, true, 60, 100), 1 - 100.0 / 300));  // goes down at the full range per 300 ms
  CHECK(Near(Run(&d, true, 60, 200), 0.4));              // and stops at the floor
  CHECK(Near(Run(&d, true, 60, 5000), 0.4));             // stays there while the line plays
  CHECK(Near(Run(&d, false, 60, 600), 0.4));             // the gap between two lines: still down
  CHECK(Near(Run(&d, false, 60, 600), 0.4 + 600.0 / 1200, 0.011));  // then slowly back
  CHECK(Near(Run(&d, false, 60, 1000), 1.0));
  CHECK(d.Resting());
}

TEST_CASE("duck: a new line during the way back takes it down again") {
  Ducker d;
  Run(&d, true, 60, 400);
  Run(&d, false, 60, 900);  // hold over, 300 ms back up: 0.65
  CHECK(Near(d.level, 0.65, 0.011));
  CHECK(Near(Run(&d, true, 60, 100), 0.4, 0.011));  // down at the fast pace
}

TEST_CASE("duck: off lowers nothing, and turning it off while lowered brings the sound back") {
  Ducker d;
  CHECK(Run(&d, true, 0, 2000) == 1.0f);
  Run(&d, true, 60, 500);
  CHECK(Near(d.level, 0.4));
  CHECK(Near(Run(&d, true, 0, 1200), 1.0));  // a voice still plays, but nothing is lowered any more
  Run(&d, true, 30, 500);
  CHECK(Near(d.level, 0.7));  // another amount: that floor
}

TEST_CASE("duck: a long frame moves the level only as far as 100 ms do") {
  Ducker d;
  d.Step(true, 60, 5000);
  CHECK(Near(d.level, 1 - 100.0 / 300));
  d.Step(true, 60, -20);  // a clock that steps back changes nothing
  CHECK(Near(d.level, 1 - 100.0 / 300));
}

TEST_CASE("duck: a source keeps the engine's volume as its base, also when a slider moves") {
  GainTrack t;
  CHECK(Near(DuckedGain(&t, 0.8f, 0.5f), 0.4));  // first look: the engine's 0.8, lowered by half
  CHECK(Near(DuckedGain(&t, 0.4f, 0.4f), 0.32));  // it still has ours: the base stays 0.8
  CHECK(Near(t.base, 0.8));
  CHECK(Near(DuckedGain(&t, 0.6f, 0.4f), 0.24));  // the engine set 0.6 (the slider, a music fade): the new base
  CHECK(Near(t.base, 0.6));
  CHECK(Near(DuckedGain(&t, 0.24f, 1.0f), 0.6));  // back to full: the engine's own volume
}

TEST_CASE("duck: background channels are the AMB.. rows of SNDCHANN.2DA, counted from 0") {
  const std::string table =
      "2DA V1.0\r\n0\r\n            VOLUME  3D_SOUND\r\nNARRATIO    100     0\r\nAMBIENTS    100     1\r\nSWINGS      100     1\r\n"
      "\r\nGUI         100     0\r\nambientn    100     0\r\n";
  const std::vector<int> c = AmbientChannels(table);
  CHECK(c.size() == 2);
  CHECK(c[0] == 1 && c[1] == 4);  // the blank line is no row; names in any case
  CHECK(AmbientChannels("").empty());
  CHECK(AmbientChannels("2DA V1.0\n0\nVOLUME\n").empty());
}

TEST_CASE("duck: readings always lower the music, the dialogue channel only in a dialogue") {
  CHECK(LowersMusic(0, false) && LowersMusic(0, true));
  CHECK(LowersMusic(7, true));
  CHECK(!LowersMusic(7, false));  // a fight: creatures' cries, the critical miss sound
  for (const bool dlg : {false, true})
    for (int c = 1; c <= 20; ++c)  // menus, hits, ambients, rain; 8 and up = the party's own voices
      if (c != 7) CHECK(!LowersMusic(c, dlg));
}
