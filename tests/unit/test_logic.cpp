// SPDX-License-Identifier: GPL-2.0-or-later
#include <algorithm>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

#include "core/ini.h"
#include "core/patch_math.h"
#include "engine/floater_owner.h"
#include "engine/symbols.h"
#include "mini_test.h"
#include "modules/smooth/smooth_logic.h"
#include "modules/tbc/camera_logic.h"
#include "modules/sound/sound_logic.h"
#include "modules/voice/voice_logic.h"

using namespace pstf;

TEST_CASE("rel32 target of the examine Fetch call is CTlkTable::Fetch") {
  // win 1402196FC: E8 3F 71 28 00 -> 1404A0840
  auto t = Rel32Target(sym::kImageBase + sym::kRvaExamineFetchCall, sym::kExamineFetchCallBytes);
  CHECK(t && *t == sym::kImageBase + sym::kRvaTlkFetch);
}

TEST_CASE("overhead text: the owner lookup in Render is GetShare, and only a creature passes it") {
  auto t = Rel32Target(sym::kImageBase + sym::kRvaFloatMsgOwnerCall, sym::kFloatMsgOwnerCallBytes);
  CHECK(t && *t == sym::kImageBase + sym::kRvaGetShare);
  const uint64_t sprite = sym::kVaSpriteVtable;
  CHECK(engine::FloaterOwnerCode(0, sprite, sprite) == 0);      // a creature: the engine reads its flag
  CHECK(engine::FloaterOwnerCode(0, sprite + 8, sprite) == 1);  // an area script's object: no flag to read
  CHECK(engine::FloaterOwnerCode(0, 0, sprite) == 1);
  CHECK(engine::FloaterOwnerCode(2, 0, sprite) == 2);           // not found: the engine's own code stays
}

TEST_CASE("rel32 encode round-trips and rejects out of range") {
  const uint64_t site = 0x1402196FC;
  auto rel = Rel32For(site, 0x1404A0840);
  CHECK(rel && *rel == 0x0028713F);
  CHECK(!Rel32For(site, site + 0x100000000ull));
  uint8_t insn[5] = {0xE8};
  const int32_t r = *Rel32For(site, 0x13FFF0000ull);
  memcpy(insn + 1, &r, 4);
  CHECK(*Rel32Target(site, insn) == 0x13FFF0000ull);
}

TEST_CASE("absolute jump encoding") {
  uint8_t j[kAbsJmpLen];
  WriteAbsJmp(j, 0x1122334455667788ull);
  const uint8_t want[kAbsJmpLen] = {0xFF, 0x25, 0, 0, 0, 0, 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11};
  CHECK(BytesEqual(j, want, kAbsJmpLen));
}

TEST_CASE("manifest entries have bytes and the entry patch fits") {
  for (const auto& s : sym::kAll) CHECK(s.len > 0 && s.rva > 0x1000);
  CHECK(sizeof sym::kEntryBytes == kAbsJmpLen);
}

TEST_CASE("ini parsing: sections, case, comments, BOM, bools") {
  auto ini = ParseIni("\xEF\xBB\xBF; c\n[Voice]\r\nExamine = 1 ; on\n[x]\nflag=off\nbad\n");
  CHECK(ini.at("voice.examine") == "1");
  CHECK(IniBool(ini, "voice.examine", false));
  CHECK(!IniBool(ini, "x.flag", true));
  CHECK(IniBool(ini, "x.missing", true));
  CHECK(!IniBool(ParseIni(""), "voice.examine", false));  // no ini = vanilla
}

TEST_CASE("ini integers: decimal, hex, negative, garbage falls back") {
  auto ini = ParseIni("[tbc]\nend_turn_key=0x23\nframes=60\nneg=-5\nbad=abc\nempty=\n");
  CHECK(IniInt(ini, "tbc.end_turn_key", 0) == 0x23);
  CHECK(IniInt(ini, "tbc.frames", 30) == 60);
  CHECK(IniInt(ini, "tbc.neg", 1) == -5);
  CHECK(IniInt(ini, "tbc.bad", 40) == 40);
  CHECK(IniInt(ini, "tbc.empty", 40) == 40);
  CHECK(IniInt(ini, "tbc.missing", 60) == 60);
}

