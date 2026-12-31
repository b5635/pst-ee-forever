// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Contributors to the GemRB project <https://gemrb.org> (parser cases from
// gemrb/tests/core/Test_AreaSceneData.cpp)
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "engine/symbols.h"
#include "core/patch_math.h"
#include "mini_test.h"
#include "modules/lighting/lighting_logic.h"

using namespace pstf;
using namespace pstf::lighting;

namespace {
bool Near(double a, double b, double eps = 1e-4) { return std::fabs(a - b) <= eps; }

void U32(std::vector<uint8_t>& o, uint32_t v) {
  for (int i = 0; i < 4; ++i) o.push_back(uint8_t(v >> (8 * i)));
}
std::vector<uint8_t> MapBytes(const char magic[4], uint32_t w, uint32_t h, uint32_t texel, float unit,
                              const std::vector<uint8_t>& payload) {
  std::vector<uint8_t> o(magic, magic + 4);
  U32(o, 1);
  U32(o, w);
  U32(o, h);
  U32(o, texel);
  uint32_t bits;
  std::memcpy(&bits, &unit, 4);
  U32(o, bits);
  U32(o, 0);
  U32(o, 0);
  o.insert(o.end(), payload.begin(), payload.end());
  return o;
}
SceneMap Uniform(int w, int h, uint16_t v, float unit) {
  std::vector<uint8_t> p(size_t(w) * h * 2);
  for (size_t i = 0; i < p.size(); i += 2) {
    p[i] = uint8_t(v);
    p[i + 1] = uint8_t(v >> 8);
  }
  const auto b = MapBytes("GLH1", w, h, 2, unit, p);
  SceneMap m;
  ReadMap(b.data(), b.size(), "GLH1", 2, m);
  return m;
}
}  // namespace

TEST_CASE("lighting: manifest call sites reach the functions they name") {
  struct {
    uint32_t rva;
    const uint8_t* b;
    uint64_t want;
  } calls[] = {{sym::kRvaFloatMsgCall, sym::kFloatMsgCallBytes, sym::kVaFloatMsgRender},
               {sym::kRvaTransitionsCall, sym::kTransitionsCallBytes, sym::kVaRenderTransitions},
               {sym::kRvaFogCall, sym::kFogCallBytes, sym::kVaRenderFog},
               {sym::kRvaPostRenderCall, sym::kPostRenderCallBytes, sym::kVaPostRender},
               {sym::kRvaBeginScaledFlushCall, sym::kBeginScaledFlushCallBytes, sym::kImageBase + sym::kRvaDrawFlush},
               {sym::kRvaEndScaledFlushCall, sym::kEndScaledFlushCallBytes, sym::kImageBase + sym::kRvaDrawFlush}};
  for (const auto& c : calls) {
    auto t = Rel32Target(sym::kImageBase + c.rva, c.b);
    CHECK(t && *t == c.want);
  }
  // movups [rip+disp], xmm2 at 1404B4394 -> 14601AD88; lea rax, [rip+disp] at 1404B4A89 -> 1437FAE20
  int32_t d = 0;
  std::memcpy(&d, sym::kWorldStStoreBytes + 3, 4);
  CHECK(sym::kImageBase + sym::kRvaWorldStStore + 7 + d == sym::kVaWorldSt);
  std::memcpy(&d, sym::kProgramTableLeaBytes + 3, 4);
  CHECK(sym::kImageBase + sym::kRvaProgramTableLea + 7 + d == sym::kVaProgramTable);
  // lea rax, dword_14601AEC0 (scratch surfaces) at 1404B6BDB; mov dword_14601ADE0, ecx (draw colour) at 1404B4726
  std::memcpy(&d, sym::kScratchLeaBytes + 3, 4);
  CHECK(sym::kImageBase + sym::kRvaScratchLea + 7 + d == sym::kVaScratch);
  std::memcpy(&d, sym::kDrawColorStoreBytes + 2, 4);
  CHECK(sym::kImageBase + sym::kRvaDrawColorStore + 6 + d == sym::kVaDrawColor);
  CHECK(sym::kCellFrameStoreBytes[3] == 0x18 && sym::kCellSeqStoreBytes[3] == 0x1A);  // +0x118 / +0x11A
  CHECK(sym::kAreaTypeReadBytes[4] == sym::kOffAreaType);
}

TEST_CASE("lighting: the scratch region our re-draws write back is the engine's own quad") {
  // gl_world.cpp takes the base from these bytes at install (sym::LeaTarget), not from a constant:
  // MSVC 2022 folds a constant destination into four MOVD stores, and MOVD cannot carry a 64-bit
  // absolute displacement - the shipped 0.1.9 build emitted disp32 = 0 and every HD sprite
  // replacement died writing to address 0 (pst_forever.dll+0x95343, right after the batch flush).
  int32_t d = 0;
  std::memcpy(&d, sym::kScratchLeaBytes + 3, 4);
  CHECK(sym::LeaTarget(sym::kImageBase + sym::kRvaScratchLea, static_cast<uint32_t>(d)) == sym::kVaScratch);
  // The two surfaces' [2]/[3], the region the next textured quad samples: nearest at +0, linear at +48.
  CHECK(sym::kVaScratch + sym::kOffScratchX == 0x14601AEC8ull);
  CHECK(sym::kVaScratch + sym::kOffScratchY == 0x14601AECCull);
  CHECK(sym::kVaScratch + sym::kScratchStride + sym::kOffScratchX == 0x14601AEF8ull);
  CHECK(sym::kVaScratch + sym::kScratchStride + sym::kOffScratchY == 0x14601AEFCull);
}

TEST_CASE("lighting: lights.txt parse (GemRB ParseValid / ParseKeyLine)") {
  const char* text =
      "# GemRB baked scene lights\nversion 1\nsize 100 80\nunknown 1 2 3\n"
      "light 10.0000 20.0000 30.0000 120.0000 1.0000 0.4000 0.1000 0.8000 fire 1\n"
      "light 50.5000 60.2500 12.0000 80.0000 0.2000 0.3000 1.0000 0.4000 pool 0\n";
  AreaScene s;
  CHECK(ParseLights(text, s));
  CHECK(s.lights.size() == 2);
  CHECK(!s.has_key);
  CHECK(s.size_w == 100 && s.size_h == 80);
  CHECK(s.lights[0].x == 10.0f && s.lights[0].y == 20.0f && s.lights[0].z == 30.0f);
  CHECK(s.lights[0].radius == 120.0f && s.lights[0].r == 1.0f && s.lights[0].g == 0.4f && s.lights[0].b == 0.1f);
  CHECK(s.lights[0].strength == 0.8f && s.lights[0].kind == Kind::Fire && s.lights[0].casts_shadow);
  CHECK(s.lights[1].kind == Kind::Pool && !s.lights[1].casts_shadow && s.lights[1].x == 50.5f);

  AreaScene k;
  CHECK(ParseLights("version 1\nkey -0.2500 0.9682 0.5000 1.0000 0.9000 0.8000\n"
                    "light 10 20 30 120 1 0.4 0.1 0.8 fire 1\n",
                    k));
  CHECK(k.has_key && k.key_dir[0] == -0.25f && k.key_dir[1] == 0.9682f && k.key_strength == 0.5f);
  CHECK(k.key_ambient[0] == 1.0f && k.key_ambient[1] == 0.9f && k.key_ambient[2] == 0.8f);
}

TEST_CASE("lighting: lights.txt skips malformed lines, rejects a missing/other version, clamps") {
  AreaScene s;
  CHECK(ParseLights("version 1\nlight 1 2 3\nlight 10 20 30 100 1 0.5 0.2 0.8 fire 1\nlight 4 5 6 70 1 1 1 1 nope 1\n",
                    s));
  CHECK(s.lights.size() == 1 && s.lights[0].kind == Kind::Fire && s.lights[0].x == 10.0f);
  AreaScene none;
  CHECK(!ParseLights("light 10 20 30 100 1 0 0 1 fire 1\n", none));
  CHECK(none.lights.empty());
  CHECK(!ParseLights("version 2\nlight 10 20 30 100 1 0 0 1 fire 1\n", none));
  AreaScene c;
  CHECK(ParseLights("version 1\r\nlight 0 0 0 2000 2 -1 0.5 3 magic 0\r\nlight 0 0 0 1 1 1 1 1 steady 0\r\n", c));
  CHECK(c.lights.size() == 2 && c.lights[0].radius == 600.0f && c.lights[0].r == 1.0f && c.lights[0].g == 0.0f);
  CHECK(c.lights[0].strength == 1.0f && c.lights[1].radius == 10.0f && c.lights[1].kind == Kind::Steady);
}

TEST_CASE("lighting: GLH1/GLN1/GLA1 maps (GemRB ReadMap cases)") {
  std::vector<uint8_t> payload(3 * 2 * 2);
  for (size_t i = 0; i < payload.size(); ++i) payload[i] = uint8_t(i + 1);
  auto good = MapBytes("GLH1", 3, 2, 2, 0.0625f, payload);
  SceneMap m;
  CHECK(ReadMap(good.data(), good.size(), "GLH1", 2, m));
  CHECK(m.w == 3 && m.h == 2 && m.texel == 2 && m.unit == 0.0625f);
  CHECK(m.data.size() == payload.size() && m.data[0] == 1 && m.data[11] == 12);
  auto wrong = MapBytes("GLN1", 3, 2, 2, 0.0625f, payload);
  SceneMap bad;
  CHECK(!ReadMap(wrong.data(), wrong.size(), "GLH1", 2, bad));
  CHECK(bad.data.empty() && bad.w == 0);
  std::vector<uint8_t> trunc(20, 1);
  std::memcpy(trunc.data(), "GLH1", 4);
  CHECK(!ReadMap(trunc.data(), trunc.size(), "GLH1", 2, bad));
  good.pop_back();  // size must be exact
  CHECK(!ReadMap(good.data(), good.size(), "GLH1", 2, bad));

  std::vector<uint8_t> rgb(3 * 2 * 3);
  for (size_t i = 0; i < rgb.size(); ++i) rgb[i] = uint8_t(i * 7);
  auto nb = MapBytes("GLN1", 3, 2, 2, 1.0f, rgb);
  SceneMap n;
  CHECK(ReadMap(nb.data(), nb.size(), "GLN1", 3, n));
  CHECK(n.w == 3 && n.h == 2 && n.data[0] == 0 && n.data[17] == uint8_t(17 * 7));
  CHECK(!ReadMap(nb.data(), nb.size(), "GLA1", 1, bad));
  std::vector<uint8_t> ao(6);
  for (size_t i = 0; i < ao.size(); ++i) ao[i] = uint8_t(255 - i * 20);
  auto ab = MapBytes("GLA1", 3, 2, 2, 1.0f, ao);
  SceneMap a;
  CHECK(ReadMap(ab.data(), ab.size(), "GLA1", 1, a));
  CHECK(a.data[0] == 255 && a.data[5] == uint8_t(255 - 5 * 20));
}

TEST_CASE("lighting: HeightAt nearest + clamped, HeightFloats (GemRB HeightAtNearestClamped)") {
  std::vector<uint8_t> p(4 * 2 * 2);
  for (int i = 0; i < 8; ++i) {
    p[size_t(i) * 2] = uint8_t(i);
    p[size_t(i) * 2 + 1] = 0;
  }
  auto b = MapBytes("GLH1", 4, 2, 2, 0.0625f, p);
  SceneMap m;
  CHECK(ReadMap(b.data(), b.size(), "GLH1", 2, m));
  CHECK(HeightAt(m, 0.0f, 0.0f) == 0.0f);
  CHECK(HeightAt(m, 2.0f, 0.0f) == 1.0f * 0.0625f);
  CHECK(HeightAt(m, 3.9f, 0.1f) == 1.0f * 0.0625f);
  CHECK(HeightAt(m, 6.0f, 2.0f) == 7.0f * 0.0625f);
  CHECK(HeightAt(m, -10.0f, -10.0f) == 0.0f);
  CHECK(HeightAt(m, 1000.0f, 1000.0f) == 7.0f * 0.0625f);
  const auto f = HeightFloats(m);
  CHECK(f.size() == 8 && f[0] == 0.0f && f[5] == 5 * 0.0625f && f[7] == 7 * 0.0625f);
  SceneMap empty;
  CHECK(HeightAt(empty, 1, 1) == 0.0f);
}

TEST_CASE("lighting: falloff (squashed y, height, radius edge)") {
  CHECK(Near(Falloff(0, 0, 0, 0, 0, 0, 100), 1.0));
  CHECK(Near(Falloff(0, 0, 0, 50, 0, 0, 100), 0.5625));  // (1 - 0.25)^2
  CHECK(Near(Falloff(0, 0, 0, 0, 36, 0, 100), 0.5625));  // 36 / 0.72 = 50
  CHECK(Near(Falloff(0, 0, 0, 0, 0, 50, 100), 0.5625));
  CHECK(Falloff(0, 0, 0, 100, 0, 0, 100) == 0.0f);
  CHECK(Falloff(0, 0, 0, 0, 80, 0, 100) == 0.0f);  // 80/0.72 > 100
}

