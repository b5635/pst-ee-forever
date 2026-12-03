// SPDX-License-Identifier: GPL-2.0-or-later
// Engine adapter: the animated faces of the bottom bar, shown with the in-between frames of the HD BAMs (rules:
// modules/smooth/portrait_anim.h; evidence: symbols.h "Bottom bar faces"). CGameSprite::RenderPortraitPST is hooked: for the draw
// the cell points at one of our extra cycles, then at the engine's own again. A BAM without them is left alone. Game thread only.
#pragma once
#include <cstdint>

namespace pstf::engine {

struct FaceStats {
  bool installed = false, on = true;
  uint64_t draws = 0;     // face draws seen
  uint64_t smooth = 0;    // of them drawn from an extra cycle
  uint64_t between = 0;   // of them with an in-between frame
  uint64_t steps = 0;     // the engine's frame changes
  double step_ms = 0;     // time between the last two
};

bool InstallFaceTween();
void SetFaceTweenOn(bool on);
FaceStats FaceTweenState();

}  // namespace pstf::engine