TEST_CASE("tick pacer: accumulated real time spends one tick per world update") {
  // 16.67 ms iterations (60 Hz) with a 33.33 ms tick (fps 30): a tick is taken whenever the accumulated
  // time reaches tick_ms, so the long-run rate is the engine's own whatever the draw rate is.
  smooth::TickPacer c;
  const double tick = 1000.0 / 30.0, frame = 1000.0 / 60.0;
  CHECK(!c.Due(0.0, tick));  // first call: nothing accumulated yet
  int ticks = 0;
  for (int i = 1; i <= 601; ++i) ticks += c.Due(i * frame, tick) ? 1 : 0;
  CHECK(ticks == 300);  // 10 s (+ half a tick) of 60 Hz frames = 300 ticks at fps 30
  // Alpha is the leftover as a fraction of a tick.
  smooth::TickPacer a;
  CHECK(!a.Due(0.0, 25.0));
  CHECK(!a.Due(10.0, 25.0));
  CHECK(a.Alpha(25.0) == 0.4f);
  CHECK(a.Due(30.0, 25.0));  // 30 ms: one tick spent, 5 ms left
  CHECK(a.Alpha(25.0) == 0.2f);
  // A long stall is capped: at most four catch-up ticks, never a burst from a loading screen.
  smooth::TickPacer p;
  CHECK(!p.Due(1000.0, 25.0));
  CHECK(p.Due(1500.0, 25.0));  // 500 ms accumulated, capped to 100 ms
  CHECK(p.Due(1500.0, 25.0));
  CHECK(p.Due(1500.0, 25.0));
  CHECK(p.Due(1500.0, 25.0));  // budget spent down to 0
  CHECK(!p.Due(1500.0, 25.0));
  CHECK(p.Alpha(25.0) == 0.0f);
}

TEST_CASE("track: a walker stepping every other tick slides evenly over both ticks") {
  // The walk from the smooth_lock.lua trace (fps 30): x 2079.25 -> 2083.00 on tick 2, nothing on tick
  // 3, -> 2086.75 on tick 4. Shown over the 2-tick cadence, not over one tick and then a hold.
  smooth::Track t;
  t.Observe(7, 2075.5f, 100.0f, 1, 64.0f);  // first sight: shown where it is
  float x = 0, y = 0;
  t.At(1, 0.5f, &x, &y);
  CHECK(x == 2075.5f && y == 100.0f);
  t.Observe(7, 2079.25f, 100.0f, 2, 64.0f);  // a step after a 1-tick gap: span 1
  CHECK(t.span == 1);
  t.Observe(7, 2079.25f, 100.0f, 3, 64.0f);  // no step
  t.Observe(7, 2083.0f, 100.0f, 4, 64.0f);   // a step 2 ticks later: span 2
  CHECK(t.span == 2);
  CHECK(t.ax == 2079.25f && t.bx == 2083.0f);
  t.At(4, 0.0f, &x, &y);
  CHECK(x == 2079.25f);
  t.At(4, 0.5f, &x, &y);
  CHECK(x == 2080.1875f);  // a quarter of the way: 0.5 of 2 ticks
  t.Observe(7, 2083.0f, 100.0f, 5, 64.0f);  // the in-between tick: the slide goes on
  t.At(5, 0.0f, &x, &y);
  CHECK(x == 2081.125f);  // halfway, no hold
  t.At(5, 0.5f, &x, &y);
  CHECK(x == 2082.0625f);
  t.Observe(7, 2086.75f, 100.0f, 6, 64.0f);  // next step arrives exactly when the slide ends
  t.At(6, 0.0f, &x, &y);
  CHECK(x == 2083.0f);
  CHECK(t.ax == 2083.0f);
  // At rest it is shown exactly where the engine has it (the engine's int is the floor).
  t.At(9, 0.0f, &x, &y);
  CHECK(x == 2086.75f);
  CHECK(smooth::Pixel(x) == 2086);
  CHECK(smooth::Pixel(-0.25f) == -1);
}