TEST_CASE("lighting: height-map occlusion (flat lit, wall in the band blocks, far wall does not)") {
  // Flat floor: Q is always above the surface it is drawn over -> no hits.
  const SceneMap flat = Uniform(256, 256, 0, 0.0625f);
  CHECK(Occlusion(flat, 100, 300, 0, 100, 100, 50, 16, 2.0f, 48.0f, 0.0f) == 1.0f);
  // Uniform height H: diff = (1 + T)(H - qz). H = 20 px, light 10 px up: diff in [22.9, 45.7] -> blocked.
  const SceneMap wall20 = Uniform(256, 256, 320, 0.0625f);  // 320 / 16 = 20 px
  CHECK(Near(HeightAt(wall20, 10, 10), 20.0));
  CHECK(Occlusion(wall20, 100, 300, 0, 100, 100, 10, 16, 2.0f, 48.0f, 0.0f) == 0.0f);
  // H = 100 px: diff > thickness 48 (the surface is far behind) -> lit.
  const SceneMap wall100 = Uniform(256, 256, 1600, 0.0625f);
  CHECK(Occlusion(wall100, 100, 300, 0, 100, 100, 10, 16, 2.0f, 48.0f, 0.0f) == 1.0f);
  CHECK(Occlusion(wall20, 100, 300, 0, 100, 100, 10, 0, 2.0f, 48.0f, 0.0f) == 1.0f);  // steps 0 = off
}

TEST_CASE("lighting: shader jitter hash and the falloff debug pixel") {
  // fract(52.9829189 * fract(0.5 * 0.06711056 + 0.5 * 0.00583715)) = fract(52.9829189 * 0.036473855)
  CHECK(Near(Jitter(0.5f, 0.5f), 0.932485, 1e-3));
  for (float x = 0.5f; x < 300; x += 17.0f) {
    const float j = Jitter(x, x * 0.7f + 0.5f);
    CHECK(j >= 0.0f && j < 1.0f);
  }
  const float st[4] = {2.0f / 800, -2.0f / 600, -2.0f * 100 / 800 - 1, 2.0f * 50 / 600 + 1};
  const ViewMap m = MakeViewMap(800, 600, st, 900, 1950);
  BakedLight l;
  l.x = 1400;
  l.y = 2300;
  l.z = 0;
  l.radius = 100;
  FalloffPixel f{};
  // light-buffer pixel (199, 149) at to_phys 2: phys (399, 299) -> area (1399, 2301): on the light, flat
  CHECK(DebugFalloffAt(m, 2.0f, 199, 149, l, nullptr, 0, &f));
  CHECK(f.red == 0.0f && Near(f.green, 0.5 * Falloff(1399, 2301, 0, 1400, 2300, 0, 100), 1e-5));
  CHECK(!DebugFalloffAt(m, 2.0f, 10, 10, l, nullptr, 0, &f));  // far outside
  const SceneMap wall = Uniform(2048, 2048, 320, 0.0625f);   // 20 px everywhere: vertical
  CHECK(DebugFalloffAt(m, 2.0f, 199, 140, l, &wall, 16, &f) && f.red == 0.5f);
}

TEST_CASE("lighting: wrapped Lambert and the normal ratio") {
  const float up[3] = {0, 0, 1}, side[3] = {1, 0, 0}, l_up[3] = {0, 0, 1}, l_side[3] = {1, 0, 0};
  CHECK(Near(Lambert(up, l_up), 1.0));
  CHECK(Near(Lambert(up, l_side), 0.4 / 1.4));
  CHECK(Near(NormalRatio(up, l_up), 1.0));
  CHECK(Near(NormalRatio(side, l_side), 2.5));  // 1 / (0.4/1.4) = 3.5, clamped to 2.5
}

TEST_CASE("lighting: ambient by area type, key tint, light scale, flicker") {
  Rgb d = Ambient(0x20, 1.0f, nullptr, true);
  CHECK(Near(d.r, 0.66 * 0.97) && Near(d.g, 0.66 * 0.98) && Near(d.b, 0.66 * 1.05));
  Rgb o = Ambient(0x01, 1.0f, nullptr, true);
  CHECK(Near(o.r, 0.86 * 0.97) && Near(o.b, std::fmin(1.0, 0.86 * 1.05)));
  Rgb c = Ambient(0x08, 1.0f, nullptr, true);  // city: the "other" 0.76
  CHECK(Near(c.g, 0.76 * 0.98));
  Rgb none = Ambient(0x20, 0.0f, nullptr, true);  // strength 0 = no darkening
  CHECK(Near(none.r, 0.97) && Near(none.g, 0.98) && Near(none.b, 1.0));
  AreaScene k;
  k.has_key = true;
  k.key_ambient[0] = 1.2f;
  k.key_ambient[1] = 1.0f;
  k.key_ambient[2] = 0.8f;
  Rgb t = Ambient(0x20, 1.0f, &k, true);
  const double l = Luma(d);
  CHECK(Near(t.r, d.r * 0.5 + 0.5 * l * 1.2) && Near(t.b, d.b * 0.5 + 0.5 * l * 0.8));
  Rgb off = Ambient(0x20, 1.0f, &k, false);
  CHECK(Near(off.r, d.r));
  BakedLight bl;
  bl.strength = 0.8f;
  CHECK(Near(LightScale(bl, 1.0f, 1.0f, 0.5f), 0.48));
  CHECK(Flicker(Kind::Steady, 3, 12345) == 1.0f && Flicker(Kind::Pool, 0, 99) == 1.0f);
  CHECK(Near(Flicker(Kind::Magic, 0, 0), 0.92) && Near(Flicker(Kind::Fire, 0, 0), 0.88));
  for (double tm = 0; tm < 5000; tm += 37) {
    const float f = Flicker(Kind::Fire, 7, tm), g = Flicker(Kind::Magic, 7, tm);
    CHECK(f >= 0.76f && f <= 1.0f && g >= 0.84f && g <= 1.0f);
  }
}

TEST_CASE("lighting: composite (identity at 1, darkening, soft shoulder, highlight keep)") {
  Rgb c{0.4f, 0.3f, 0.2f};
  Rgb a = Composite(c, {1, 1, 1}, 1.25f, 0.6f);
  CHECK(Near(a.r, 0.4) && Near(a.g, 0.3) && Near(a.b, 0.2));
  Rgb h = Composite(c, {0.5f, 0.5f, 0.5f}, 1.25f, 0.6f);
  CHECK(Near(h.r, 0.2) && Near(h.b, 0.1));
  Rgb s = Composite({0.5f, 0.5f, 0.5f}, {2, 2, 2}, 1.25f, 0.6f);  // 1 + 1/(1 + 1/0.25) = 1.2
  CHECK(Near(s.r, 0.6));
  Rgb k = Composite({1, 1, 1}, {0.5f, 0.5f, 0.5f}, 1.25f, 0.6f);  // max 1 -> hi = 0.6: 0.5 + 0.5*0.6
  CHECK(Near(k.r, 0.8));
}

TEST_CASE("lighting: framebuffer <-> area mapping from the engine's uST (FBO branch)") {
  // DrawBeginScaled_GL FBO branch: ortho over rect l=100 t=50 w=800 h=600 (sub_1404B6DA0).
  const float st[4] = {2.0f / 800, -2.0f / 600, -2.0f * 100 / 800 - 1, 2.0f * 50 / 600 + 1};
  // view (1000, 2000): off = view - rect.left = (900, 1950)
  const ViewMap m = MakeViewMap(800, 600, st, 900, 1950);
  float x, y;
  ToArea(m, 0, 600, &x, &y);  // top-left pixel = the view origin
  CHECK(Near(x, 1000, 1e-2) && Near(y, 2000, 1e-2));
  ToArea(m, 0, 0, &x, &y);  // GL y is up: bottom-left
  CHECK(Near(x, 1000, 1e-2) && Near(y, 2600, 1e-2));
  ToArea(m, 800, 0, &x, &y);
  CHECK(Near(x, 1800, 1e-2) && Near(y, 2600, 1e-2));
  float px, py;
  ToPhys(m, 1400, 2300, &px, &py);
  CHECK(Near(px, 400, 1e-2) && Near(py, 300, 1e-2));
  BakedLight l;
  l.x = 1400;
  l.y = 2300;
  l.radius = 100;
  Rect r;
  CHECK(FootprintInBuffer(m, l, 2.0f, 400, 300, &r));
  CHECK(Near(r.x0, 150, 1e-2) && Near(r.x1, 250, 1e-2) && Near(r.y0, 114, 1e-2) && Near(r.y1, 236, 1e-2));
  l.x = 5000;  // off to the right
  CHECK(!FootprintInBuffer(m, l, 2.0f, 400, 300, &r));
  // Back-buffer branch (zoom 1): base slot scaled by dst/src; any uST maps the same way.
  const float st2[4] = {2.0f / 1024, -2.0f / 768, -1.0f, 1.0f};
  const ViewMap m2 = MakeViewMap(1024, 768, st2, 300, 400);
  ToArea(m2, 0, 768, &x, &y);
  CHECK(Near(x, 300, 1e-2) && Near(y, 400, 1e-2));
}

TEST_CASE("lighting fx: glow blend flags (RenderTexture 1404AEAE0)") {
  CHECK(!IsGlowBlend(0));            // SRC_ALPHA, 1-SRC_ALPHA
  CHECK(IsGlowBlend(0x8));           // 1-DST_COLOR, ONE
  CHECK(IsGlowBlend(0x200));         // DST_COLOR, ONE
  CHECK(IsGlowBlend(0x208));         // SRC_COLOR, ONE
  CHECK(IsGlowBlend(0x208 | 0x100)); // other bits do not matter
  CHECK(!IsGlowBlend(0x208 | 0x20000000));  // bit 29: multiply
  CHECK(!IsGlowBlend(0x40000000));   // the BAM v2 multiply flag is not a glow
  CHECK(sym::kRenderTextureBlendBytes[1] == 0x08 && sym::kRenderTextureBlendBytes[2] == 0x02);
  CHECK(sym::kRenderTextureCopy == 5 && sym::kRenderTextureBytes[0] == 0x4C);  // mov [rsp+20h], r9: 5 bytes
  CHECK(sym::kRender3dCopy == 6 && sym::kFxRender3dCopy == 6);  // 40 5x, 5x, 5x, 41 5x
}

TEST_CASE("lighting fx: vfx table parse and lookup") {
  VfxTable t;
  CHECK(ParseVfxTable("# header\nSPFIRE\t0\t0\t1.000\t0.500\t0.100\t0.2500\t10.0\t20.0\t42\n"
                      "SPFIRE\t0\t1\t1\t0.6\t0.2\t0.3\t11\t21\t40\n"
                      "spark\t2\t7\t0.2\t0.4\t1\t0.1\t3\t4\t5\nTOOLONGNAME 0 0 1 1 1 1 1 1 1\nbad line\n",
                      &t));
  CHECK(t.rows.size() == 3);
  const VfxFrame* f = t.Find("SPFIRE", 0, 1);
  CHECK(f && Near(f->g, 0.6) && Near(f->strength, 0.3) && f->cx == 11.0f && f->bright == 40);
  CHECK(t.Find("spfire", 0, 0) && Near(t.Find("spfire", 0, 0)->b, 0.1));  // case-insensitive
  CHECK(t.Find("SPARK", 2, 7) && t.Find("SPARK", 2, 7)->bright == 5);
  CHECK(!t.Find("SPFIRE", 1, 0) && !t.Find("SPFIRE", 0, 2) && !t.Find("SPFIR", 0, 0));
  CHECK(VfxKey("AB", 0, 1) != VfxKey("AB", 1, 0) && VfxKey("AB", 0, 0) != VfxKey("BA", 0, 0));
  VfxTable e;
  CHECK(!ParseVfxTable("# nothing\n", &e));
}

