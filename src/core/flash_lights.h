// SPDX-License-Identifier: GPL-2.0-or-later
// Short-lived lights one module throws for another to draw: statusfx pushes the flash of a damage hit (fire,
// lightning, ...), the lighting module lights the scene with it while it lasts. Game thread only (both sides
// run in the world draw). Pure: no engine, no GL.
#pragma once
#include <cmath>
#include <vector>

namespace pstf {

struct FlashLight {
  float x = 0, y = 0;    // area px (the creature's feet)
  float z = 40;          // px above them
  float radius = 160;    // px
  float r = 1, g = 1, b = 1;
  double t0 = 0;         // s (GetTickCount64 / 1000) it was thrown
  float attack = 0.05f;  // s to full strength
  float decay = 0.6f;    // s from full strength to nothing
  int flicker = 0;       // 0 steady, 1 fire, 2 strobe (lightning)
};

// Strength 0..1 of a flash `age` s after it was thrown: a linear rise, then a fall that is quick at first
// (squared), flickering per kind; 0 before and after.
inline float FlashGain(const FlashLight& f, double age) {
  if (age < 0) return 0.0f;
  float k;
  if (age < f.attack) {
    k = f.attack > 0 ? static_cast<float>(age / f.attack) : 1.0f;
  } else {
    const float t = static_cast<float>((age - f.attack) / (f.decay > 0 ? f.decay : 1e-3f));
    if (t >= 1.0f) return 0.0f;
    k = (1.0f - t) * (1.0f - t);
  }
  if (f.flicker == 1) k *= 0.82f + 0.18f * std::sin(static_cast<float>(age) * 47.0f);
  if (f.flicker == 2) k *= (static_cast<int>(age * 30.0) % 3 == 1) ? 0.35f : 1.0f;
  return k;
}

inline bool FlashDone(const FlashLight& f, double now) { return now - f.t0 >= f.attack + f.decay; }

// The flashes in flight; at most kMaxFlashes (the oldest go first).
inline std::vector<FlashLight> g_flash_lights;
constexpr size_t kMaxFlashes = 24;
inline unsigned long long g_flash_lit_frames = 0;  // frames the lighting pass drew at least one flash (probe)

inline void PushFlash(const FlashLight& f) {
  if (g_flash_lights.size() >= kMaxFlashes) g_flash_lights.erase(g_flash_lights.begin());
  g_flash_lights.push_back(f);
}

// Drops the finished flashes. -> how many are left.
inline size_t PruneFlashes(double now) {
  size_t k = 0;
  for (const FlashLight& f : g_flash_lights)
    if (!FlashDone(f, now)) g_flash_lights[k++] = f;
  g_flash_lights.resize(k);
  return k;
}

}  // namespace pstf
