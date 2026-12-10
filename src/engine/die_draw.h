// SPDX-License-Identifier: GPL-2.0-or-later
// Engine adapter: draws the roll panel's d20 (modules/rolls/die3d.h) with our own GL program, in the
// middle of the engine's UI pass. Called from the die item's `frame lua` (drawItem evaluates it while it
// draws that item), so everything the menu drew before it is flushed under the die and every item after
// it (sparks, the flying bonus, the banner) lands on top, as with the BAM. Game thread only.
#pragma once
#include <cstdint>
#include <string>

#include "modules/rolls/d10.h"
#include "modules/rolls/die3d.h"

namespace pstf::engine {

// The number atlas (tools/make_dice_bams.py d20_numbers.bin); read on the first draw.
void SetDieAtlasPath(const std::wstring& path);

// Draws `fr` centred at (cx, cy) in UI coordinates with the BAM's 150 px box `box` wide (radius 52/150
// of it, times fr.scale). ui_w x ui_h = Infinity_GetScreenSize (the UI's size in the current viewport).
// False (nothing drawn) when GL, the shaders or the atlas are unavailable: the caller shows the BAM.
// colors: nullptr = the roll panel's green die (rolls::die3d::RollPanelColors); alpha 0..1 for the whole die.
bool DrawDie(const rolls::die3d::Frame& fr, float cx, float cy, float box, float ui_w, float ui_h,
             const rolls::die3d::Colors* colors = nullptr, float alpha = 1.0f);

// The initiative d10 (modules/rolls/d10.h) in pose `pose`, centred at (cx, cy) UI px, `radius` UI px.
// mat: the shader's material (tbc/init_dice.h DieMat, all still), accent 0..255.
struct D10Look {
  const rolls::die3d::Colors* colors = nullptr;
  int mat = 0;
  double accent[3] = {0, 0, 0};
  float alpha = 1;
  int shadow = 0;     // 1: the die's silhouette in black (its rim, drawn a little bigger first); 2: a soft round shadow
  float speck = 0;    // glitter flecks (0 none, 1 many)
};
constexpr double kD10TextSpan = 1.4;  // one atlas cell covers this much of a kite's pole-to-tip length
bool DrawD10(const rolls::die3d::M3& pose, float cx, float cy, float radius, float ui_w, float ui_h, const D10Look& look);

// Draw calls that drew / failed since start (probe).
void DieDrawStats(int* drawn, int* failed, std::string* why);
// Probe: the next draw reads back the pixel at the die's centre (after the die, before later items).
void ArmDieProbe();
bool DieProbePixel(uint8_t rgb[3]);  // false until an armed draw happened

}  // namespace pstf::engine
