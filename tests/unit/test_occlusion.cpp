// SPDX-License-Identifier: GPL-2.0-or-later
// Occlusion map (issue #2, "wrong z-index of bleeding, effects, etc"): the pure rules behind the GL
// capture. A particle pixel hides only where the frontmost creature at that pixel was drawn after the
// particle's owner (so an effect stays anchored to its own creature's depth); the owner's draw slot is
// the blit whose feet are nearest its drawn position, within a few px (two creatures standing on the
// same spot still pick their own frame).
#include "mini_test.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "engine/gl_world.h"
#include "engine/occlusion.h"
#include "engine/walls.h"

using namespace pstf::engine;

namespace {
EngineSpriteDraw Draw(int ax, int ay) {
  EngineSpriteDraw d = {};
  d.anchor_x = ax;
  d.anchor_y = ay;
  return d;
}
}  // namespace

TEST_CASE("occlusion: a particle pixel hides only behind a creature drawn after its owner") {
  CHECK(!OcclusionHides(-1, -1));  // nothing there and no owner: draw as before
  CHECK(!OcclusionHides(-1, 3));   // no creature in front of the owner
  CHECK(!OcclusionHides(2, -1));   // the owner is not in the map this frame: never hide it
  CHECK(!OcclusionHides(3, 3));    // the owner itself: its own pixels over its own body stay
  CHECK(!OcclusionHides(1, 3));    // a creature drawn before the owner cannot cover its particles
  CHECK(OcclusionHides(4, 3));     // a creature drawn after the owner covers them
}