TEST_CASE("walk: the accumulators count only while they land on the engine's own pixel") {
  // The engine's pos from the accumulators: x = acc >> 10, y = trunc(acc * 3 / 4) >> 10.
  CHECK(smooth::WalkPosX(2083 * 1024 + 1023) == 2083);
  CHECK(smooth::WalkPosY(400 * 1024) == 300);          // 400 * 0.75
  CHECK(smooth::WalkPosY(400 * 1024 + 1365) == 300);   // 1365 * 3 / 4 = 1023.75 -> 1023: still pixel 300
  CHECK(smooth::WalkPosY(400 * 1024 + 1366) == 301);   // 1024.5 -> 1024
  CHECK(smooth::WalkPosY(-4) == -1);                   // -12 / 4 = -3 (toward zero), >> 10 = -1
  float x = 0, y = 0;
  // Walking: they agree with pos, so the slide gets the fraction.
  CHECK(smooth::WalkExact(2083 * 1024 + 512, 400 * 1024 + 1024, 2083, 300, &x, &y));
  CHECK(x == 2083.5f && y == 300.75f);
  CHECK(smooth::Pixel(x) == 2083 && smooth::Pixel(y) == 300);
  // The walk ended on its end point a pixel above where the accumulators ran to (the player's report: drawn a
  // pixel low until the walk state cleared, then a hop up): pos wins, x and y are left alone.
  x = y = -7.0f;
  CHECK(!smooth::WalkExact(2083 * 1024 + 512, 401 * 1024 + 1400, 2083, 300, &x, &y));
  CHECK(x == -7.0f && y == -7.0f);
  CHECK(!smooth::WalkExact(2084 * 1024, 400 * 1024, 2083, 300, &x, &y));  // a pixel off across
  CHECK(!smooth::WalkExact(2082 * 1024, 400 * 1024, 2083, 300, &x, &y));
  // Far down a big area the float would round onto the next pixel: the engine's pixel wins.
  const int32_t big = 5596501;  // 3/4 of it = 4099 * 1024 - 0.25 (pixel 4098); as a float it rounds to 4099 * 1024
  CHECK(smooth::WalkPosY(big) == 4098);
  CHECK(smooth::Pixel(float(big) * 0.75f / 1024.0f) == 4099);
  CHECK(!smooth::WalkExact(2083 * 1024, big, 2083, 4098, &x, &y));
}

TEST_CASE("track: early steps never jump, starts keep the cadence, jumps and gaps reset") {
  smooth::Track t;
  t.Observe(7, 0.0f, 0.0f, 1, 64.0f);
  t.Observe(7, 0.0f, 0.0f, 2, 64.0f);
  t.Observe(7, 4.0f, 0.0f, 3, 64.0f);  // span 2 (2 ticks since tb = 1)
  CHECK(t.span == 2);
  t.Observe(7, 8.0f, 2.0f, 4, 64.0f);  // a step one tick later: the slide restarts where it was shown
  CHECK(t.ax == 2.0f && t.ay == 0.0f);
  CHECK(t.span == 1);
  // Standing still for longer than kMaxSpan, then a step: the previous cadence is kept.
  for (uint32_t s = 5; s <= 12; ++s) t.Observe(7, 8.0f, 2.0f, s, 64.0f);
  t.Observe(7, 12.0f, 2.0f, 13, 64.0f);
  CHECK(t.span == 1);
  CHECK(t.ax == 8.0f);
  // A jump past snap (teleport, area change) shows at its real position.
  t.Observe(7, 100.0f, 2.0f, 14, 64.0f);
  float x = 0, y = 0;
  t.At(14, 0.0f, &x, &y);
  CHECK(x == 100.0f);
  // A missed tick (the object was not there) or another object in the same slot resets.
  t.Observe(7, 104.0f, 2.0f, 16, 64.0f);
  CHECK(t.ax == 104.0f && t.bx == 104.0f);
  CHECK(t.Current(7, 16) && !t.Current(7, 17) && !t.Current(8, 16));
  t.Observe(8, 50.0f, 2.0f, 17, 64.0f);
  CHECK(t.id == 8 && t.ax == 50.0f);
  smooth::Track fresh;
  CHECK(!fresh.Current(-1, 0));
}

