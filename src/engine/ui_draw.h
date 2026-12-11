// SPDX-License-Identifier: GPL-2.0-or-later
// Engine adapter: flat UI shapes and pictures drawn with our own GL program in the middle of the engine's UI pass,
// the way the 3D die is (engine/die_draw.h): a menu item's `frame lua` calls in, what the menu drew before it is
// flushed under, every item after it lands on top. Rounded rectangles with a gradient, border, inner glow, grain
// and a soft shadow, filled with a colour or a picture (two pictures split for a before/after compare).
// Game thread only.
#pragma once
#include <cstdint>
#include <string>

namespace pstf::engine {

struct UiShape {
  float x = 0, y = 0, w = 0, h = 0;  // UI px (Infinity_GetScreenSize space), y down
  float radius = 0;                  // corner radius, UI px (h/2 = a pill)
  uint32_t top = 0, bottom = 0;      // fill 0xAARRGGBB, top to bottom
  uint32_t border = 0;               // 0xAARRGGBB
  float border_w = 0;                // UI px, inside the shape
  uint32_t glow = 0;                 // inner glow along the edge, 0xAARRGGBB
  float glow_w = 0;                  // UI px
  float shadow = 0;                  // soft black shadow round it, UI px
  float shadow_a = 0.5f;
  float grain = 0;                   // 0..1, noise on the fill
  int tex = -1;                      // texture slot: the picture covers the shape (cropped to its aspect)
  int tex2 = -1;                     // with split: tex left of split, tex2 right of it
  float split = -1;                  // 0..1 across the shape
  float alpha = 1;
};

// A piece of a texture atlas drawn as a 9-slice: its corners keep their size (insets x k), edges and the middle
// tile (mirrored) or stretch. 3-slices are 9-slices with two insets 0.
struct UiSprite {
  float x = 0, y = 0, w = 0, h = 0;   // UI px
  int slot = 0;                       // texture slot of the atlas
  float sx = 0, sy = 0, sw = 0, sh = 0;  // the piece in the atlas, px
  float l = 0, t = 0, r = 0, b = 0;   // slice insets, atlas px
  float k = 0.5f;                     // UI px per atlas px (the insets' and tiles' size)
  uint32_t tint = 0xFFFFFFFF;         // multiplies the texture, 0xAARRGGBB
  bool tile = true;                   // edges and middle tile; false = stretch
};
void UiDrawSprite(const UiSprite& s);

// Flushes the engine's batch and saves its GL state. False (draw nothing) when GL or the shaders are unavailable.
bool UiDrawBegin(float ui_w, float ui_h);
void UiDraw(const UiShape& s);
void UiDrawEnd();  // puts the engine's GL state back
// Puts a picture into slot 0..7 (RGBA, top row first). Game thread, between frames or inside Begin/End.
bool UiTexture(int slot, const uint8_t* rgba, int w, int h, bool mipmaps = true);
void UiTextureSize(int slot, int* w, int* h);
// Probe: shapes drawn, frames, failures, why.
std::string UiDrawStats();

}  // namespace pstf::engine
