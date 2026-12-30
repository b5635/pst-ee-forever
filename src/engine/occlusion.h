// SPDX-License-Identifier: GPL-2.0-or-later
// Per-frame creature occlusion map (issue #2, "wrong z-index of bleeding, effects, etc"): a creature's
// particle effects (gore blood and drips, statusfx venom and sparks) used to draw in the world composite
// passes, after every creature, so a poisoned creature behind another had its venom over the foreground
// creature. The map says, per screen pixel, which creature is frontmost there: the draw slot of the last
// creature whose opaque pixels landed on it (the world pass draws creatures in depth order, so the last
// writer is the frontmost one). Particle effects anchor their occlusion to their owner: a particle pixel
// hides where the frontmost creature at that pixel was drawn after the owner's own draw (OcclusionHides),
// so a particle that genuinely sticks out past a foreground creature, or belongs to the frontmost
// creature, stays visible. Game thread only; built during the world pass from the same creature blits the
// sprite capture records (engine::SpriteDraws), one wipe + re-draw + slot quad per creature.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

#include "engine/gl_world.h"  // EngineSpriteDraw

namespace pstf::engine {

// GL and the shader are ready (loads on first call inside the world pass). False = no capture: effects
// draw as before (nothing is lost, the map is only an extra gate).
bool OcclusionReady();
// A consumer (gore, statusfx) has particles to draw this frame. The capture (one re-draw and two quads per
// creature blit) runs only while a consumer asked within the last second: with no particles on screen, or
// [gore] and [statusfx] off, no creature is re-drawn. The first frame of a new effect draws ungated.
void OcclusionWant();
bool OcclusionWanted();
// Once per frame (engine::ArmWorldComposite): the slot buffer is empty for the new frame.
void OcclusionFrameStart();
// One creature blit of the world pass, in draw order, right after its coverage capture: wipe the scratch
// target over the blit's screen rect, ready for the creature's own re-draw (draw-space blit rect; the
// caller re-draws the blit into the scratch target between this and OcclusionIdPass). True = capturing.
bool OcclusionBegin(int slot, int dl, int dt, int dr, int db);
// The number a blit of creature `who` writes: its own again while it is the last one drawn, else the next. -1 = the map is full.
int OcclusionSlotFor(int32_t who);
// End of that re-draw (the re-draw's end callback): write the creature's draw slot into the slot buffer
// where its pixels are opaque, and put every GL state back.
void OcclusionIdPass();
// The slot buffer (R8: 0 = no creature, else the draw slot + 1), viewport-sized, in screen pixels:
// particle shaders sample it at gl_FragCoord.
unsigned OcclusionTex();
int OcclusionW();
int OcclusionH();
// A creature's draw slot this frame (the slot its blit took in the map), -1 when it is not in the map
// (not drawn now, hidden, or the capture off): its effects then draw ungated.
// Mid-pass (the modules' draws): the live list and offset.
int CreatureDrawSlot(int32_t sprite);
// The same between frames (the probes): the last completed frame's list and its offset, pairing with
// the snapshot OcclusionSlotAt reads.
int CreatureDrawSlotLast(int32_t sprite);
// The slot at an area point (probe): -1 = no creature or outside the buffer; *ok = 0 when the buffers
// are not up yet (the point is then meaningless). Between frames it reads the snapshot of the last
// completed frame's map, the same frame CreatureDrawSlot matches against, so the two agree.
int OcclusionSlotAt(float ax, float ay, bool* ok);
// The probe PSTF_Occlusion(0/1): off = the capture stops and the consumers stop sampling (the old look,
// particles over everything). A/B for tests, not an ini key: the fix belongs to [gore] and [statusfx],
// which have their own toggles.
void SetOcclusionEnabled(bool on);
bool OcclusionEnabled();
uint64_t OcclusionCaptured();  // creature blits captured this frame
// Dev probes (core/init.cpp registers them): PSTF_Occlusion, PSTF_OcclusionAt, PSTF_OcclusionSlot.
void RegisterOcclusionProbes();

// --- pure rules (unit test) ----------------------------------------------------------------------------
// The frontmost creature hides the particle pixel when it is a creature and one drawn after the owner's
// own draw; an unknown owner (-1: not in the map this frame) or no creature in front (-1) never hides.
inline bool OcclusionHides(int front_slot, int owner_slot) {
  return front_slot >= 0 && owner_slot >= 0 && front_slot > owner_slot;
}
// The last place of `id` in the ids drawn so far, -1 when it is not there.
inline int LastSlotOf(const int32_t* ids, int n, int32_t id) {
  while (n > 0 && ids[n - 1] != id) --n;
  return n - 1;
}
// The draw slot of the blit whose feet are nearest (x, y) area px, within tol px (Chebyshev); -1 when
// none. The owner's lookup: its drawn frame's anchor is its feet (draw space + the world pass offset).
inline int MatchDrawSlot(const EngineSpriteDraw* d, int n, float ax, float ay, float ox, float oy, int tol) {
  int best = -1;
  float bestd = 1e9f;
  for (int i = 0; i < n; ++i) {
    const float dx = d[i].anchor_x + ox - ax, dy = d[i].anchor_y + oy - ay;
    const float m = std::max(std::fabs(dx), std::fabs(dy));
    if (m <= float(tol) && m < bestd) {
      bestd = m;
      best = i;
    }
  }
  return best;
}

}  // namespace pstf::engine
