// SPDX-License-Identifier: GPL-2.0-or-later
// Volumetric ground fog ([atmosphere] volumetric): the fog as layers over the floor instead of a veil on the picture, lit by every lamp
// and spell from where it stands, with the shadows of walls and creatures in it. Rules volume_logic.h, shaders volume_glsl.h. Called from
// the lighting composite: Build() before it (which then leaves the flat fog out), Show() right after it. The caller keeps the GL state.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "modules/atmosphere/atmosphere_module.h"
#include "modules/lighting/lighting_logic.h"
#include "modules/lighting/volume_logic.h"

namespace pstf::engine { struct Gl; }
namespace pstf::lighting {

// A light as the light pass drew it this frame: its colour with every gain and flicker in it.
struct VolumeLight {
  BakedLight at;
  Rgb colour;
  uint32_t wall_bits = 0;  // the wall polygons it is behind (WallMask::Texture), and how much each keeps off
  float wall[32] = {};
};
struct VolumeScene {
  ViewMap vm;
  int vx = 0, vy = 0, vw = 0, vh = 0;
  atmosphere::Air air;
  Rgb ambient{1, 1, 1};
  const std::vector<VolumeLight>* lights = nullptr;
  std::vector<Post> posts;   // the creatures in view that throw shadows
  float post_k = 1;          // how dark those are
  int steps = 0;             // of the march past the walls, 0 = none
  int height_texel = 2;
  // Textures, 0 = not there this frame. wall_heights: a texture unit that already holds them, -1 = none.
  unsigned height_tex = 0, info_tex = 0, cov_tex = 0, light_walls_tex = 0, air_tex = 0, emis_tex = 0, fxm_tex = 0;
  int wall_heights = -1;
};
class VolumeFog {
 public:
  // False = it can't (said in the log once): draw the flat fog instead.
  bool Build(const engine::Gl& gl, const VolumeScene& s);
  // Over the picture in `fbo`, window x from side0 to side1. measure = only its share of each pixel, into red.
  void Show(const engine::Gl& gl, const VolumeScene& s, unsigned fbo, float side0, float side1, bool measure);
  int lights() const { return lights_; }
  int shadowed() const { return shadowed_; }  // lights with at least one creature in the way
  int width() const { return w_; }
  int height() const { return h_; }

 private:
  struct Program {
    unsigned id = 0;
    int At(const engine::Gl& gl, const char* name) const;
    mutable std::vector<std::pair<const char*, int>> known;
  };
  bool SetUp(const engine::Gl& gl);
  bool Targets(const engine::Gl& gl, int w, int h);
  void Common(const engine::Gl& gl, const Program& p, const VolumeScene& s) const;
  bool ready_ = false, failed_ = false;
  Program density_, ambient_, light_, blur_, show_;
  unsigned dens_[3] = {}, vol_[2] = {}, dens_fbo_ = 0, vol_fbo_[2] = {};
  int w_ = 0, h_ = 0, scale_ = 2, lights_ = 0, shadowed_ = 0;
};

}  // namespace pstf::lighting
