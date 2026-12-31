// SPDX-License-Identifier: GPL-2.0-or-later
// The volumetric ground fog's rules (modules/lighting/volume_logic.h).
#include "mini_test.h"

#include <cmath>
#include <fstream>
#include <iterator>
#include <string>

#include "modules/lighting/volume_logic.h"

using namespace pstf::lighting;
using pstf::atmosphere::FogFall;

TEST_CASE("volumetric fog: the layers over any surface add up to the flat fog's share there") {
  CHECK(SliceEdge(0) == 0.0f && std::fabs(SliceEdge(kSlices) - 150.0f) < 1e-3f);
  for (int i = 0; i < kSlices; ++i) CHECK(SliceEdge(i) < SliceEdge(i + 1));
  CHECK(SliceEdge(1) < 4.0f && SliceEdge(kSlices) - SliceEdge(kSlices - 1) > 20.0f);  // thin at the floor
  for (float h : {0.0f, 3.0f, 20.0f, 42.0f, 90.0f, 149.0f, 150.0f, 400.0f}) {
    float sum = 0;
    for (int i = 0; i < kSlices; ++i) {
      CHECK(SliceShare(i, h) >= 0.0f);
      if (SliceEdge(i + 1) <= h) CHECK(SliceShare(i, h) == 0.0f);  // inside the wall
      sum += SliceShare(i, h);
    }
    CHECK(std::fabs(sum - FogFall(h)) < 1e-5f);
  }
}

TEST_CASE("volumetric fog: a bigger screen does not cost more") {
  CHECK(VolumeScale(1024, 784) == 2);
  CHECK(VolumeScale(1920, 1080) == 2);
  CHECK(VolumeScale(2560, 1440) == 3);
  CHECK(VolumeScale(3840, 2160) == 4);
  CHECK(VolumeScale(1, 1) == 2);
}

TEST_CASE("volumetric fog: a creature shades the fog behind it, seen from the light, and no other") {
  const Post p{100, 100, 12, 70};
  auto shade = [&](float x, float y, float z) { return PostShade(p, x, y, z, 0, 100, 40); };  // the light is 100 px to its left
  CHECK(shade(160, 100, 5) > 0.95f);
  CHECK(shade(60, 100, 5) == 0.0f);    // between the two
  CHECK(shade(100, 180, 5) == 0.0f);   // beside it
  CHECK(shade(160, 100, 140) == 0.0f);  // over its head
  const float edge = PostShade(p, 160, 114, 5, 0, 100, 40);
  CHECK(edge > 0.05f && edge < 0.98f);  // soft
  CHECK(PostShade(p, 0, 100, 40, 0, 100, 40) == 0.0f);  // at the light itself
  CHECK(InTheLight(p, 104, 100) && !InTheLight(p, 130, 100));
  const Post o = PostOf(50, 200, 130, 60);
  CHECK(o.x == 50 && o.y == 200 && o.height == 70 && std::fabs(o.radius - 14.4f) < 1e-4f);
  CHECK(PostOf(0, 100, 0, 400).radius == 26.0f && PostOf(0, 100, 99, 2).height == 10.0f);
}

TEST_CASE("volumetric fog: the shaders and the rules use the same numbers") {
  std::ifstream f(PSTF_SOURCE_DIR "/src/modules/lighting/volume_glsl.h", std::ios::binary);
  const std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  static_assert(kSlices == 10 && kMostPosts == 8, "volume_glsl.h: u_edge[11], the layers' loops, u_post[8]");
  CHECK(s.find("uniform float u_edge[11];") != std::string::npos && s.find("uniform vec4 u_post[8];") != std::string::npos);
  CHECK(s.find("vec2(1.0, 0.72)") != std::string::npos);  // kFloorSlant
  CHECK(s.find("exp(-max(h, 0.0) / 42.0) * clamp(1.0 - h / 150.0, 0.0, 1.0)") != std::string::npos);  // FogFall
}