TEST_CASE("lighting fx: effect light from a glow draw (GemRB AddGlowLight numbers)") {
  VfxFrame v;
  v.r = 1.0f;
  v.g = 0.5f;
  v.b = 0.25f;
  v.strength = 0.2f;
  v.cx = 30;
  v.cy = 20;
  GlowDraw d;
  d.x = 100;
  d.y = 200;
  d.w = 60;
  d.h = 80;
  d.vfx = &v;
  BakedLight l;
  CHECK(FxLight(d, 2.6f, &l));
  CHECK(Near(l.x, 130) && Near(l.y, 280) && Near(l.z, 60));  // ground = frame bottom, drawn on (130, 220)
  CHECK(Near(l.radius, 104));                                 // 80 * 1.3
  CHECK(Near(l.r, 0.52) && Near(l.g, 0.26) && Near(l.b, 0.13));  // k = 0.2 * 2.6
  v.strength = 0.01f;
  CHECK(!FxLight(d, 2.6f, &l));  // too faint
  v.strength = 0.02f;
  CHECK(FxLight(d, 2.6f, &l) && Near(l.r, 0.12));  // k floor 0.12
  v.strength = 1.0f;
  CHECK(FxLight(d, 2.6f, &l) && Near(l.r, 0.9));   // k cap 0.9
  d.w = d.h = 10;
  CHECK(FxLight(d, 2.6f, &l) && l.radius == 60.0f);  // radius floor
  d.w = d.h = 1000;
  CHECK(FxLight(d, 2.6f, &l) && l.radius == 380.0f);  // radius cap
  d.vfx = nullptr;
  CHECK(!FxLight(d, 2.6f, &l));  // not in the table: no light
}

TEST_CASE("lighting fx: merge close effect lights, keep the strongest within budget") {
  auto mk = [](float x, float y, float r, float rad) {
    BakedLight l;
    l.x = x;
    l.y = y;
    l.z = 0;
    l.r = l.g = l.b = r;
    l.radius = rad;
    return l;
  };
  std::vector<BakedLight> in = {mk(0, 0, 0.2f, 100), mk(10, 10, 0.5f, 60), mk(500, 0, 0.1f, 60), mk(900, 0, 0.9f, 200)};
  auto out = MergeFxLights(in, 48.0f, 8);
  CHECK(out.size() == 3);
  CHECK(Near(out[0].r, 0.9) && out[0].x == 900.0f);  // strongest first
  CHECK(Near(out[1].r, 0.7) && out[1].x == 10.0f && out[1].radius == 100.0f);  // 0.5 + 0.2 merged
  auto two = MergeFxLights(in, 48.0f, 2);
  CHECK(two.size() == 2 && two[1].x == 10.0f);
  auto cap = MergeFxLights({mk(0, 0, 1.0f, 60), mk(1, 1, 1.0f, 60)}, 48.0f, 4);
  CHECK(cap.size() == 1 && cap[0].r == 1.5f);
}

TEST_CASE("lighting bloom: soft knee (GemRB PostFS, knee 0.18)") {
  CHECK(SoftKnee(0.1f, 0.45f, 0.18f) == 0.0f);                  // far below: nothing
  CHECK(Near(SoftKnee(1.0f, 0.45f, 0.18f), 0.55));              // above the knee: (l - t) / l
  CHECK(Near(SoftKnee(0.45f, 0.45f, 0.18f), 0.1, 1e-3));  // at t: k^2/(4k) / l = 0.045 / 0.45
  CHECK(SoftKnee(0.5f, 0.45f, 0.18f) > SoftKnee(0.4f, 0.45f, 0.18f));
}

TEST_CASE("lighting atmosphere v1: ramp by height, haze colour from the key light") {
  Atmosphere a;
  CHECK(AtmosphereT(a, 0) == 0.0f && AtmosphereT(a, 200) == 0.0f && AtmosphereT(a, 1024) == 1.0f);
  CHECK(Near(AtmosphereT(a, 612), 0.5));
  const Rgb c{0.8f, 0.2f, 0.4f}, hz{0.5f, 0.5f, 0.6f};
  const Rgb flat = ApplyAtmosphere(a, c, 100, hz, 1.0f);
  CHECK(flat.r == c.r && flat.g == c.g && flat.b == c.b);  // floor level: untouched
  const Rgb hi = ApplyAtmosphere(a, c, 1024, hz, 1.0f);
  // t = 1: r = 0.8 -> desat (l = 0.4022): 0.76818; contrast (v-0.5)*0.95+0.5: 0.75477; haze + (0.5-v)*0.06:
  // 0.73948
  CHECK(Near(hi.r, 0.73948, 1e-4));
  // black void at the saturated height stays exactly black (no contrast lift, no haze)
  const Rgb black = ApplyAtmosphere(a, {0, 0, 0}, 1024, hz, 1.0f);
  CHECK(black.r == 0.0f && black.g == 0.0f && black.b == 0.0f);
  const Rgb off = ApplyAtmosphere(a, c, 1024, hz, 0.0f);
  CHECK(off.r == c.r);
  AreaScene s;
  const Rgb amb{0.6f, 0.6f, 0.6f};
  CHECK(HazeColour(s, amb).r == 0.6f);  // no key line: the ambient
  s.has_key = true;
  s.key_ambient[0] = 1.2f;
  s.key_ambient[1] = 1.0f;
  s.key_ambient[2] = 0.8f;
  const Rgb h = HazeColour(s, amb);  // key hue at the ambient luma 0.6: luma(key) = 1.037
  CHECK(Near(h.r, 1.2 / 1.037 * 0.6, 1e-3) && Near(h.b, 0.8 / 1.037 * 0.6, 1e-3));
}

TEST_CASE("lighting fx: emit list (vfxemit.txt) and the emit rule") {
  const auto names = ParseEmitList("# header\r\nA003INTR\r\ns031axst\nS031AXST\n\nTOOLONGNAME\n  \nSPMAGMIS\n");
  CHECK(names.size() == 3);  // case-folded, deduplicated, comments/blank/too long skipped
  CHECK(PackResRef("a003intr") == PackResRef("A003INTR") && PackResRef("AB") != PackResRef("ABC"));
  CHECK(Emits(names, "A003INTR", 0x1));         // normal blend, listed (CGameSprite::ApplyCastingEffect)
  CHECK(Emits(names, "s031axst", 0x30091));     // listed, any blend
  CHECK(!Emits(names, "DSTDDKKB", 0x30091));    // a creature, normal blend: no
  CHECK(Emits(names, "DSTDDKKB", 0x208));       // anything additive emits
  CHECK(!Emits(names, "", 0x1) && Emits(names, "", 0x200));  // unknown cell: only by blend
  CHECK(!Emits(names, "GRNDGLOW", 0x208 | 0x20000000));      // multiply is not a glow
}

TEST_CASE("lighting: hand light table (Ignus) and pattern match") {
  const auto t = ParseHandLights("# c\n????IGYB 1.0 0.55 0.22 240 55 fire 1.0\nBAD 1 1\nlongpattern1 1 1 1 1 1 fire\n"
                                 "x?z 2 -1 0.5 5 10 nope\nSPARK 0.5 0.5 1 900 20 magic\n");
  CHECK(t.size() == 2);
  CHECK(MatchPattern("????IGYB", "CSTDIGYB") && MatchPattern("????IGYB", "cat1igyb"));
  CHECK(!MatchPattern("????IGYB", "CSTDIGY") && !MatchPattern("????IGYB", "CSTDMRTB") && !MatchPattern("????IGYB", ""));
  CHECK(MatchPattern("SPARK", "SPARK") && !MatchPattern("SPARK", "SPARKS") && !MatchPattern("SPARK", "SPAR"));
  CHECK(FindHandLight(t, "DWLKIGYB") == &t[0] && !FindHandLight(t, "DSTDDKKB") && !FindHandLight(t, ""));
  CHECK(t[1].light.radius == 600.0f && t[1].light.kind == Kind::Magic);  // radius clamped
  GlowDraw d;
  d.x = 100;
  d.y = 200;
  d.w = 60;
  d.h = 90;
  const BakedLight l = HandLightAt(t[0], d, 0, 0.0, 1.0f);  // fire flicker at t=0, index 0: 0.88
  CHECK(Near(l.x, 130) && Near(l.y, 290) && Near(l.z, 55) && Near(l.radius, 240));
  CHECK(Near(l.r, 0.88) && Near(l.g, 0.55 * 0.88) && Near(l.b, 0.22 * 0.88, 1e-4));
}

TEST_CASE("lighting: creature lights (anim:N, Ignus = RESDATA [36]) are fixed to the creature") {
  const auto t = ParseHandLights("anim:36 1.0 0.55 0.22 240 55 steady 1.0\nanim:x 1 1 1 1 1 fire\n"
                                 "anim:70000 1 1 1 1 1 fire\n????IGYB 1 1 1 100 10 fire\n");
  CHECK(t.size() == 2 && t[0].anim == 36 && t[0].pattern[0] == 0 && t[1].anim == -1);
  CHECK(FindHandLight(t, "CSTDIGYB") == &t[1]);  // anim rows never match a BAM
  CHECK(FindCreatureLight(t, 36) == &t[0] && FindCreatureLight(t, 0xF024) == &t[0]);  // the section, or the id 0xF000 + it
  CHECK(!FindCreatureLight(t, 0xF124) && !FindCreatureLight(t, 0x1024));  // another mod's creature is not Ignus
  CHECK(!FindCreatureLight(t, 37) && !FindCreatureLight(t, -1));
  // Same light whatever the time: steady, at the feet, owned.
  const BakedLight a = CreatureLightAt(t[0], 500, 700, 0.0, 1.5f), b = CreatureLightAt(t[0], 500, 700, 12345.0, 1.5f);
  CHECK(Near(a.x, 500) && Near(a.y, 700) && Near(a.z, 55) && Near(a.radius, 240) && a.owned);
  CHECK(Near(a.r, 1.5) && Near(a.g, 0.55 * 1.5) && Near(b.r, a.r) && Near(b.b, a.b));
  // The owner's own sprite does not block its light; another creature 50 px away does.
  CHECK(OwnerSprite(500, 700, 520, 703) && !OwnerSprite(500, 700, 550, 700) && !OwnerSprite(500, 700, 500, 712));
}

TEST_CASE("lighting: the Encounters mod's elementals (data/vfxlight.tsv)") {
  std::ifstream in(std::string(PSTF_SOURCE_DIR) + "/data/vfxlight.tsv", std::ios::binary);
  const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  const auto t = ParseHandLights(text);
  CHECK(t.size() == 3);  // the shadowless lines are no lights
  const HandLight* ignus = FindGlowLight(t, "CSTDIGYB");
  const HandLight* fire = FindGlowLight(t, "MFIEG12");
  const HandLight* rock = FindGlowLight(t, "MELFWKE");
  CHECK(ignus && ignus->anim == 36 && ignus->noshadow && !ignus->stands);
  CHECK(fire && fire == FindCreatureLight(t, 0x7310) && fire->noshadow && !fire->stands);
  CHECK(rock && rock == FindCreatureLight(t, 0xE24C) && rock->noshadow && rock->stands);
  CHECK(!FindGlowLight(t, "MELWWK") && !FindGlowLight(t, "MAIRG1") && !FindGlowLight(t, "") && !FindGlowLight(t, nullptr));
  const auto air = ParseShadowless(text);
  CHECK(air.size() == 2 && Shadowless(air, "MAIRG1") && Shadowless(air, "maisg26"));
  CHECK(!Shadowless(air, "MEAEG1") && !Shadowless(air, "MFIEG1") && !Shadowless(air, "") && !Shadowless(air, nullptr));
  CHECK(MatchPattern("MFIEG*", "MFIEG1") && MatchPattern("MFIEG*", "MFIEG") && !MatchPattern("MFIEG*", "MFIE"));
}

TEST_CASE("lighting: burning creatures go out as they fall (data/fireframes.tsv)") {
  std::ifstream in(std::string(PSTF_SOURCE_DIR) + "/data/fireframes.tsv", std::ios::binary);
  const FireFrames t = ParseFireFrames(std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()));
  CHECK(t.size() == 66);
  CHECK(FireAt(t, "CDFBIGYB", 0, 0) == 1.0f && FireAt(t, "cdfbigyb", 0, 15) == 0.0f);  // Ignus falls
  CHECK(FireAt(t, "CGUPIGYB", 0, 0) == 0.0f && FireAt(t, "CGUPIGYB", 0, 16) == 1.0f);  // and gets up
  CHECK(FireAt(t, "CSTDIGYB", 0, 0) == 1.0f && FireAt(t, "MFIEG1", 9, 0) == 1.0f && FireAt(t, "MELFWK", 0, 0) == 1.0f);
  CHECK(FireAt(t, "MELFDE", 0, 0) == 1.0f && FireAt(t, "MELFDE", 0, 30) < kFireOut && FireAt(t, "MELFTW", 0, 0) < kFireOut);
  CHECK(FireAt(t, "MFIEG15", 45, 0) < kFireOut);
  CHECK(FireAt(t, "CDFBIGYB", 0, 99) == 1.0f && FireAt(t, "", 0, 0) == 1.0f && FireAt(t, nullptr, 0, 0) == 1.0f);
  const FireFrames odd = ParseFireFrames("# c\nA 0 50 200 -5\nTOOLONGNAME 0 1\nB x 1\nC 1\n");
  CHECK(odd.size() == 1 && Near(FireAt(odd, "A", 0, 0), 0.5) && FireAt(odd, "A", 0, 1) == 1.0f && FireAt(odd, "A", 0, 2) == 0.0f);
  CHECK(Near(FireStep(1.0f, 0.0f, 100), 0.75) && FireStep(0.1f, 0.0f, 100) == 0.0f && Near(FireStep(0.0f, 1.0f, 100), 0.25));
  CHECK(FireStep(0.5f, 0.5f, 100) == 0.5f && FireStep(0.5f, 0.0f, -5) == 0.5f);
}

