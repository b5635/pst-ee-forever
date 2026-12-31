// SPDX-License-Identifier: GPL-2.0-or-later
// Engine adapter: soft, translucent strips in area pixels, drawn with our own GL program (the engine's
// DrawWorldLine draws at alpha 0xAA at least and above every sprite). Call from a world callback: at the
// floor draw point (gl_world.h InstallWorldFloor: under every creature, lit by the lighting pass like the
// ground) or later in the pass. Game thread only.
#pragma once
#include <cstdint>

namespace pstf::engine {

struct SoftSeg {
  float x1, y1, x2, y2;  // area px
  uint32_t bgr;          // 0x00BBGGRR
  float alpha;           // 0..1 at the strip's centre line; the edges fade to 0
  float half_width;      // area px
  int slot = -1;         // the owner's place in the occlusion map (engine/occlusion.h): creatures drawn after it hide the strip
  bool walls = false;    // the walls in front of the owner's feet hide it (engine/walls.h)
  float feet_x = 0, feet_y = 0;
};

// Draws n strips (normal alpha blend, or additive with `add`). False when GL is unavailable.
bool DrawSoftSegments(const SoftSeg* s, int n, bool add = false);

// A filled, soft-edged puff of smoke or dust: value noise breaks up its outline and shades it (lighter
// on top), so a few overlapping puffs read as a cloud, not as rings.
struct SoftPuff {
  float x, y;     // centre, area px
  float rx, ry;   // radii, area px
  uint32_t bgr;   // 0x00BBGGRR
  float alpha;    // 0..1 at the centre
  float seed;     // noise offset: each puff its own shape
  float feet_x, feet_y;  // where it stands on the floor: the walls in front of that point hide it (engine/walls.h)
  int slot = -1;  // the draw place (engine::CreatureDrawSlot) of the creature it comes from: whoever is in front of that hides it. -1 = no gate
};
// Draws n puffs (normal alpha blend). False when GL is unavailable.
bool DrawSoftPuffs(const SoftPuff* p, int n);

// One weapon hit's burst of light (or blood), drawn whole by a shader: engine/burst_shader.h says what a..t mean.
struct Burst {
  float x, y, radius;  // area px
  float a[4], b[4], c[4], t[4];
  float hot[3], glow[3], deep[3];
  int slot = -1;             // the owner's place in the occlusion map: creatures drawn after it hide the burst
  float feet_x, feet_y;      // where the owner stands: the walls in front of that point hide it
};
bool DrawBursts(const Burst* b, int n);

// The movement line: a ribbon along points a few px apart, drawn in one piece (no beads at the joints). A dark edge, a
// soft glow of the point's colour, a thin bright core, and faint waves of light that run along it towards its end.
struct PathPt {
  float x, y;      // area px
  float s;         // px from the start of the line
  float rgb[3];    // 0..1
  float alpha;     // 0..1
  float broken;    // 1: dashes that stand still (the part past the feet left), 0: one line with running light
};
bool DrawPathRibbon(const PathPt* p, int n, float seconds);
// Marks on the ground (seen at the isometric 4:3): where the walk ends.
enum class PathMark : int { Ring = 0, Cross = 1, Notch = 2 };
struct PathMarkDraw {
  PathMark kind;
  float x, y, radius;  // area px
  float rgb[3];
  float alpha;
};
bool DrawPathMarks(const PathMarkDraw* m, int n, float seconds);

// What a spell will cover (modules/spellarea): up to 8 circles (as the ground is seen: 3/4 as high as wide) or one triangle.
struct GroundArea {
  int circles = 0;
  float x[8] = {}, y[8] = {}, r[8] = {};  // area px
  bool triangle = false;
  float px[3] = {}, py[3] = {};
};
// Everything outside it darkened by `dark` (0..1) with a soft edge. From a world post-draw hook.
bool DrawAreaShade(const GroundArea& a, float dark);
// Light on the ground inside it: a glow that grows towards the rim and a thin bright line on it. `fill` 0..1 = how much of the
// glow (0 = the line alone). From the floor draw point.
bool DrawAreaGlow(const GroundArea& a, const float rgb[3], float fill, float alpha, float seconds);

// One flat colour over the whole world viewport at `alpha` (normal blend): a translucent screen flash. Call from a
// world post-draw hook. False when GL is unavailable.
bool DrawWorldTint(uint32_t bgr, float alpha);
// The world drawn so far `times` as bright (1..4), as an over-exposed picture. Same rules.
bool DrawWorldBrighter(float times);

}  // namespace pstf::engine