TEST_CASE("occlusion: the owner's slot is the nearest drawn blit within tolerance") {
  const EngineSpriteDraw d[3] = {Draw(100, 200), Draw(160, 260), Draw(900, 100)};
  CHECK(MatchDrawSlot(d, 3, 162, 264, 0, 0, 6) == 1);      // a few px off: still its own frame
  CHECK(MatchDrawSlot(d, 3, 100, 200, 0, 0, 0) == 0);      // exact hit with tol 0
  CHECK(MatchDrawSlot(d, 3, 108, 200, 0, 0, 6) == -1);     // 8 px off: outside tol 6
  CHECK(MatchDrawSlot(d, 3, 108, 200, 0, 0, 9) == 0);      // ... and inside tol 9
  CHECK(MatchDrawSlot(d, 3, 120, 200, -40, -60, 6) == 1);  // the world pass offset joins both sides
  CHECK(MatchDrawSlot(d, 3, 500, 500, 0, 0, 6) == -1);     // nobody near
  CHECK(MatchDrawSlot(d, 0, 0, 0, 0, 0, 6) == -1);         // no draws this frame
}
TEST_CASE("walls: a polygon covers what stands behind its line on the floor") {
  // Rising to the right: (100, 200) .. (200, 100). Behind = further up the screen.
  const WallPt a{100, 200}, b{200, 100};
  CHECK(WallCovers(kWallBaseline, a, b, 150, 140));
  CHECK(!WallCovers(kWallBaseline, a, b, 150, 160));
  CHECK(WallCovers(kWallBaseline, a, b, 150, 150));   // on the line: covered (>= 0 in the engine)
  CHECK(WallCovers(kWallBaseline, b, a, 150, 140));   // the order of the two vertices does not matter
  CHECK(!WallCovers(kWallBaseline, b, a, 150, 160));
  CHECK(WallCovers(kWallBaseline, {0, 50}, {90, 50}, 500, 49));  // level: above it, however far to the side
  CHECK(!WallCovers(kWallBaseline, {0, 50}, {90, 50}, 40, 50));
  CHECK(!WallCovers(kWallBaseline, {70, 0}, {70, 90}, 0, 0));    // upright: nothing
  CHECK(WallCovers(0, a, b, 150, 900));                          // no line: always in front
  CHECK(!WallCovers(kWallOff, a, b, 150, 140));                  // a door in its other position
  CHECK(!WallCovers(kWallOff | kWallBaseline, a, b, 150, 140));
}
TEST_CASE("walls: a light behind a wall does not light the side we see") {
  const WallPt a{0, 100}, b{90, 100};
  CHECK(WallShade(kWallBaseline, a, b, 100, 40, 110) == 0.0f);  // in front: lights it
  CHECK(WallHeightAt(kWallBaseline, a, b, 40, 70) == 30.0f);     // ground fog: px above the line it stands on
  CHECK(WallHeightAt(kWallBaseline, {100, 200}, {200, 100}, 150, 110) == 40.0f);
  CHECK(WallHeightAt(kWallBaseline, {200, 100}, {100, 200}, 150, 170) == -20.0f);  // either order, below the line
  CHECK(WallHeightAt(0, a, b, 40, 900) == kWallHigh);            // no line: overhead, no fog on it
  CHECK(WallHeightAt(kWallOff, a, b, 40, 70) == -1.0f);          // hides nothing, as WallCovers
  CHECK(WallHeightAt(kWallBaseline, {70, 0}, {70, 90}, 0, 0) == -1.0f);
  CHECK(WallShade(kWallBaseline, a, b, 100, 40, 100) == 0.0f);  // on the line: the fade starts
  CHECK(WallShade(kWallBaseline, a, b, 100, 40, 92) == 0.5f);
  CHECK(WallShade(kWallBaseline, b, a, 100, 40, 92) == 0.5f);   // the order of the two vertices does not matter
  CHECK(WallShade(kWallBaseline, a, b, 100, 40, 50) == 1.0f);
  const WallPt c{100, 200}, d{200, 100};                        // rising: the same side as WallCovers
  CHECK(WallShade(kWallBaseline, c, d, 200, 120, 120) == 1.0f);
  CHECK(WallShade(kWallBaseline, c, d, 200, 180, 180) == 0.0f);
  CHECK(WallShade(kWallBaseline, {70, 0}, {70, 90}, 90, 0, 0) == 0.0f);
  CHECK(WallShade(kWallOff | kWallBaseline, a, b, 100, 40, 50) == 0.0f);
  CHECK(WallShade(0, a, b, 300, 40, 320) == 1.0f);  // an arch that comes down over his body
  CHECK(WallShade(0, a, b, 268, 40, 320) == 0.5f);
  CHECK(WallShade(0, a, b, 200, 40, 320) == 0.0f);  // a roof high above him is lit from below as before
}

TEST_CASE("walls: an outline becomes strips that cover it once") {
  // A U (not convex) and a bow tie (crosses itself at 50, 50).
  const WallPt u[] = {{0, 0}, {30, 0}, {30, 60}, {70, 60}, {70, 0}, {100, 0}, {100, 100}, {0, 100}};
  const WallPt bow[] = {{0, 0}, {100, 100}, {100, 0}, {0, 100}};
  const auto us = WallStrips(u, 8), bs = WallStrips(bow, 4);
  CHECK(us.size() == 3);
  CHECK(InStrips(us, 10, 30));
  CHECK(!InStrips(us, 50, 30));  // the gap of the U
  CHECK(InStrips(us, 90, 30));
  CHECK(InStrips(us, 50, 80));
  CHECK(!InStrips(us, 50, 120));
  CHECK(InStrips(bs, 10, 50));
  CHECK(InStrips(bs, 90, 50));
  CHECK(!InStrips(bs, 50, 20));
  auto once = [](const std::vector<WallStrip>& s) {  // each pixel in one strip at most: the bits are added up
    for (int y = 0; y < 100; ++y)
      for (int x = 0; x < 100; ++x) {
        int n = 0;
        for (const WallStrip& t : s) n += InStrips({t}, float(x) + 0.5f, float(y) + 0.5f) ? 1 : 0;
        if (n > 1) return false;
      }
    return true;
  };
  CHECK(once(us));
  CHECK(once(bs));
  CHECK(WallStrips(u, 2).empty());
  // A closed door in a slanting wall, for the ground fog: it stands on its lower edge.
  const WallPt door[] = {{10, 100}, {50, 120}, {50, 200}, {10, 180}};
  const auto dc = DoorColumns(door, 4);
  CHECK(dc.size() == 1 && dc[0].x0 == 10.0f && dc[0].x1 == 50.0f);
  CHECK(dc[0].t0 == 100.0f && dc[0].t1 == 120.0f && dc[0].b0 == 180.0f && dc[0].b1 == 200.0f);
  const WallPt arch[] = {{0, 50}, {20, 0}, {40, 50}, {40, 90}, {0, 90}};  // a pointed top: two columns, 90 px high in the middle
  const auto ac = DoorColumns(arch, 5);
  CHECK(ac.size() == 2 && ac[0].b1 - ac[0].t1 == 90.0f && ac[1].b0 - ac[1].t0 == 90.0f && ac[1].b1 - ac[1].t1 == 40.0f);
  CHECK(DoorColumns(door, 2).empty());
}