TEST_CASE("lighting: contact shadow (replaces the BAM blob)") {
  CHECK(Near(ContactShadow(0, 0, 22, 11, 0.45f), 0.45) && Near(ContactShadow(6, 0, 22, 11, 0.45f), 0.45));  // flat core
  CHECK(Near(ContactShadow(0, 7.15f, 22, 11, 0.45f), 0.225, 1e-3));  // r = 0.65: halfway down the smooth rim
  CHECK(ContactShadow(22, 0, 22, 11, 0.45f) == 0.0f && ContactShadow(0, 11.5f, 22, 11, 0.45f) == 0.0f);
  CHECK(ContactShadow(15, 0, 22, 11, 0.45f) > ContactShadow(15, 5, 22, 11, 0.45f));  // flatter than wide
  // key shadow darkness: a weak key light (0.5, the test lights.txt) is floored at 0.7, a strong one passes
  CHECK(Near(KeyShadowK(0.8f, 0.5f), 0.68) && Near(KeyShadowK(0.8f, 0.9f), 0.72) && Near(KeyShadowK(0.8f, 2.0f), 0.8));
  CHECK(ContactShadow(0, 0, 0, 11, 1.0f) == 0.0f);
}

TEST_CASE("lighting: day / night (engine tint undone, our ambient, lightmap pools)") {
  const DayNight d;
  CHECK(Nightness(0xFFFFFF, d.night_luma) == 0.0f);
  CHECK(Near(Nightness(0x6E6E6E, 110 / 255.0f), 1.0, 1e-4));  // the night tint itself: full night
  CHECK(Near(Nightness(0xB6B6B6, 110 / 255.0f), (1 - 182 / 255.0) / (1 - 110 / 255.0), 1e-4));
  CHECK(Nightness(0x000000, 0.43f) == 1.0f);  // clamped
  const Rgb day{0.86f, 0.86f, 0.86f};
  const Rgb a0 = TimeOfDayAmbient(day, 0.0f, d), a1 = TimeOfDayAmbient(day, 1.0f, d), ah = TimeOfDayAmbient(day, 0.5f, d);
  CHECK(Near(a0.r, 0.86) && Near(a0.b, 0.86));  // day: unchanged
  CHECK(Near(a1.r, 0.86 * 0.45 * 0.66, 1e-4) && Near(a1.b, 0.86 * 0.45 * 1.28, 1e-4));  // moonlight: cool, dark
  CHECK(ah.r > ah.b && Luma(ah) < Luma(a0) && Luma(ah) > Luma(a1));  // dusk: warm, in between
  CHECK(NightLightGain(0, d) == 1.0f && Near(NightLightGain(1, d), 1.5) && Near(NightLightGain(0.5f, d), 1.25));
  {
    // night tint C86464 (r g 0.39, b 0.78): an untinted effect pixel stays as drawn, the ground is undone
    const Rgb t = TintRgb(0xC86464);
    const Rgb w = UndoTintFx({0.7f, 0.7f, 0.75f}, t, 1.0f);  // the hammer: kept as drawn
    CHECK(Near(w.r, 0.7) && Near(w.b, 0.75));
    CHECK(Near(EffectCover({0.005f, 0, 0}), 0.0) && Near(EffectCover({0.2f, 0.1f, 0}), 1.0));
    CHECK(Near(EffectCover({0.065f, 0, 0}), 0.5));
    CHECK(SoftenAt(0.0f) && SoftenAt(0.49f) && !SoftenAt(0.5f) && !SoftenAt(Nightness(0xC86464, 0.43f)));  // the Hive at 1 am
    const Rgb n = UndoTintFx({0.2f, 0.2f, 0.4f}, t, 0.0f);  // no effect: the plain undo
    const Rgb o = UndoTint({0.2f, 0.2f, 0.4f}, t);
    CHECK(Near(n.r, o.r) && Near(n.b, o.b));
    // Deathbolt's dark casting layer (A009NECR, flags 0x40: untinted, normal blend, alpha 0.6 -> mask 0.36):
    // only 40 % of the pixel is the tinted ground behind it, so only that much is undone (r, g x2.55 at C86464)
    const Rgb dark{0.12f, 0.14f, 0.18f};
    const float k = UntintedCover({0, 0, 0}, 0.36f);
    CHECK(Near(k, 0.6, 1e-5));
    const Rgb d = UndoTintFx(dark, t, k);
    CHECK(d.r < 0.2f && Near(d.r, 0.12 + (0.12 / (100 / 255.0) - 0.12) * 0.4, 1e-4));
    CHECK(Near(d.b, 0.18 + (0.18 / (200 / 255.0) - 0.18) * 0.4, 1e-4));
    CHECK(Near(UntintedCover({0.3f, 0.2f, 0.1f}, 0.0f), 1.0));  // an additive glow: by its light
    CHECK(Near(UntintedCover({0.0f, 0.0f, 0.0f}, 0.0f), 0.0));  // the black of an additive BAM: not covered
    CHECK(Near(FxCover({0.05f, 0.04f, 0.03f}, 1.0f), 1.0));   // Ignus' dark body: covered by his alpha
    CHECK(Near(FxCover({0.05f, 0.04f, 0.03f}, 0.0f), EffectCover({0.05f, 0.04f, 0.03f})));
    // A halo's dim end: floor 0.2 lit to 0.3. No effect = the lit floor; 0.02 of glow adds 0.02 to it (no jump to the unlit 0.22)
    CHECK(Near(FaintFx(0.2f, 0.3f, 0.0f), 0.3) && Near(FaintFx(0.22f, 0.33f, 0.02f), 0.32));
    CHECK(Near(FaintFx(0.5f, 0.75f, 0.5f), 0.5) && Near(FaintFx(0.0f, 0.0f, 0.1f), 0.0));
    CHECK(SolidFx({0.1f, 0.1f, 0.1f}, 0.3f) == 0.0f && SolidFx({0.8f, 0, 0}, 0.0f) == 1.0f && SolidFx({0, 0, 0}, 0.95f) == 1.0f);
    CHECK(UntintedCell(0x40) && UntintedCell(0x41) && !UntintedCell(0x300C0) && !UntintedCell(0x10000));
    CHECK(FxMaskKind(0x1, false) == 1 && FxMaskKind(0x8, false) == 2 && FxMaskKind(0x200, false) == 2);
    CHECK(FxMaskKind(0x1, true) == 1 && FxMaskKind(0x20000001, false) == 0);  // softened: still its alpha
  }
  const Rgb u = UndoTint({0.2f, 0.3f, 0.6f}, TintRgb(0x80A0FF));  // tint r 1.0, g 160/255, b 128/255
  CHECK(Near(u.r, 0.2) && Near(u.g, 0.3 / (160 / 255.0), 1e-4) && Near(u.b, 1.0));  // b capped at 1
  CHECK(Near(UndoTint({0.1f, 0.1f, 0.1f}, {0.0f, 0.0f, 0.0f}).r, 0.5));            // tint floor 0.2
  const Rgb pool = LightmapPool({0.9f, 0.6f, 0.3f}, 0.4f, 0.6f);  // luma 0.6555: 0.2555 above the mean
  CHECK(Near(pool.r, 0.9 * 0.6 * 0.2555 / 0.6555, 1e-3) && pool.r > pool.b);
  CHECK(LightmapPool({0.3f, 0.3f, 0.3f}, 0.4f, 0.6f).r == 0.0f);  // darker than the mean: no pool
}

TEST_CASE("lighting: colour effect lights (ops 8, 9, 52, 61, 353)") {
  Rgb c;
  // op 8 solid: param1 0xBBGGRR00 = red 0xFF, green 0x80, blue 0
  CHECK(ColorEffectLight(8, 0x0080FF00u, 0, 0, 0, 1.0f, &c) && Near(c.r, 1.0) && Near(c.g, 128 / 255.0) && c.b == 0.0f);
  CHECK(ColorEffectLight(52, 0xFF000000u, 0, 0, 0, 0.5f, &c) && Near(c.b, 0.5) && c.r == 0.0f);
  CHECK(ColorEffectLight(9, 0x00FF0000u, 0, 0, 375.0, 1.0f, &c) && Near(c.g, 1.0));    // pulse peak (1/4 cycle)
  CHECK(ColorEffectLight(9, 0x00FF0000u, 0, 0, 1125.0, 1.0f, &c) && Near(c.g, 0.1));   // trough
  // op 61 fade: speed 10 (high word of param2) -> 255/10 steps * 66.7 ms = 1700.9 ms
  CHECK(ColorEffectLight(61, 0x0000FF00u, 10u << 16, 850.45, 0, 1.0f, &c) && Near(c.r, 0.5, 1e-3));
  CHECK(!ColorEffectLight(61, 0x0000FF00u, 10u << 16, 1800, 0, 1.0f, &c));             // faded out
  // op 353 tint screen: colour in the low bytes (SPWI406 0x808080), rises and falls over 1.5 s
  CHECK(ColorEffectLight(353, 0x808080u, 5, 750, 0, 1.0f, &c) && Near(c.r, 128 / 255.0) && Near(c.b, 128 / 255.0));
  CHECK(!ColorEffectLight(353, 0x808080u, 5, 1600, 0, 1.0f, &c));
  CHECK(!ColorEffectLight(8, 0, 0, 0, 0, 1.0f, &c));     // black: no light
  {  // equipped weapon glow (MPUNCH, timing 2): small and weak; spell durations light the whole body
    const BuffLightShape w = BuffLightFor(2, 70.0f, 0.3f), b = BuffLightFor(0, 70.0f, 0.3f);
    CHECK(w.radius == 70.0f && w.gain == 0.3f && w.z == 30.0f);
    CHECK(b.radius == 170.0f && b.gain == 1.0f && b.z == 45.0f);
  }
  CHECK(!ColorEffectLight(51, 0x00FF0000u, 0, 0, 0, 1.0f, &c));  // solid tint darkens: no light
}

TEST_CASE("lighting: emissive weight of an effect pixel (brightness x saturation)") {
  CHECK(EmissiveWeight(0, 0, 0) == 0.0f);                  // black: no glow
  CHECK(EmissiveWeight(0.06f, 0.06f, 0.06f) == 0.0f);      // below the ramp (dark edges)
  CHECK(Near(EmissiveWeight(1, 1, 1), 0.55));              // white core: full ramp, no saturation
  CHECK(Near(EmissiveWeight(1, 0, 1), 1.0));               // saturated magenta (Magic Missile) glows most
  CHECK(Near(EmissiveWeight(0.34f, 0.34f, 0.34f), 0.5f * 0.55f, 1e-3));  // mid grey smoke: half ramp
}

TEST_CASE("lighting: glow overrides (vfxglow.tsv)") {
  const auto t = ParseGlowOverrides("# c\nS0??SMK 0 0\nspmagmis 1 0\nbad\n");
  CHECK(t.size() == 2);
  const GlowOverride* a = FindGlowOverride(t, "S012SMK");
  CHECK(a && !a->glow && !a->soften);
  const GlowOverride* b = FindGlowOverride(t, "SPMAGMIS");
  CHECK(b && b->glow && !b->soften);
  CHECK(!FindGlowOverride(t, "A003INTR") && !FindGlowOverride(t, ""));
}

TEST_CASE("lighting: creature shadows on another palette entry (bamshadow.tsv)") {
  const auto t = ParseBamShadows("# c\nCWLKABSB\t250\t2\nCWLKMDRB 255 0\nCWLKTRZB 0 222\nBAD 300 0\nBAD2\n");
  CHECK(t.size() == 3);
  uint32_t pal[256];
  auto fill = [&] { for (uint32_t i = 0; i < 256; ++i) pal[i] = 0xFF000000u + i; pal[1] = 0; };
  fill();
  FixShadowPalette(t.at("CWLKABSB"), pal);  // shadow 250, entry 1 is body
  CHECK(pal[250] == 0 && pal[1] == 0xFF000002u && pal[251] == 0xFF0000FBu);
  fill();
  FixShadowPalette(t.at("CWLKMDRB"), pal);  // both are shadow
  CHECK(pal[255] == 0 && pal[1] == 0);
  fill();
  FixShadowPalette(t.at("CWLKTRZB"), pal);  // no shadow at all
  CHECK(pal[1] == 0xFF0000DEu && pal[222] == 0xFF0000DEu && pal[0] == 0xFF000000u);
}

