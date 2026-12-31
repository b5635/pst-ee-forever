// SPDX-License-Identifier: GPL-2.0-or-later
// Volumetric ground fog, pure rules ([atmosphere] volumetric). The view is a slanted, parallel one: the point z px above the floor that
// shows at area px (x, y) stands at (x, y + z). So a pixel's line of sight through the fog is that point for every z from the surface it
// shows up to kFogTop. It is cut into kSlices layers at fixed heights, thin near the floor. A layer's share of the fog is the difference
// of FogFall at its two edges: the layers over a surface h px up add up to FogFall(h), the amount the flat fog has there.
// The shaders (volume_glsl.h) do the same sums. Unit test tests/unit/test_volume_fog.cpp.
#pragma once
#include <algorithm>
#include <cmath>

#include "modules/atmosphere/atmosphere_logic.h"

namespace pstf::lighting {

constexpr int kSlices = 10;
inline float SliceEdge(int i) { return atmosphere::kFogTop * std::pow(float(i) / float(kSlices), 1.6f); }
// Layer i's share over a surface h px above the floor.
inline float SliceShare(int i, float h) {
  const float top = atmosphere::FogFall(h);
  return std::min(atmosphere::FogFall(SliceEdge(i)), top) - std::min(atmosphere::FogFall(SliceEdge(i + 1)), top);
}

// Framebuffer px per px of the fog's own buffer: at most kVolumePx of those, and never finer than 2. Fog is soft, and what it costs
// goes by this number, so a 4K screen pays no more than a 1440p one.
constexpr long long kVolumePx = 520000;
inline int VolumeScale(int w, int h) {
  int s = 2;
  while ((long long)((w + s - 1) / s) * ((h + s - 1) / s) > kVolumePx) ++s;
  return s;
}

// A creature in the way of a light: an upright post, no picture of it, so its shadow in the fog has soft edges and no grain.
struct Post {
  float x = 0, y = 0, radius = 0, height = 0;
};
constexpr int kMostPosts = 8;  // per light, the nearest ones
constexpr float kFloorSlant = 0.72f;  // area px down the screen per px of floor, as in the light pass
// 0..1: how much of the light at (lx, ly, lz) the post keeps from the point (x, y, z).
inline float PostShade(const Post& p, float x, float y, float z, float lx, float ly, float lz) {
  const float dx = lx - x, dy = (ly - y) / kFloorSlant, cx = p.x - x, cy = (p.y - y) / kFloorSlant;
  const float t = std::max(0.0f, std::min(1.0f, (cx * dx + cy * dy) / std::max(dx * dx + dy * dy, 1.0f)));
  const float ex = dx * t - cx, ey = dy * t - cy, d = std::sqrt(ex * ex + ey * ey), up = z + (lz - z) * t;
  auto smooth = [](float a, float b, float v) {
    v = std::max(0.0f, std::min(1.0f, (v - a) / (b - a)));
    return v * v * (3 - 2 * v);
  };
  return (1 - smooth(p.radius * 0.5f, p.radius * 1.4f, d)) * (1 - smooth(p.height * 0.8f, p.height * 1.1f, up));
}
// The post a creature's picture stands for: its feet, a body narrower than the frame with its arms and weapon.
inline Post PostOf(float ax, float feet, float top, float width) {
  return {ax, feet, std::max(8.0f, std::min(26.0f, width * 0.24f)), std::max(10.0f, feet - top)};
}
// The creature that carries the light, or stands right in it, is no post for it: the whole glow would go out.
inline bool InTheLight(const Post& p, float lx, float ly) {
  const float dx = p.x - lx, dy = (p.y - ly) / kFloorSlant;
  return dx * dx + dy * dy < p.radius * p.radius * 1.5f;
}

}  // namespace pstf::lighting