TEST_CASE("camera: eases in float by real time, then locks on the shown position") {
  tbc::CameraEase c;
  c.Reset(0, 0);
  c.Step(100, 0, 0.0, 60.0, 6.0);  // no real time passed: the camera stays where it is
  CHECK(c.X() == 0 && c.Y() == 0);
  // One time constant (60 ms) closes 63 % of the gap; two 30 ms steps land on the same point, so the
  // camera looks the same at any frame rate.
  tbc::CameraEase a, b;
  a.Reset(0, 0);
  b.Reset(0, 0);
  a.Step(100, 50, 30.0, 60.0, 6.0);
  a.Step(100, 50, 30.0, 60.0, 6.0);
  b.Step(100, 50, 60.0, 60.0, 6.0);
  CHECK(a.X() == 63 && a.Y() == 32);
  CHECK(std::fabs(a.x - b.x) < 1e-9 && std::fabs(a.y - b.y) < 1e-9);
  // Short steps are not lost to truncation: 1.3 px * 0.2 still moves the camera.
  tbc::CameraEase s;
  s.Reset(0, 0);
  s.x = 98.7;
  s.Step(100, 0, 13.4, 60.0, 0.5);
  CHECK(s.x > 98.7 && !s.locked);
  // Within lock_px it locks, and from then on it IS the target, frame for frame.
  tbc::CameraEase l;
  l.Reset(95, 0);
  l.Step(100, 0, 16.0, 60.0, 6.0);
  CHECK(l.locked && l.X() == 100);
  l.Step(102, 1, 16.0, 60.0, 6.0);
  CHECK(l.X() == 102 && l.Y() == 1);
  // Half an area away is shown at once.
  CHECK(l.Distant(703, 1, 600));
  CHECK(!l.Distant(702, 1, 600));
}

TEST_CASE("camera: an attack shows both ends of it, clear of the HUD") {
  using namespace tbc;
  const ViewRect free{100, 130, 1300, 650};
  double dx = 1, dy = 1;
  // both in plain sight: the view stays
  CHECK(!FrameBoth(BodyRect(400, 400, 90), BodyRect(800, 500, 90), free, &dx, &dy));
  CHECK(dx == 0 && dy == 0);
  // the target's head under the turn order cards: both move to the middle of what is free
  const ViewRect a = BodyRect(400, 400, 90), t = BodyRect(800, 200, 90);
  CHECK(FrameBoth(a, t, free, &dx, &dy));
  CHECK(dx == -100 && dy == -137);
  const auto moved = [&](ViewRect r) { return ViewRect{r.l - dx, r.t - dy, r.r - dx, r.b - dy}; };
  CHECK(free.Holds(moved(a)) && free.Holds(moved(t)));
  // off the screen on every side
  for (const auto& p : {std::pair<int, int>{-300, 400}, {1500, 400}, {400, 0}, {400, 800}}) {
    const ViewRect o = BodyRect(p.first, p.second, 90);
    CHECK(FrameBoth(a, o, free, &dx, &dy));
    CHECK(free.Holds(moved(a)) && free.Holds(moved(o)));
  }
  // too far apart for the screen: the target is the one in view, whichever side it is on
  for (int x : {3000, -3000}) {
    const ViewRect o = BodyRect(x, 400, 90);
    CHECK(FrameBoth(a, o, free, &dx, &dy));
    CHECK(free.Holds(moved(o)) && !free.Holds(moved(a)));
  }
  CHECK(!FrameBoth(a, t, ViewRect{}, &dx, &dy));  // no camera, no move
}

TEST_CASE("camera: what is in plain sight moves nothing") {
  using namespace tbc;
  const ViewRect view{0, 0, 1400, 800};
  const std::vector<ViewRect> hud{{500, 0, 900, 110}, {200, 715, 1224, 800}};  // the turn order cards, the bottom bar
  CHECK(InSight(BodyRect(700, 400, 90), view, hud));
  CHECK(InSight(BodyRect(300, 100, 90), view, hud));    // beside the cards, as high up
  CHECK(!InSight(BodyRect(700, 150, 90), view, hud));   // the head is behind them
  CHECK(InSight(BodyRect(700, 201, 90), view, hud));    // just under them: the safety margin alone is no reason to move
  CHECK(InSight(BodyRect(100, 790, 90), view, hud));    // beside the bar
  CHECK(!InSight(BodyRect(700, 716, 90), view, hud));
  CHECK(InSight(BodyRect(14, 400, 90), view, hud));     // whole at the screen's edge
  CHECK(!InSight(BodyRect(13, 400, 90), view, hud));
  CHECK(!InSight(BodyRect(700, 801, 90), view, hud));
}