TEST_CASE("lighting: effect light saturation") {
  const Rgb pale{1.0f, 0.85f, 0.99f};  // SPMAGMIS frame colour
  const Rgb v = Saturate(pale, 1.6f);
  CHECK(Near(Luma(v), Luma(pale), 1e-4));            // same brightness
  // luma 0.9108: r 1.0535, g 0.8135, b 1.0375 (green drops: violet)
  CHECK(Near(v.r, 1.0535, 1e-3) && Near(v.g, 0.8135, 1e-3) && Near(v.b, 1.0375, 1e-3));
  const Rgb g = Saturate({0.5f, 0.5f, 0.5f}, 3.0f);  // grey stays grey
  CHECK(Near(g.r, 0.5) && Near(g.b, 0.5));
  const Rgb same = Saturate(pale, 1.0f);
  CHECK(Near(same.g, 0.85));
}

TEST_CASE("lighting: sprite buffer packing, sprite light, key shadow projection") {
  float lm = 0, d = 0;
  UnpackSpriteG(PackSpriteG(0.6f, 12.25f), &lm, &d);
  CHECK(Near(lm, 9 / 15.0) && Near(d, 12.25));           // 0.6 * 15 = 9 levels
  UnpackSpriteG(PackSpriteG(1.0f, 80.0f), &lm, &d);       // depth capped at 63
  CHECK(Near(lm, 1.0) && Near(d, 63.0));
  UnpackSpriteG(PackSpriteG(0.0f, 0.5f), &lm, &d);
  CHECK(lm == 0.0f && Near(d, 0.5));
  // a self-lit creature (Ignus) flags its G (issue #3): the composite tells "the last creature drawn here is
  // the self-lit one" from "a creature drawn in front covers it" and gates its emissive cover by that
  const float sg = PackSpriteG(0.6f, 12.25f, true);
  CHECK(Near(sg, PackSpriteG(0.6f, 12.25f) + kSelfLitG));
  CHECK(SpriteGSelfLit(sg) && !SpriteGSelfLit(PackSpriteG(0.6f, 12.25f)));
  CHECK(SpriteGSelfLit(kSelfLitG) && !SpriteGSelfLit(1023.0f));  // a plain pack tops out at 15 * 64 + 63
  CHECK(CoverGate(-1.0f) == 1.0f);                                // no creature info: as before the fix
  CHECK(CoverGate(PackSpriteG(0.5f, 10.0f)) == 0.0f);             // a creature drawn in front: cover off
  CHECK(CoverGate(sg) == 1.0f);                                   // the self-lit one in front: cover on
  // the bloom source: his capture (alpha) under another creature drops out; his own pixels, the open floor
  // and effects' captures (no alpha), also over a creature, stay
  CHECK(BloomSourceGate(1.0f, PackSpriteG(0.5f, 10.0f)) == 0.0f);  // hidden behind the front creature
  CHECK(BloomSourceGate(0.5f, PackSpriteG(0.0f, 0.0f)) == 0.0f);    // any coverage of his, any LM/depth
  CHECK(BloomSourceGate(1.0f, sg) == 1.0f);                         // he is the one in front
  CHECK(BloomSourceGate(1.0f, -1.0f) == 1.0f);                      // no creature there
  CHECK(BloomSourceGate(0.0f, PackSpriteG(0.5f, 10.0f)) == 1.0f);   // a spell glow over a creature keeps it
  CHECK(BloomSourceGate(0.0f, -1.0f) == 1.0f);
  // sprite light: no light above ambient = the scene's darkening; a torch adds relative to the LM
  CHECK(Near(SpriteLight(0.66f, 0.66f, 0.5f, 1.0f), 0.66));
  CHECK(Near(SpriteLight(0.96f, 0.66f, 0.5f, 1.0f), 1.26));
  CHECK(Near(SpriteLight(0.96f, 0.66f, 0.1f, 1.0f), 1.66));  // LM floor 0.3: dark nooks do not explode
  CHECK(Near(SpriteLight(0.5f, 0.66f, 0.5f, 1.0f), 0.66));   // occluded floor value: never below ambient
  // key shadow: the sprite as a cut-out facing the light. dir (0.6, 0.8), k 0.85 ->
  // L = (0.51, 0.85*0.8*0.72 = 0.4896) along the light, W = (0.8, -0.6*0.72 = -0.432) across it
  ShadowFrame f = KeyShadowFrame(0.6f, 0.8f, 0.85f);
  CHECK(Near(f.lx, 0.51) && Near(f.ly, 0.4896) && Near(f.wx, 0.8) && Near(f.wy, -0.432));
  float fx = 0, fy = 0, sx = 0, sy = 0, z = 0;
  KeyShadowFloor(100.0f, 500.0f, f, 10.0f, 40.0f, &fx, &fy);  // 10 px right of the anchor, 40 px up
  CHECK(Near(fx, 100 + 8 + 20.4, 1e-3) && Near(fy, 500 - 4.32 + 19.584, 1e-3));
  CHECK(KeyShadowSource(fx, fy, 100.0f, 500.0f, f, 90.0f, &sx, &sy, &z));  // the round trip
  CHECK(Near(z, 40.0, 1e-3) && Near(sx, 110.0, 1e-3) && Near(sy, 460.0, 1e-3));
  KeyShadowFloor(100.0f, 500.0f, f, 0.0f, -5.0f, &fx, &fy);
  CHECK(!KeyShadowSource(fx, fy, 100.0f, 500.0f, f, 90.0f, &sx, &sy, &z));  // below the feet
  KeyShadowFloor(100.0f, 500.0f, f, 0.0f, 130.0f, &fx, &fy);
  CHECK(!KeyShadowSource(fx, fy, 100.0f, 500.0f, f, 90.0f, &sx, &sy, &z));  // past the head
  // AR0400's near-sideways key (0.9485, 0.3168) at 95: the width runs up-right, across the shadow, so a
  // figure 20 px wide stays 20 ground px wide instead of folding onto its own length (the old "line")
  f = KeyShadowFrame(0.9485f, 0.3168f, 0.95f);
  CHECK(Near(f.lx, 0.9011, 1e-3) && Near(f.ly, 0.2167, 1e-3) && Near(f.wx, 0.3168) && Near(f.wy, -0.6829, 1e-3));
  CHECK(Near(f.wx * f.ly - f.wy * f.lx, 0.72 * 0.95, 1e-3));  // det = 0.72 k for every direction
  f = KeyShadowFrame(-1.0f, 0.0f, 1.0f);  // shadow to the left: width up, never mirrored
  CHECK(Near(f.wx, 0.0) && Near(f.wy, -0.72) && Near(f.lx, -1.0));
  f = KeyShadowFrame(0.0f, -1.0f, 1.0f);  // shadow up-screen: width still to the right
  CHECK(Near(f.wx, 1.0) && Near(f.ly, -0.72));
  f = KeyShadowFrame(0.0f, 0.0f, 1.0f);  // no direction: straight down-screen
  CHECK(Near(f.ly, 0.72) && Near(f.wx, 1.0));
  // creature in another's key shadow: light from the left (shadows fall right), k 1 -> L (1, 0), W (0, -0.72).
  // Caster at x 100, feet 500, 90 px tall, frame 80..120. A creature at x 140 (40 px right, same feet):
  // its pixel 10 px up lands at (150, 500) -> 50 px up the caster at its anchor: blocked by (100, 450)
  ShadowFrame kf = KeyShadowFrame(1.0f, 0.0f, 1.0f);
  float ox = 0, oy = 0;
  CHECK(KeyShadowOn(140.0f, 500.0f, 10.0f, 100.0f, 500.0f, 90.0f, 80.0f, 40.0f, kf, &ox, &oy));
  CHECK(Near(ox, 100.0, 1e-3) && Near(oy, 450.0, 1e-3));
  CHECK(!KeyShadowOn(140.0f, 500.0f, 60.0f, 100.0f, 500.0f, 90.0f, 80.0f, 40.0f, kf, &ox, &oy));  // over its head
  CHECK(!KeyShadowOn(60.0f, 500.0f, 10.0f, 100.0f, 500.0f, 90.0f, 80.0f, 40.0f, kf, &ox, &oy));   // the lit side
  CHECK(!KeyShadowOn(100.0f, 500.0f, 10.0f, 100.0f, 500.0f, 90.0f, 80.0f, 40.0f, kf, &ox, &oy));  // itself
  CHECK(!KeyShadowOn(140.0f, 520.0f, 10.0f, 100.0f, 500.0f, 90.0f, 80.0f, 40.0f, kf, &ox, &oy));  // 20 px nearer:
  // its ray lands at (150, 520): across the cut-out u = -20/0.72 = -27.8, x 72.2 is outside the frame 80..120
  // point light: a torch at ground (100, 500), 80 px up, radius 300; a 90 px creature 72 px to its right
  ShadowFrame p;
  CHECK(PointShadowFrame(100.0f, 500.0f, 80.0f, 300.0f, 172.0f, 500.0f, 90.0f, &p));
  CHECK(Near(p.lx, 72.0 / 35.0, 1e-3) && Near(p.ly, 0.0) && Near(p.wx, 0.0) && Near(p.wy, -0.72));  // away: right
  CHECK(PointShadowFrame(100.0f, 500.0f, 200.0f, 300.0f, 100.0f, 514.4f, 90.0f, &p));  // below it: 20 ground px
  CHECK(Near(p.lx, 0.0) && Near(p.ly, 0.72 * 0.15, 1e-3));  // a high light: the shortest shadow (0.15)
  CHECK(PointShadowFrame(100.0f, 500.0f, 20.0f, 300.0f, 250.0f, 500.0f, 90.0f, &p) && Near(p.lx, 3.0));  // low: capped
  CHECK(!PointShadowFrame(100.0f, 500.0f, 80.0f, 300.0f, 103.0f, 500.0f, 90.0f, &p));  // at the light
  CHECK(!PointShadowFrame(100.0f, 500.0f, 80.0f, 300.0f, 400.0f, 500.0f, 90.0f, &p));  // past its radius
  // edge: half a px at the feet, + 0.03 px per px of height (limbs stay apart); 0 = hard
  CHECK(Near(KeyShadowBlur(0.0f, 1.0f), 0.5) && Near(KeyShadowBlur(100.0f, 1.0f), 3.5));
  CHECK(Near(KeyShadowBlur(100.0f, 2.0f), 7.0) && KeyShadowBlur(100.0f, 0.0f) == 0.0f);
  CHECK(Near(KeyShadowBlur(-5.0f, 1.0f), 0.5));
  // darkness: full at the feet, 75 % at the head (was GemRB's half: the far end vanished)
  CHECK(Near(KeyShadowFade(0.0f, 100.0f), 1.0) && Near(KeyShadowFade(50.0f, 100.0f), 0.875));
  CHECK(Near(KeyShadowFade(100.0f, 100.0f), 0.75) && Near(KeyShadowFade(200.0f, 100.0f), 0.75));
}

