// SPDX-License-Identifier: GPL-2.0-or-later
// Distance, walls and echo of an area's sounds (space_logic.h).
#include "mini_test.h"
#include "modules/sound/space_logic.h"

using namespace pstf::sound;

namespace {
bool Near(double a, double b, double by = 0.001) { return std::fabs(a - b) <= by; }
// OpenAL's inverse distance clamped, as the engine asks for it (0xD002), for a sound `dx` px from the middle.
double Gain(double dx, float scale) {
  const double near_d = kNearDistance * scale, d = std::sqrt(dx * dx + double(kEarHeight * scale) * (kEarHeight * scale));
  return near_d / std::max(near_d, d);
}
}  // namespace

TEST_CASE("sound space: a view 1280 wide keeps the engine's numbers") {
  CHECK(ViewScale(1280) == 1.0f && ViewScale(0) == 1.0f);
  CHECK(HeardWithin(768, 0, 0) == 768 && HeardWithin(1440, 0, 0) == 1440);
}

TEST_CASE("sound space: the same place on the screen is equally loud at any zoom") {
  for (int w : {626, 890, 1536, 2560, 3584}) {
    CHECK(Near(Gain(0, ViewScale(w)), Gain(0, 1)));
    CHECK(Near(Gain(w / 2.0, ViewScale(w)), Gain(640, 1)));
    CHECK(Near(Gain(w / 4.0, ViewScale(w)), Gain(320, 1)));
  }
  CHECK(Gain(1536, 1) < 0.6 * Gain(1536, ViewScale(3072)));  // the engine's: half as loud at the edge of a view zoomed out
}

TEST_CASE("sound space: the corners of the picture are heard, never less than the engine's range") {
  CHECK(HeardWithin(768, 890, 682) == 768);
  CHECK(HeardWithin(768, 3072, 2352) == 2418);  // the corner is 1934 away; the engine stops at 768
  CHECK(HeardWithin(768, 8964, 5043) == 3750);
}

TEST_CASE("sound space: a wall takes the high notes, and comes and goes in steps") {
  CHECK(MuffleFor(0).gain == 1 && MuffleFor(0).treble == 1);
  CHECK(Near(MuffleFor(1).gain, 0.65) && Near(MuffleFor(1).treble, 0.15));
  CHECK(Near(MuffleStep(0, true, 50), 0.25) && MuffleStep(0.9f, true, 50) == 1);
  CHECK(Near(MuffleStep(1, false, 50), 0.75) && MuffleStep(0.1f, false, 50) == 0);
}

TEST_CASE("sound space: the echo comes from the game's own table") {
  const auto rooms = ParseRooms(
      "2DA V1.0\r\n-1\r\n            ENVIRONMENT VOLUME     DECAY      DAMPING    REVERB_LEVEL \r\n"
      "NO_REVERB   GENERIC     0.0        0.0        0.0        0.0          \r\n"
      "SMALL_ROOM  CITY        0.10       1.0        0.40       1.0          \r\n"
      "MEDIUM_ROOM AUDITORIUM  0.15       1.5        0.50       1.0          \r\n"
      "LARGE_ROOM  AUDITORIUM  0.15       2.1        0.50       1.0          \r\n"
      "OUTSIDE     CITY        0.0        0.0        0.00       0.0          \r\n"
      "DUNGEON     AUDITORIUM  0.15       2.5        0.50       0.7          \r\n");
  CHECK(rooms.size() == 6);
  if (rooms.size() != 6) return;
  CHECK(!rooms[0].Echoes() && !rooms[4].Echoes() && rooms[5].name == "DUNGEON");
  const Echo small = EchoFor(rooms[1], 100), large = EchoFor(rooms[3], 100);
  CHECK(Near(small.gain, 0.4) && Near(small.decay, 1.0) && Near(small.treble, 0.6));
  CHECK(Near(large.gain, 0.6) && Near(large.decay, 2.1));
  CHECK(Near(EchoFor(rooms[5], 200).gain, 0.84) && EchoFor(rooms[3], 0).gain == 0 && EchoFor(rooms[4], 200).gain == 0);
}

TEST_CASE("sound space: an area's room is in its song block") {
  std::vector<unsigned char> are(0x200, 0);
  const char sig[] = "AREA";
  std::copy(sig, sig + 4, are.begin());
  are[0xBC] = 0x00, are[0xBD] = 0x01;
  are[0x150] = 5;
  CHECK(RoomOf(are) == 5);
  are[0x152] = 0x31;  // rubbish, as in AR1001
  CHECK(RoomOf(are) == -1);
  CHECK(RoomOf({}) == -1);
  are[0xBD] = 0x50;  // past the end
  are[0x152] = 0;
  CHECK(RoomOf(are) <= 0);
}

TEST_CASE("sound space: a sound with no place starts dry, whatever source it gets") {
  // the mixer reuses a finished voice's source: one behind a wall had our low-pass and the echo send on it
  for (float scale : {1.0f, 0.5f, 2.6f}) {
    const VoiceStart flat = StartFor(false, scale);
    CHECK(flat.dry);
    CHECK(!flat.near);  // its distance stays the engine's
    const VoiceStart placed = StartFor(true, scale);
    CHECK(!placed.dry);  // NewSound gives it its own walls and echo
    CHECK(placed.near == (scale != 1.0f));
  }
}

TEST_CASE("sound space: a party member's own voice is never behind a wall") {
  CHECK(OwnSpot(0, 0));
  CHECK(OwnSpot(30, -30));   // a voice placed a little off the feet
  CHECK(OwnSpot(48, 0));
  CHECK(!OwnSpot(49, 0));    // someone standing beside them is checked as before
  CHECK(!OwnSpot(200, 150));
}

TEST_CASE("sound space: a voice that gets a finished placed sound's numbers is not taken for it") {
  std::vector<LiveSound> live;
  const auto all = [](const LiveSound&) { return true; };  // OpenAL's answer when source and buffer numbers are both used again
  SoundStarted(live, {2, 7, false}, true, all);
  SoundStarted(live, {3, 8, true}, true, all);
  CHECK(live.size() == 2);
  SoundStarted(live, {2, 7, false}, false, all);  // a dialogue line on the same source and buffer
  CHECK(live.size() == 1 && live[0].source == 3);
  SoundStarted(live, {2, 9, false}, true, [](const LiveSound& s) { return s.source != 3; });  // 3 is over
  CHECK(live.size() == 1 && live[0].source == 2 && live[0].buffer == 9);
}