TEST_CASE("camera: once per action and target, from its second tick") {
  tbc::ActionShot s;
  CHECK(!s.Due(3, 7, -1, -1));
  CHECK(s.Due(3, 7, -1, -1));
  s.done = true;
  CHECK(!s.Due(3, 7, -1, -1));   // the player may scroll away now
  CHECK(!s.Due(3, 8, -1, -1));   // another target
  CHECK(s.Due(3, 8, -1, -1));
  CHECK(!s.Due(95, -1, 50, 60));
  CHECK(s.Due(95, -1, 50, 60));
}

TEST_CASE("replay guard: same line while playing is skipped, others play") {
  voice::ReplayGuard g;
  CHECK(voice::ShouldPlay(g, 828, 1000, 4000));    // first click
  CHECK(!voice::ShouldPlay(g, 828, 3000, 4000));   // double click mid-line
  CHECK(voice::ShouldPlay(g, 856, 3500, 2000));    // a different info point
  CHECK(voice::ShouldPlay(g, 828, 3600, 4000));    // 828 again: last line changed
  CHECK(!voice::ShouldPlay(g, 828, 7599, 4000));
  CHECK(voice::ShouldPlay(g, 828, 7600, 4000));    // finished
}

TEST_CASE("same sound once: only the exact file is cut, looping sounds stay") {
  using sound::CutsEarlierCopy;
  using sound::NamedSound;
  CHECK(CutsEarlierCopy(NamedSound("BLESS03"), NamedSound("BLESS03")));
  CHECK(CutsEarlierCopy(NamedSound("bless03"), NamedSound("BLESS03")));  // resource names have no case
  CHECK(!CutsEarlierCopy(NamedSound("SPE_01A"), NamedSound("SPE_01B")));
  CHECK(!CutsEarlierCopy(NamedSound("SPE_01"), NamedSound("SPE_01A")));  // a name that starts the same
  CHECK(!CutsEarlierCopy(NamedSound("SPE_01A"), NamedSound("SPE_01")));
  CHECK(CutsEarlierCopy(NamedSound("ABCDEFGH"), NamedSound("ABCDEFGH")));  // all 8 bytes, no zero at the end
  CHECK(!CutsEarlierCopy(NamedSound("ABCDEFGH"), NamedSound("ABCDEFGI")));
  CHECK(!CutsEarlierCopy(NamedSound(""), NamedSound("")));  // no file
  CHECK(!CutsEarlierCopy(NamedSound("AMBFIRE", true), NamedSound("AMBFIRE", true)));
  CHECK(!CutsEarlierCopy(NamedSound("AMBFIRE"), NamedSound("AMBFIRE", true)));
  CHECK(!CutsEarlierCopy(NamedSound("AMBFIRE", true), NamedSound("AMBFIRE")));
}

TEST_CASE("same sound once: the ledger names each source and forgets freed ones") {
  using sound::NamedSound;
  using sound::Voice;
  sound::SoundLedger l;
  std::vector<uint32_t> freed;
  const auto owned = [&](const Voice& v) { return std::find(freed.begin(), freed.end(), v.source) == freed.end(); };
  CHECK(l.Add({NamedSound("BLESS03"), 1, 11}, owned).empty());
  CHECK(l.Add({NamedSound("HIT_03A"), 2, 12}, owned).empty());
  auto cut = l.Add({NamedSound("BLESS03"), 3, 13}, owned);
  CHECK(cut.size() == 1);
  CHECK(cut[0].source == 1);
  freed = {1};  // the mixer freed the cut one: only the newer copy is left to cut
  cut = l.Add({NamedSound("BLESS03"), 4, 14}, owned);
  CHECK(cut.size() == 1);
  CHECK(cut[0].source == 3);
  freed.clear();
  CHECK(l.Add({NamedSound("SPE_01A"), 3, 15}, owned).empty());  // OpenAL gave source 3 out again: it is SPE_01A now
  cut = l.Add({NamedSound("BLESS03"), 5, 16}, owned);
  CHECK(cut.size() == 1);
  CHECK(cut[0].source == 4);
  CHECK(l.voices().size() == 4);  // 2, 4, 3, 5
}