TEST_CASE("lighting: a shadow starts at both feet") {
  // 30 x 60 frame, centre (15, 50): body, left leg down to y 55 (below the anchor line), right leg to y 45
  std::vector<float> hm(30 * 60, 0.0f);
  auto fill = [&](int x0, int x1, int y0, int y1) {
    for (int y = y0; y <= y1; ++y)
      for (int x = x0; x <= x1; ++x) hm[size_t(y) * 30 + x] = 1.0f;
  };
  fill(5, 25, 2, 30);
  fill(5, 5, 30, 55);
  fill(25, 25, 30, 45);
  GroundLine g;
  CHECK(FindGroundLine(hm, 30, 60, 50, &g));
  CHECK(g.y.size() == 30 && Near(g.y[5], 57.0) && Near(g.y[25], 47.0) && Near(g.y[15], 52.0));  // edge + the ring
  CHECK(Near(g.At(5.5f), 57.0) && Near(g.At(16.0f), 51.75) && Near(g.At(-9.0f), 57.0) && Near(g.At(99.0f), 47.0));
  CHECK(g.touch[5] && g.touch[25] && !g.touch[15]);
  CHECK(g.stand == 1.0f && Near(g.fade, 0.45 * 55, 1e-3));  // 55 px tall
  CHECK(g.feet.size() == 2 && Near(g.feet[0].x, 5.5) && Near(g.feet[0].y, 57.0) && Near(g.feet[1].x, 25.5) &&
        Near(g.feet[1].y, 47.0) && Near(g.feet[0].rx, 3.5) && Near(g.feet[0].ry, 3.0));  // a patch under each
  // both feet map to their own spot for any light; the old cut-out moved them by many px
  const float dirs[4][2] = {{0.9485f, 0.3168f}, {-1.0f, 0.0f}, {0.0f, -1.0f}, {0.6f, 0.8f}};
  for (const auto& d : dirs)
    for (float k : {0.15f, 0.95f, 3.0f}) {
      const ShadowFrame f = KeyShadowFrame(d[0], d[1], k);
      for (int c : {5, 25}) {
        const float u = float(c) + 0.5f - 15.0f, z = 50.0f - g.y[size_t(c)];
        float x = 0, y = 0;
        ShadowPoint(f, u, z, z, g.fade, g.stand, &x, &y);
        CHECK(Near(x, u, 1e-3) && Near(y, -z, 1e-3));
        // from the fade height up it is the plain cut-out
        float px = 0, py = 0;
        ShadowPoint(f, u, z + g.fade, z, g.fade, g.stand, &x, &y);
        KeyShadowFloor(0, 0, f, u, z + g.fade, &px, &py);
        CHECK(Near(x, px, 1e-3) && Near(y, py, 1e-3));
      }
    }
  // hovering (Morte: lowest pixel 40 px over the anchor): the plain cut-out, away from the body
  GroundLine m;
  CHECK(FindGroundLine(hm, 30, 60, 97, &m) && m.stand == 0.0f);
  const ShadowFrame f = KeyShadowFrame(1.0f, 0.0f, 1.0f);
  float x = 0, y = 0;
  ShadowPoint(f, 0.0f, 40.0f, 40.0f, m.fade, m.stand, &x, &y);
  CHECK(Near(x, 40.0) && Near(y, 0.0));
  // a foot lifted past the cap (a quarter of the height, 13.75) counts as that high
  std::vector<float> one(30 * 60, 0.0f);
  for (int yy = 2; yy <= 55; ++yy) one[size_t(yy) * 30 + 5] = 1.0f;
  for (int yy = 2; yy <= 20; ++yy) one[size_t(yy) * 30 + 25] = 1.0f;
  CHECK(FindGroundLine(one, 30, 60, 50, &g) && Near(g.y[25], 57.0 - 13.75, 1e-3) && !g.touch[25]);
  CHECK(!FindGroundLine(std::vector<float>(30 * 60, 0.0f), 30, 60, 50, &g));  // nothing drawn
}

TEST_CASE("lighting: the shadow slides into a falling body") {
  CHECK(FallOf("DDFBNOFB") == FallKind::Die && FallOf("cgupabsb") == FallKind::GetUp);
  CHECK(FallOf("DSTDNOFB") == FallKind::None && FallOf("DFB") == FallKind::None);
  auto box = [](int w, int h, int cx, int cy) {
    PoseFrame f;
    f.w = w, f.h = h, f.cx = cx, f.cy = cy;
    f.heights.assign(size_t(w) * h, 1.0f);
    return f;
  };
  const PoseFrame up = box(10, 40, 5, 40), down = box(40, 10, 5, 10);
  CHECK(Near(PoseOverlap(up, up), 1.0) && Near(PoseOverlap(up, down), 100.0 / 700.0));  // 10 x 10 shared
  CHECK(Near(PoseOverlap(PoseFrame(), PoseFrame()), 1.0));
  // stands for six frames, lies in the last two: a quarter per frame on the way down, never back up
  const std::vector<PoseFrame> die = {up, up, up, up, up, up, down, down};
  const std::vector<float> a = LieCurve(die, FallKind::Die);
  const float want[8] = {0, 0, 0, 0.25f, 0.5f, 0.75f, 1, 1};
  CHECK(a.size() == 8);
  for (size_t i = 0; i < 8; ++i) CHECK(Near(a[i], want[i]));
  const std::vector<float> b = LieCurve({down, down, up, up, up, up, up, up}, FallKind::GetUp);
  for (size_t i = 0; i < 8; ++i) CHECK(Near(b[i], want[7 - i]));
  CHECK(LieCurve({}, FallKind::Die).empty() && LieCurve({down}, FallKind::Die)[0] == 1.0f);
  CHECK(LieCurve({up, down}, FallKind::None)[1] == 0.0f);
  // lying: every point falls on its own spot, kLieHeight px of shadow past it, wherever the light is
  for (const auto& d : {KeyShadowFrame(0.9485f, 0.3168f, 0.95f), KeyShadowFrame(-1.0f, 0.0f, 3.0f)}) {
    float x = 0, y = 0, sx = 0, sy = 0, hx = 0, hy = 0;
    ShadowPoint(d, 30.0f, 12.0f, -5.0f, 12.0f, 1.0f, &x, &y, 1.0f);
    CHECK(Near(x, 30.0 + 6.0 * d.lx, 1e-3) && Near(y, -12.0 + 6.0 * d.ly, 1e-3));
    ShadowPoint(d, 30.0f, 12.0f, -5.0f, 12.0f, 1.0f, &sx, &sy);
    ShadowPoint(d, 30.0f, 12.0f, -5.0f, 12.0f, 1.0f, &hx, &hy, 0.5f);
    CHECK(Near(hx, 0.5 * (x + sx), 1e-3) && Near(hy, 0.5 * (y + sy), 1e-3));
  }
}

TEST_CASE("lighting: the shadow stays on the floor in a leap") {
  CHECK(CanLeap("DAT2ANNB") && CanLeap("chitvgyb"));
  CHECK(!CanLeap("DWLKANNB") && !CanLeap("DRUNANNB") && !CanLeap("DSTDANNB") && !CanLeap("DDFBANNB") && !CanLeap("AT2"));
  auto at = [](int low) {  // a 4 x 20 body whose lowest pixel's bottom edge is `low` px below the anchor
    PoseFrame f;
    f.w = 4, f.h = 20, f.cx = 2, f.cy = 21 - low;
    f.heights.assign(80, 1.0f);
    return f;
  };
  float low = 0;
  CHECK(PoseLow(at(10), &low) && Near(low, 10.0) && !PoseLow(PoseFrame(), &low));
  // DAT2ANNB's side view (cycle 2): the flip, 49 px up at its top
  const int annah[16] = {10, 10, 9, -10, -23, -39, -15, -3, 1, 8, 9, 8, 6, 8, 10, 10};
  std::vector<PoseFrame> side;
  for (int v : annah) side.push_back(at(v));
  const std::vector<float> lift = LeapCurve(side);
  CHECK(lift.size() == 16 && lift[0] == 0 && lift[2] == 0 && lift[12] == 0 && lift[15] == 0);
  CHECK(Near(lift[3], 20) && Near(lift[4], 33) && Near(lift[5], 49) && Near(lift[6], 25) && Near(lift[7], 13));
  for (float v : LeapCurve({at(10), at(0), at(-5), at(10)})) CHECK(v == 0);   // 15 px: a step, no leap
  for (float v : LeapCurve({at(-38), at(-70), at(-38)})) CHECK(v == 0);       // Morte floats
  CHECK(LeapCurve({}).empty());
  // Morte's fall: no slide, his own shadow meets him
  CHECK(FloatsUp({at(-38), at(2)}, FallKind::Die) && FloatsUp({at(2), at(-38)}, FallKind::GetUp));
  CHECK(!FloatsUp({at(2), at(-38)}, FallKind::Die) && !FloatsUp({at(10), at(4)}, FallKind::Die));
  for (float v : LieCurve({at(-38), at(-25), at(2)}, FallKind::Die)) CHECK(v == 0);
  // a foot 20 px up: nothing touches the floor
  const ShadowFrame f = KeyShadowFrame(0.9485f, 0.3168f, 0.95f);
  float x = 0, y = 0, px = 0, py = 0;
  ShadowPoint(f, 7.0f, 10.0f, 10.0f, 30.0f, 0.0f, &x, &y, 0.0f, 20.0f);
  KeyShadowFloor(0.0f, 0.0f, f, 7.0f, 10.0f, &px, &py);
  CHECK(Near(x, px, 1e-3) && Near(y, py, 1e-3));  // the plain cut-out from kLiftFree on
  ShadowPoint(f, 7.0f, -4.0f, -4.0f, 30.0f, 1.0f, &x, &y, 0.0f, 6.0f);  // 6 px up: half way there
  KeyShadowFloor(0.0f, 0.0f, f, 7.0f, -4.0f, &px, &py);
  CHECK(Near(x, 0.5 * (px + 7.0 + 6.0 * f.lx), 1e-3) && Near(y, 0.5 * (py + 10.0 + 6.0 * f.ly), 1e-3));
  // far above the feet the plain cut-out holds, leap or not
  ShadowPoint(f, 7.0f, 60.0f, 10.0f, 30.0f, 1.0f, &x, &y, 0.0f, 20.0f);
  KeyShadowFloor(0.0f, 0.0f, f, 7.0f, 60.0f, &px, &py);
  CHECK(Near(x, px, 1e-3) && Near(y, py, 1e-3));
}

TEST_CASE("lighting: a creature beside a slab has one AO, from the floor it stands on") {
  // The Mortuary slab in AR0202 (texel 4 px): dark floor up to x 200, from there the slab's open top, 40 px up.
  SceneMap ao, height;
  ao.w = height.w = 100;
  ao.h = height.h = 50;
  ao.texel = height.texel = 4;
  ao.data.assign(100 * 50, 51);  // 0.2
  height.data.assign(100 * 50 * 2, 0);
  for (int y = 0; y < 50; ++y)
    for (int x = 50; x < 100; ++x) {
      ao.data[size_t(y) * 100 + x] = 255;
      height.data[(size_t(y) * 100 + x) * 2] = 40;
    }
  CHECK(Near(AoAt(ao, 199, 100), 0.2) && Near(AoAt(ao, 201, 100), 1.0));  // the jump that was the line
  CHECK(Near(AoUnder(ao, height, 100, 100), 0.2));                        // plain floor: the map's own value
  CHECK(AoUnder(ao, height, 196, 100) < 0.23f);                           // beside it: the slab's top hardly counts
  CHECK(Near(AoUnder(ao, height, 300, 100), 1.0));                        // standing on raised ground: that is its floor
  float last = AoUnder(ao, height, 150, 100), step = 0;
  for (float x = 150.5f; x <= 260; x += 0.5f) {  // walking across: no jump
    const float v = AoUnder(ao, height, x, 100);
    step = std::max(step, std::fabs(v - last));
    last = v;
  }
  CHECK(step < 0.1f);
  CHECK(Near(last, 1.0));
  CHECK(AoUnder(SceneMap(), height, 10, 10) == 1.0f);                       // no map: open
  CHECK(Near(AoUnder(ao, SceneMap(), 100, 100), 0.2));                      // no height map: all of it is floor
  CHECK(Near(AoUnder(ao, height, -500, 100), 0.2));                         // off the map: the edge texel
}

TEST_CASE("lighting: sprite AO (ao.bin) darkens only the creature's ambient") {
  SceneMap ao;  // 2x2 texels of 2 px: open, half, enclosed, open
  ao.w = 2;
  ao.h = 2;
  ao.texel = 2;
  ao.data = {255, 128, 0, 255};
  CHECK(Near(AoAt(ao, 0.5f, 0.5f), 1.0) && Near(AoAt(ao, 3.9f, 1.0f), 128 / 255.0));
  CHECK(Near(AoAt(ao, 1.0f, 2.0f), 0.0) && Near(AoAt(ao, -50, 99), 0.0));  // clamped to the edge texels
  CHECK(AoAt(SceneMap(), 10, 10) == 1.0f);                                 // no map: open
  CHECK(Near(SpriteAoFactor(1.0f, 0.6f), 1.0) && Near(SpriteAoFactor(0.0f, 0.6f), 0.4));
  CHECK(Near(SpriteAoFactor(0.5f, 1.0f), 0.5) && Near(SpriteAoFactor(0.0f, 0.0f), 1.0));
  CHECK(Near(SpriteAoFactor(-1.0f, 2.0f), 0.0));  // clamped
  // ambient 0.66 x 0.4, the torch's 0.3 above the ambient untouched (LM 0.5: x2)
  CHECK(Near(SpriteLight(0.66f, 0.66f, 0.5f, 1.0f, 0.4f), 0.264));
  CHECK(Near(SpriteLight(0.96f, 0.66f, 0.5f, 1.0f, 0.4f), 0.864));
}

