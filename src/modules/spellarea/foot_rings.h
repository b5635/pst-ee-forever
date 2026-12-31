// SPDX-License-Identifier: GPL-2.0-or-later
// The ring under a creature that something will hit: the spell areas (spell_area_module.cpp) and the weapon actions
// (modules/tbc/weapon_actions.inl) mark whom they take the same way.
#pragma once
#include <cstdint>
#include <vector>

#include "engine/combat.h"
#include "engine/frame.h"
#include "engine/gl_world.h"
#include "engine/render.h"
#include "engine/soft_draw.h"
#include "engine/sprites.h"

namespace pstf::spellarea {

enum class RingTone : uint8_t { Foe, Friend, Helped };

// Nothing for a creature that is not drawn, nor for a stranger in the fog: the ring would give it away.
inline void AddFootRing(std::vector<engine::PathMarkDraw>* marks, int32_t id, RingTone tone, float alpha) {
  engine::SpriteInfo s;
  if (!engine::GetSprite(id, &s) || !s.renderable) return;
  if (tone == RingTone::Foe && engine::PartyVisBits(id) == 0) return;
  int x = s.x, y = s.y;
  engine::InterpDrawPos(id, &x, &y);
  // a UI mark (gl_world UiMarkBegin): shown as drawn, not lit with the floor, so no night colours
  static const float kTone[3][3] = {{1.0f, 0.72f, 0.32f}, {1.0f, 0.20f, 0.12f}, {0.36f, 0.86f, 0.66f}};
  const float* c = kTone[static_cast<int>(tone)];
  marks->push_back({engine::PathMark::Ring, float(x), float(y), 27.0f, {c[0], c[1], c[2]}, alpha});
}
inline void DrawFootRings(const std::vector<engine::PathMarkDraw>& marks, float seconds) {
  if (marks.empty()) return;
  const bool mark = engine::UiMarkBegin(nullptr);
  engine::DrawPathMarks(marks.data(), static_cast<int>(marks.size()), seconds);
  if (mark) engine::UiMarkEnd();
}

}  // namespace pstf::spellarea