TEST_CASE("same sound copies: up to 3 of one file, the oldest cut first") {
  using sound::CopiesToCut;
  using sound::SameSoundCopies;
  CHECK(SameSoundCopies(1) == 1);
  CHECK(SameSoundCopies(2) == 2);
  CHECK(SameSoundCopies(3) == 3);
  CHECK(SameSoundCopies(0) == 1);  // below the slider: one copy, as same_sound_once always did
  CHECK(SameSoundCopies(-5) == 1);
  CHECK(SameSoundCopies(9) == 3);
  // limit 1 (the default): every copy still playing stops, as before this setting
  CHECK(CopiesToCut(0, 1) == 0);
  CHECK(CopiesToCut(1, 1) == 1);
  CHECK(CopiesToCut(7, 1) == 7);
  // limit 3: two may stay with the new one
  CHECK(CopiesToCut(0, 3) == 0);
  CHECK(CopiesToCut(2, 3) == 0);
  CHECK(CopiesToCut(3, 3) == 1);
  CHECK(CopiesToCut(5, 3) == 3);
  CHECK(CopiesToCut(1, 2) == 0);
  CHECK(CopiesToCut(2, 2) == 1);
  CHECK(CopiesToCut(4, 99) == 2);  // clamped to 3
  // the ledger hands the copies back oldest first, so the first CopiesToCut of them are the ones to stop
  using sound::NamedSound;
  using sound::Voice;
  sound::SoundLedger l;
  const auto owned = [](const Voice&) { return true; };
  for (uint32_t src = 1; src <= 3; ++src) l.Add({NamedSound("BLESS03"), src, 10 + src}, owned);
  l.Add({NamedSound("HIT_03A"), 9, 19}, owned);
  const auto copies = l.Add({NamedSound("BLESS03"), 4, 14}, owned);
  CHECK(copies.size() == 3);
  CHECK(copies[0].source == 1);
  CHECK(copies[1].source == 2);
  CHECK(copies[2].source == 3);
  CHECK(CopiesToCut(copies.size(), 3) == 1);  // source 1 stops; 2, 3 and the new 4 play: three copies
  CHECK(CopiesToCut(copies.size(), 1) == 3);  // all three stop; only 4 plays
}