TEST_CASE("lighting: caster silhouette atlas (own masks, not the crowd's coverage)") {
  int x = 0, y = 0;
  SilSlotOrigin(0, &x, &y);
  CHECK(x == 0 && y == 0);
  SilSlotOrigin(9, &x, &y);
  CHECK(x == 128 && y == 256);
  SilSlotOrigin(kSilMax - 1, &x, &y);
  CHECK(x == 896 && y == 768);  // the atlas is 1024 x 1024
  int tx = 0, ty = 0;
  CHECK(SilTexel(9, 0.0f, 0.0f, 64.0f, 100.0f, &tx, &ty) && tx == 128 && ty == 256);
  CHECK(SilTexel(9, 63.9f, 99.9f, 64.0f, 100.0f, &tx, &ty) && tx == 255 && ty == 511);  // last texel of the slot
  CHECK(!SilTexel(9, 64.0f, 10.0f, 64.0f, 100.0f, &tx, &ty));  // right of the frame: no silhouette
  CHECK(!SilTexel(9, 10.0f, -0.5f, 64.0f, 100.0f, &tx, &ty));  // above it
  // reader and writer agree: every frame pixel's texel samples that same pixel (frames up to the slot size)
  bool same = true;
  for (int fy = 0; fy < 100; ++fy)
    for (int fx = 0; fx < 64; ++fx) {
      SilTexel(9, float(fx) + 0.5f, float(fy) + 0.5f, 64.0f, 100.0f, &tx, &ty);
      int sx = 0, sy = 0;
      SilSource(9, tx, ty, 64.0f, 100.0f, &sx, &sy);
      same = same && sx == fx && sy == fy;
    }
  CHECK(same);
  // a frame larger than the slot (300 px tall) is scaled: its texels sample inside the frame
  int sx = 0, sy = 0;
  SilSource(0, 127, 255, 200.0f, 300.0f, &sx, &sy);
  CHECK(sx == 199 && sy == 299);
}

TEST_CASE("lighting: painted emitters of baked lights glow") {
  BakedLight l;  // AR0105 hanging lantern (GemRB LIGHTING_PLAN 14: emitter 1921,730, ground 1921,768, z 38)
  l.x = 1921;
  l.y = 768;
  l.z = 38;
  l.radius = 100;
  l.kind = Kind::Steady;
  float ex = 0, ey = 0, core = 0;
  CHECK(PaintedEmitter(l, 0.2f, &ex, &ey, &core) && Near(ex, 1921) && Near(ey, 730) && Near(core, 20));
  l.radius = 600;
  CHECK(PaintedEmitter(l, 0.2f, &ex, &ey, &core) && Near(core, 48));  // 8..48
  l.radius = 10;
  CHECK(PaintedEmitter(l, 0.2f, &ex, &ey, &core) && Near(core, 8));
  l.kind = Kind::Pool;  // light-map pools have nothing painted
  CHECK(!PaintedEmitter(l, 0.2f, &ex, &ey, &core));
  CHECK(Near(PaintedGlowWeight(1.0f, 0.8f, 0.4f, 5, 20), 1.0));     // bright flame pixel at the core
  CHECK(PaintedGlowWeight(0.6f, 0.5f, 0.4f, 0, 20) == 0.0f);        // the wall around it: no
  CHECK(Near(PaintedGlowWeight(0.81f, 0.81f, 0.81f, 0, 20), 0.5));  // halfway up the 0.70..0.92 ramp
  CHECK(Near(PaintedGlowWeight(1.0f, 1.0f, 1.0f, 15, 20), 0.5));    // halfway between half core and core
  CHECK(PaintedGlowWeight(1.0f, 1.0f, 1.0f, 20, 20) == 0.0f && PaintedGlowWeight(1, 1, 1, 0, 0) == 0.0f);
}

TEST_CASE("lighting: hand area lights (arealights.tsv)") {
  const auto t = ParseAreaLights("# WED x y z radius r g b strength kind shadow\r\n"
                                 "ar0508 1466 1700 27 180 1.0 0.6 0.3 0.8 fire 1\r\n"
                                 "AR0508 10 20 30 900 2 0.5 -1 0.5 steady 0\n"
                                 "AR0106 1 2 3 4 5 6\nTOOLONGWED 1 2 3 4 1 1 1 1 fire 0\nAR0106 1 2 3 40 1 1 1 1 lamp 0\n");
  CHECK(t.size() == 2);
  std::vector<BakedLight> out(1);
  CHECK(AddAreaLights(t, "Ar0508", &out) == 2 && out.size() == 3);
  CHECK(Near(out[1].x, 1466) && Near(out[1].y, 1700) && Near(out[1].z, 27) && Near(out[1].radius, 180));
  CHECK(out[1].kind == Kind::Fire && out[1].casts_shadow && Near(out[1].strength, 0.8));
  CHECK(Near(out[2].radius, 600) && out[2].r == 1.0f && out[2].b == 0.0f && !out[2].casts_shadow);  // clamps
  CHECK(AddAreaLights(t, "AR0106", &out) == 0 && out.size() == 3);
  // The last field: a lamp that burns only in the dark. Without it a light is the same all day.
  const auto n = ParseAreaLights("AR0400 1 2 3 40 1 1 1 1 fire 1 night\nAR0400 1 2 3 40 1 1 1 1 fire 1\n");
  CHECK(n.size() == 2 && n[0].light.night && !n[1].light.night && !out[1].night);
  CHECK(NightLamp(n[0].light, 0.0f) == 0.0f && Near(NightLamp(n[0].light, 0.4f), 0.4) && NightLamp(n[0].light, 2.0f) == 1.0f);
  CHECK(NightLamp(n[1].light, 0.0f) == 1.0f && NightLamp(n[1].light, 1.0f) == 1.0f);
}

TEST_CASE("lighting: torches and fires of the night (nightlamps.tsv)") {
  const auto t = ParseLampProps("# c\nar0400 torch 100 200 60 1 240 0.9\nAR0400 fire 300 400 20 1.5 9999 2 # bowl\nAR0400 lamp 1 1 1 1 1 1\n"
                                "AR0400 fire 1 1 1 0 100 1\nAR0400 fire 1 1\nAR0500 fire 5 6 7 1 100 1\n");
  CHECK(t.size() == 3);
  std::vector<BakedLight> lights(1);
  const auto a = AddLampProps(t, "ar0400", &lights);
  CHECK(a.size() == 2 && lights.size() == 3);
  CHECK(a[0].post && !a[1].post && a[0].x == 100 && a[0].y == 200 && a[0].z == 60);
  CHECK(lights[1].night && lights[1].kind == Kind::Fire && lights[1].y == 208 && lights[1].z == 76 && lights[1].radius == 240);
  CHECK(lights[2].radius == 600 && lights[2].strength == 1.0f && lights[2].z == 44);
  // the last column brings the light alone forward and up, the flames stay
  const auto up = ParseLampProps("AR0400 fire 300 400 20 1 300 1 60\n");
  CHECK(up.size() == 1 && up[0].z == 20 && up[0].light.z == 96 && up[0].y == 400 && up[0].light.y == 468);
  CHECK(LampFrame(0, 0, 32) == 0 && LampFrame(0, 50, 32) == 1 && LampFrame(1, 0, 32) == 11 && LampFrame(0, 1600, 32) == 0);
  // torch_art: 0 follows the floor, 1 and 2 are fixed.
  CHECK(LampsOriginal(0, false) && !LampsOriginal(0, true));
  CHECK(LampsOriginal(1, true) && LampsOriginal(1, false) && !LampsOriginal(2, true) && !LampsOriginal(2, false));
}

#include <fstream>
#include <sstream>
TEST_CASE("lighting: Nordom's bolts are solid (shipped vfxglow.tsv: no glow, no soften)") {
  std::ifstream f(PSTF_SOURCE_DIR "/data/vfxglow.tsv", std::ios::binary);
  CHECK(f.good());
  std::stringstream ss;
  ss << f.rdbuf();
  const auto t = pstf::lighting::ParseGlowOverrides(ss.str());
  const pstf::lighting::GlowOverride* o = pstf::lighting::FindGlowOverride(t, "NDMAROE");
  CHECK(o && !o->glow && !o->soften);
  // the solid-object audit: steel, rubble, bone, blood, gore and machinery never glow or soften
  for (const char* bam : {"T_FDARTS", "T_FBLD02", "T_GSPIKE", "T_CEIL", "K001SKMB",
                          "S077SPT2", "S030SWAT", "S030SWEN", "S030SWEX", "S030SWFM", "S030SWGR", "S030SWPR", "GEARS1", "GEARS2", "GDMBODY", "AR1501_K", "AR1501_N", "LOCATER"}) {
    const pstf::lighting::GlowOverride* s = pstf::lighting::FindGlowOverride(t, bam);
    CHECK_MSG(s && !s->glow && !s->soften, bam);
  }
  // left glowing on purpose: Sensory Touch, Vampiric Touch, real effects
  for (const char* bam : {"S004SIPH", "S039VPRP", "S039VRUP", "SPMAGMIS", "AR1501"})
    CHECK_MSG(pstf::lighting::FindGlowOverride(t, bam) == nullptr, bam);
}

TEST_CASE("lighting: layer view modes have names (PSTF_LightDebug 9..11)") {
  CHECK(std::string(DebugName(DebugMode::Height)) == "height");
  CHECK(std::string(DebugName(DebugMode::Normals)) == "normals");
  CHECK(std::string(DebugName(DebugMode::Ao)) == "ao");
  CHECK(kDebugModeMax == 12);
  CHECK(std::string(DebugName(static_cast<DebugMode>(kDebugModeMax))) != "?");
}

TEST_CASE("lighting: a spell's dark tint takes our drawings out with the scene (TintShown)") {
  CHECK(TintShown(0xC86464, 0xC86464, 0xFFFFFF, 0) == 1.0f);  // night, no spell
  CHECK(TintShown(0x000000, 0xC86464, 0xFFFFFF, 0) == 0.0f);  // Deathbolt's sky
  CHECK(TintShown(0x646464, 0xC86464, 0xFFFFFF, 0) == 0.5f);  // on the way there
  CHECK(TintShown(0x0064FF, 0xC86464, 0xFFFFFF, 0) == 1.0f);  // Infernal Orb: coloured, not dark
  CHECK(TintShown(0x000000, 0x000000, 0xFFFFFF, 0) == 1.0f);  // a black area is its own business
}

TEST_CASE("lighting: the wipe sweeps eased (WipeAt)") {
  CHECK(WipeAt(1.0f, 0.0f, 0, 1000) == 1.0f);
  CHECK(std::fabs(WipeAt(1.0f, 0.0f, 500, 1000) - 0.5f) < 1e-6f);
  CHECK(std::fabs(WipeAt(0.0f, 1.0f, 250, 1000) - 0.15625f) < 1e-6f);  // 3t^2 - 2t^3 at t = 1/4
  CHECK(WipeAt(0.0f, 1.0f, 1000, 1000) == 1.0f);
  CHECK(WipeAt(0.0f, 0.7f, 5000, 1000) == 0.7f);
  CHECK(WipeAt(0.2f, 0.7f, 10, 0) == 0.7f);
}

TEST_CASE("lighting: on by default, off without the assets download (StartDecision)") {
  CHECK(StartDecision(false, 0) == Start::OffIni);
  CHECK(StartDecision(false, 123) == Start::OffIni);
  CHECK(StartDecision(true, 0) == Start::OffNoAssets);
  CHECK(StartDecision(true, 1) == Start::On);
  CHECK(StartDecision(true, 123) == Start::On);  // the lighting download 2026-11-30: 123 areas
}

TEST_CASE("lighting: animation light table (ParseAnimLights / FindAnimLight / AnimLightAt)") {
  const std::vector<lighting::AnimLightRow> t = lighting::ParseAnimLights(
      "# comment\r\n"
      "AR0202F1 light 1.0 0.74 0.40 170 40 fire 0.95 -0.6 -12.9\r\n"
      "gears1 none # gears\n"
      "BADKIND1 light 1 1 1 100 0 lava 1 0 0\n"
      "SHORT1 light 1 1 1 100\n"
      "TOOLONGNAME none\n"
      "HUGE1 light 2 -1 0.5 9000 -5 magic 3 0 0\n");
  CHECK(t.size() == 3);
  const lighting::AnimLightRow* torch = lighting::FindAnimLight(t, "ar0202f1");
  CHECK(torch && torch->lit && torch->light.kind == lighting::Kind::Fire && torch->light.casts_shadow);
  CHECK(std::fabs(torch->light.r - 1.0f) < 1e-6f && std::fabs(torch->light.b - 0.40f) < 1e-6f);
  CHECK(torch->light.radius == 170 && torch->light.z == 40);
  const lighting::AnimLightRow* gears = lighting::FindAnimLight(t, "GEARS1");
  CHECK(gears && !gears->lit);
  CHECK(lighting::FindAnimLight(t, "BADKIND1") == nullptr);
  CHECK(lighting::FindAnimLight(t, "") == nullptr);
  const lighting::AnimLightRow* huge = lighting::FindAnimLight(t, "HUGE1");
  CHECK(huge && huge->light.r == 1 && huge->light.g == 0 && huge->light.radius == 600 && huge->light.z == 0 &&
        huge->light.strength == 2);
  // glow at (x + dx, y + dy), so its ground point is z px further down
  const lighting::BakedLight l = lighting::AnimLightAt(*torch, 1000, 500);
  CHECK(std::fabs(l.x - 999.4f) < 1e-3f && std::fabs(l.y - (500 - 12.9f + 40)) < 1e-3f);
  CHECK(std::fabs((l.y - l.z) - (500 - 12.9f)) < 1e-3f);
}