TEST_CASE("walls: the mask bits reach the shader one byte per channel") {
  float c[4];
  WallBitsVec(0x80000201u, c);
  CHECK(c[0] == 1.0f);
  CHECK(c[1] == 2.0f);
  CHECK(c[2] == 0.0f);
  CHECK(c[3] == 128.0f);
}

// Framebuffer bindings: the bind targets (0x8CA9 GL_DRAW_FRAMEBUFFER, 0x8CA8 GL_READ_FRAMEBUFFER) are not
// the binding queries (0x8CA6, 0x8CAA). A glGetIntegerv with a target is GL_INVALID_ENUM and leaves the
// value as it was (0), so the "restore" then binds framebuffer 0; a glBindFramebuffer with a query enum
// binds nothing. The occlusion capture had both (the restore after each creature and the slot probe).
TEST_CASE("occlusion: GL framebuffer queries and binds use the right enums in every source file") {
  namespace fs = std::filesystem;
  int files = 0;
  for (const auto& e : fs::recursive_directory_iterator(fs::path(PSTF_SOURCE_DIR) / "src")) {
    const std::string ext = e.path().extension().string();
    if (!e.is_regular_file() || (ext != ".cpp" && ext != ".h")) continue;
    std::ifstream f(e.path(), std::ios::binary);
    const std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    ++files;
    const std::string name = e.path().filename().string();
    for (const char* bad : {"GetIntegerv(0x8CA9", "GetIntegerv(0x8CA8", "BindFramebuffer(0x8CA6", "BindFramebuffer(0x8CAA",
                            "GetIntegerv(kDrawFramebuffer", "GetIntegerv(kReadFramebuffer"})
      CHECK_MSG(s.find(bad) == std::string::npos, (name + ": " + bad).c_str());
  }
  CHECK(files > 100);
  // occlusion.cpp's named enums carry the right values
  std::ifstream f(PSTF_SOURCE_DIR "/src/engine/occlusion.cpp", std::ios::binary);
  const std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  for (const char* want : {"kDrawFramebuffer = 0x8CA9", "kReadFramebuffer = 0x8CA8", "kDrawFboBinding = 0x8CA6",
                           "kReadFboBinding = 0x8CAA"})
    CHECK_MSG(s.find(want) != std::string::npos, want);
}

TEST_CASE("occlusion: a creature's slot is its last place among the ones drawn") {
  const int32_t ids[] = {7, 9, 7, 12};
  CHECK(LastSlotOf(ids, 4, 7) == 2);
  CHECK(LastSlotOf(ids, 4, 9) == 1);
  CHECK(LastSlotOf(ids, 2, 12) == -1);
  CHECK(LastSlotOf(ids, 0, 7) == -1);
}