TEST_CASE("container sounds: an older version's override CONTAINR.2DA is ours, another mod's is not") {
  using sound::IsOurContainerTable;
  // data/containers/CONTAINR.2DA as tools/container_sounds.py gen writes it (CRLF), first rows
  const std::string ours =
      "2DA V1.0\r\n*\r\n           SOUND      BAM        CLOSE\r\n*          *          *          *\r\n"
      "BAG        PFCS01     *          PFCS02\r\nCHEST      PFCS03     *          PFCS04\r\n"
      "PILE       PFCS05     *          *\r\nCRATE      PFCS03     *          PFCS04\r\n";
  CHECK(IsOurContainerTable(ours));
  std::string lf = ours;  // the same file checked out with LF endings
  lf.erase(std::remove(lf.begin(), lf.end(), '\r'), lf.end());
  CHECK(IsOurContainerTable(lf));
  {  // the file we ship (what 0.2.8 to 0.3.0 put in override\) is recognised
    std::ifstream f(PSTF_SOURCE_DIR "/data/containers/CONTAINR.2DA", std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    CHECK(!ss.str().empty());
    CHECK(IsOurContainerTable(ss.str()));
  }
  // BG2:EE's own table (another mod copying it in): its sounds are not ours, it stays
  CHECK(!IsOurContainerTable("2DA V1.0\n*\n           SOUND      BAM        CLOSE\n*          *          *          *\n"
                             "BAG        GAM_12A1   CONTSACK   GAM_12A\nCHEST      AMB_D05A   CONTCHST   AMB_D05B\n"));
  // ours with one row edited to another sound: someone changed it, it stays
  std::string edited = ours;
  edited.replace(edited.find("PFCS04"), 6, "AMB_D05");
  CHECK(!IsOurContainerTable(edited));
  CHECK(!IsOurContainerTable("2DA V1.0\n*\n SOUND BAM CLOSE\n* * * *\n"));  // no PFCS at all
  CHECK(!IsOurContainerTable(""));
  CHECK(!IsOurContainerTable("2DA V2.0\n*\n SOUND BAM CLOSE\nBAG PFCS01 * PFCS02\n"));
  CHECK(!IsOurContainerTable("2DA V1.0\n*\n SOUND BAM\nBAG PFCS01 *\n"));  // no CLOSE column: not a container table
  CHECK(!IsOurContainerTable("2DA V1.0\n*\n SOUND BAM CLOSE\nBAG PFCS1X * *\n"));
}

TEST_CASE("sound voice limit: ini value, and the instruction both mixer starts get") {
  CHECK(sound::VoiceLimit(64) == 64);
  CHECK(sound::VoiceLimit(0) == 0);  // vanilla
  CHECK(sound::VoiceLimit(-3) == 0);
  CHECK(sound::VoiceLimit(1) == 1);
  CHECK(sound::VoiceLimit(240) == 240);
  CHECK(sound::VoiceLimit(9999) == 240);  // sources left for music and movies
  CHECK(BytesEqual(sound::MovEdx(12).data(), sym::kStartVoicesBytes, 5));  // the engine's own numbers
  CHECK(BytesEqual(sound::MovEdx(8).data(), sym::kRestartVoicesBytes, 5));
  const uint8_t want[5] = {0xBA, 0x40, 0, 0, 0};
  CHECK(BytesEqual(sound::MovEdx(64).data(), want, 5));
}

TEST_CASE("voice cut-offs: dialogue open cuts examine, dialogue close cuts dialogue voice") {
  using voice::DialogEdge;
  voice::DialogWatch w;
  CHECK(voice::StepDialogWatch(w, true) == DialogEdge::kNone);   // already up when we start: no cut
  CHECK(voice::StepDialogWatch(w, true) == DialogEdge::kNone);
  CHECK(voice::StepDialogWatch(w, false) == DialogEdge::kEnded);
  CHECK(voice::StepDialogWatch(w, false) == DialogEdge::kNone);
  CHECK(voice::StepDialogWatch(w, true) == DialogEdge::kStarted);
  voice::DialogWatch w2;
  CHECK(voice::StepDialogWatch(w2, false) == DialogEdge::kNone);
  CHECK(voice::StepDialogWatch(w2, true) == DialogEdge::kStarted);
}

// Another mod's hook in a function we only call (EEex patches the same build, docs/EEEX_FINDINGS.md section 5).
TEST_CASE("foreign jump: a hook in a function's first bytes is told from other bytes") {
  const uint8_t want[16] = {0x48, 0x83, 0xEC, 0x28, 0x66, 0x83, 0xFA, 0x01, 0x7C, 0x10, 0x66, 0x81, 0xFA, 0xCA, 0x00, 0x7F};
  uint8_t c[32] = {};
  uint64_t to = 0;
  auto reset = [&] { for (int i = 0; i < 32; ++i) c[i] = i < 16 ? want[i] : 0xCC; };
  reset();
  CHECK(ForeignJump(0x140001000, c, want, 16, &to) == -1);  // untouched
  c[0] = 0xE9, c[1] = 0x10, c[2] = c[3] = c[4] = 0;
  CHECK(ForeignJump(0x140001000, c, want, 16, &to) == 0);
  CHECK(to == 0x140001015ull);
  // EEex's OutOfBoundsJmp in CDerivedStats::GetAtOffset sits 14 bytes into our 16
  reset();
  c[14] = 0xE9, c[15] = 0xF0, c[16] = c[17] = c[18] = 0xFF;
  CHECK(ForeignJump(0x140001000, c, want, 16, &to) == 14);
  CHECK(to == 0x140001003ull);
  reset();
  c[0] = 0xFF, c[1] = 0x25, c[2] = c[3] = c[4] = c[5] = 0;
  CHECK(ForeignJump(0x140001000, c, want, 16, &to) == 0);
  CHECK(to == 0x140001006ull);
  // mov rax, imm64; jmp rax: its first byte equals the manifest's
  reset();
  const uint8_t mr[12] = {0x48, 0xB8, 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11, 0xFF, 0xE0};
  for (int i = 0; i < 12; ++i) c[i] = mr[i];
  CHECK(ForeignJump(0x140001000, c, want, 16, &to) == 0);
  CHECK(to == 0x1122334455667788ull);
  reset();
  c[3] = 0x30;  // other code, no jump
  CHECK(ForeignJump(0x140001000, c, want, 16, &to) == -1);
}