TEST_CASE("lighting: SeatOnSurface keeps the glow where it is drawn, in front of the wall") {
  BakedLight l;
  l.x = 1002; l.y = 2264; l.z = 40;  // AR0202's torch: the vat surface at its glow (1002, 2224) is 58 px up
  CHECK(Near(SeatOnSurface(&l, 58, 12), 30) && Near(l.z, 70) && Near(l.y, 2294) && Near(l.y - l.z, 2224));
  CHECK(SeatOnSurface(&l, 10, 12) == 0.0f && Near(l.z, 70));  // high enough already: unchanged
}

TEST_CASE("lighting: StaticShown = CGameStatic::Render's tests (slow machine, enabled, ready, hour bit)") {
  const uint32_t all = 0xFFFFFFu;
  CHECK(lighting::StaticShown(1, all, true, false, 0));
  CHECK(!lighting::StaticShown(0, all, true, false, 0));        // not enabled
  CHECK(!lighting::StaticShown(1, all, false, false, 0));       // resource not ready
  CHECK(!lighting::StaticShown(1, all, true, true, 0));         // slow machine hides it
  CHECK(lighting::StaticShown(0x1001, all, true, true, 0));     // unless "show in combat"
  // schedule bit 0 = hour 1 after the barrel shift; bit 23 = hour 0
  CHECK(!lighting::StaticShown(1, 1u, true, false, 0));
  CHECK(lighting::StaticShown(1, 1u, true, false, 4500));       // (4500 + 2250) / 4500 = hour 1
  CHECK(lighting::StaticShown(1, 1u << 23, true, false, 0));
  CHECK(!lighting::StaticShown(1, 1u << 23, true, false, 4500));
  CHECK(lighting::StaticShown(1, 1u << 23, true, false, 108000 - 2250));  // a whole day on: hour 0 again
  CHECK(!lighting::StaticShown(1, 1u << 23, true, false, 2250));          // half an hour in = hour 1
}

TEST_CASE("lighting: DropPoolsNear removes only pool lights within reach") {
  std::vector<lighting::BakedLight> v(3);
  v[0].kind = lighting::Kind::Pool; v[0].x = 100; v[0].y = 100;
  v[1].kind = lighting::Kind::Fire; v[1].x = 100; v[1].y = 100;
  v[2].kind = lighting::Kind::Pool; v[2].x = 300; v[2].y = 100;
  std::vector<lighting::BakedLight> near(1);
  near[0].x = 150; near[0].y = 100;
  CHECK(lighting::DropPoolsNear(&v, near, 80) == 1);
  CHECK(v.size() == 2 && v[0].kind == lighting::Kind::Fire && v[1].x == 300);
  CHECK(lighting::DropPoolsNear(&v, {}, 80) == 0);
}

// Issue #3: the GLSL in lighting_module.cpp writes and reads the self-lit flag as literals (the shaders are
// strings); they must stay kSelfLitG and kSelfLitG - 0.5, or the composite stops telling Ignus's own
// pixels from a creature drawn in front of him.
TEST_CASE("lighting: the shaders' self-lit flag literals match kSelfLitG") {
  std::ifstream f(PSTF_SOURCE_DIR "/src/modules/lighting/lighting_module.cpp", std::ios::binary);
  std::stringstream ss;
  ss << f.rdbuf();
  const std::string s = ss.str();
  CHECK(kSelfLitG == 2048.0f);
  CHECK(s.find("g + u_self * 2048.0") != std::string::npos);            // the info shader writes it
  CHECK(s.find("si.g >= 2047.5 ? 1.0 : 0.0") != std::string::npos);      // the composite's cover gate
  CHECK(s.find("si.g >= 0.0 && si.g < 2047.5") != std::string::npos);    // the sprite path skips it
  CHECK(s.find("ecs.a > 0.002 && sg >= 0.0 && sg < 2047.5 ? 0.0 : 1.0") != std::string::npos);  // the bloom gate
  CHECK(s.find("gl.Uniform1i(g_pu.info, 6)") != std::string::npos);      // ... reads this frame's info buffer
  CHECK(s.find("GetIntegerv(0x8CA9") == std::string::npos);              // 0x8CA9 is a bind target, not a query
}

TEST_CASE("lighting: an area we have nothing for keeps its painted brightness") {
  AreaScene s;
  CHECK(Ambient(0x01, 1.0f, &s, true).g < 0.9f);
  s.known = false;
  for (int type : {0x01, 0x20, 0x00}) {
    const Rgb a = Ambient(uint16_t(type), 1.0f, &s, true);
    CHECK(a.r == 1 && a.g == 1 && a.b == 1);
  }
}

// UI marks: the selection and hover circles (CGameSprite::RenderMarkers) and our movement line and target rings are drawn into
// the world before the composite, which lit them with the floor (a creature's shadow, the night and the fog over its own
// circle). The composite now puts back what each mark draw changed, as drawn, where nothing has been drawn over it since.
TEST_CASE("lighting: what a mark draw makes its own") {
  const float floor[3] = {0.20f, 0.18f, 0.16f};
  const float green[3] = {0.10f, 0.85f, 0.10f};  // a selection circle's line
  const float same[3] = {0.20f, 0.18f, 0.16f};
  const float dither[3] = {0.20f + 1.0f / 255.0f, 0.18f, 0.16f};  // under 2 of 255: not the mark's
  const float halo[3] = {0.20f + 12.0f / 255.0f, 0.18f, 0.16f};   // a faint edge: part of it
  CHECK(MarkWeight(floor, green) == 1.0f);
  CHECK(MarkWeight(floor, same) == 0.0f);
  CHECK(MarkWeight(floor, dither) == 0.0f);
  const float h = MarkWeight(floor, halo);
  CHECK(h > 0.2f && h < 0.8f);
  const float darker[3] = {0.20f - 30.0f / 255.0f, 0.18f, 0.16f};  // a change down counts as much as one up
  CHECK(MarkWeight(floor, darker) == 1.0f);
}

TEST_CASE("lighting: a mark shows until something is drawn over it") {
  const float mark[3] = {0.10f, 0.85f, 0.10f};
  const float scene_same[3] = {0.10f, 0.85f + 1.0f / 255.0f, 0.10f};  // 8 bit buffers: within 1.5 of 255
  const float creature[3] = {0.45f, 0.30f, 0.22f};                     // a creature's foot drawn over the circle later
  CHECK(MarkShows(scene_same, mark));
  CHECK(!MarkShows(creature, mark));
  const float near[3] = {0.10f, 0.85f + 2.0f / 255.0f, 0.10f};
  CHECK(!MarkShows(near, mark));
}

TEST_CASE("lighting: the window px a creature's marks can change") {
  // 2560x1440 window, the world drawn zoomed 2.15x in the back buffer (VISUALS_PLAN 6: uST = 2/1190, -2/669, -1, 1), view at 1000,2000
  const float st[4] = {2.0f / 1190.0f, -2.0f / 669.0f, -1.0f, 1.0f};
  const ViewMap vm = MakeViewMap(2560, 1440, st, 1000.0f, 2000.0f);
  PxRect r;
  // feet in the middle of the view: about 2 x 112 x 2.15 px wide, 210 x 2.15 high, round the feet's window point
  const float fx = 1000.0f + 595.0f, fy = 2000.0f + 334.5f;
  CHECK(MarkRect(vm, 0, 0, 2560, 1440, 2560, 1440, fx - kMarkHalfW, fy - kMarkUp, fx + kMarkHalfW, fy + kMarkDown, &r));
  CHECK(std::abs(r.w - int(2 * kMarkHalfW * 2560.0f / 1190.0f) - 4) <= 2);
  CHECK(std::abs(r.h - int((kMarkUp + kMarkDown) * 1440.0f / 669.0f) - 4) <= 2);
  float px, py;
  ToPhys(vm, fx, fy, &px, &py);
  CHECK(px > r.x && px < r.x + r.w && py > r.y && py < r.y + r.h);
  // GL y is up: the circle's top (smaller area y) is higher in the window than its bottom
  CHECK(std::abs(py - (r.y + r.h - 2 - kMarkUp * 1440.0f / 669.0f)) < 3.0f);
  // half outside the left edge: cut at 0
  CHECK(MarkRect(vm, 0, 0, 2560, 1440, 2560, 1440, 1000.0f - 50.0f, fy - 50.0f, 1000.0f + 50.0f, fy + 50.0f, &r));
  CHECK(r.x == 0);
  CHECK(std::abs(r.w - int(52 * 2560.0f / 1190.0f)) <= 3);
  // all outside: nothing
  CHECK(!MarkRect(vm, 0, 0, 2560, 1440, 2560, 1440, 500.0f, 500.0f, 600.0f, 600.0f, &r));
  // a viewport not at the window's corner (the scaled pass in an FBO): the rect follows it and stays inside it
  CHECK(MarkRect(vm, 100, 50, 2560, 1440, 2660, 1490, fx - 10.0f, fy - 10.0f, fx + 10.0f, fy + 10.0f, &r));
  CHECK(std::abs(r.x - (100 + int(px) - int(10 * 2560.0f / 1190.0f) - 2)) <= 2);
  CHECK(r.y >= 50);
  CHECK(MarkViewRect(100, 50, 2560, 1440, 2660, 1490, &r));
  CHECK(r.x == 100 && r.y == 50 && r.w == 2560 && r.h == 1440);
  CHECK(!MarkViewRect(0, 0, 0, 100, 100, 100, &r));
}

// The shaders are strings: they must test what MarkWeight and MarkShows test, and the composite must put the marks back and
// the circles' draw ask for them, or the selection circles are lit with the floor again.
TEST_CASE("lighting: the mark shaders and hooks match the logic") {
  const auto read = [](const char* rel) {
    std::ifstream f(std::string(PSTF_SOURCE_DIR) + rel, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    std::string t = ss.str();
    t.erase(std::remove(t.begin(), t.end(), '\r'), t.end());  // a Windows checkout has CRLF lines
    return t;
  };
  const std::string m = read("/src/modules/lighting/lighting_module.cpp");
  CHECK(kMarkLo == 2.0f / 255.0f && kMarkHi == 24.0f / 255.0f && kMarkSame == 1.5f / 255.0f);
  CHECK(m.find("smoothstep(2.0 / 255.0, 24.0 / 255.0, max(d3.r, max(d3.g, d3.b)))") != std::string::npos);
  CHECK(m.find("any(greaterThan(abs(c.rgb - k.rgb), vec3(1.5 / 255.0)))") != std::string::npos);
  CHECK(m.find("MarkShow(vx, vy, vw, vh);") != std::string::npos);  // the composite puts them back
  // the rain's wet floor comes later and leaves them alone
  CHECK(m.find("r.mark_tex = g_mk_on && g_mk_used ? g_mk_tex : 0;") != std::string::npos);
  CHECK(read("/src/modules/atmosphere/rain_glsl.h").find("u_weather.w * (1.0 - markAt(p, c.rgb))") != std::string::npos);
  CHECK(m.find("engine::SetUiMarkCallbacks(&MarkBegin, &MarkEnd);") != std::string::npos);
  CHECK(m.find("engine::InstallMarkerHook()") != std::string::npos);
  const size_t done = m.find("g_comp_done = true;"), pump = m.find("PumpDepthPreload();\n  if (!g_run");
  CHECK(done != std::string::npos && pump != std::string::npos && done < pump);  // marks after the composite are not lit
  const std::string f = read("/src/engine/frame.cpp");  // CGameSprite::RenderMarkers asks for its marks
  const size_t mr = f.find("void __fastcall MarkerRender(");
  CHECK(mr != std::string::npos);
  if (mr == std::string::npos) return;
  const size_t begin = f.find("UiMarkBegin(r)", mr), call = f.find("g_marker_render)(self, vid)", mr), end = f.find("UiMarkEnd()", mr);
  CHECK(begin != std::string::npos && call != std::string::npos && end != std::string::npos && begin < call && call < end);
  CHECK(read("/src/modules/tbc/tbc_module.cpp").find("engine::UiMarkBegin(nullptr);\n  DrawPathFloorLine();") != std::string::npos);
  CHECK(read("/src/modules/spellarea/foot_rings.h").find("engine::UiMarkBegin(nullptr);\n  engine::DrawPathMarks(") !=
        std::string::npos);
}
