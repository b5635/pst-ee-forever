// SPDX-License-Identifier: GPL-2.0-or-later
// Occlusion map (issue #2, "wrong z-index of bleeding, effects, etc"): the pure rules behind the GL
// capture. A particle pixel hides only where the frontmost creature at that pixel was drawn after the
// particle's owner (so an effect stays anchored to its own creature's depth); the owner's draw slot is
// the blit whose feet are nearest its drawn position, within a few px (two creatures standing on the
// same spot still pick their own frame).
#include "mini_test.h"

#include "engine/gl_world.h"
#include "engine/occlusion.h"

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