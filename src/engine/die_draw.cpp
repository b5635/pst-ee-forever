// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/die_draw.h"

#include "platform/platform.h"

#include <cmath>
#include <cstdio>
#include <vector>

#include "core/bg_loads.h"
#include "core/inflate.h"
#include "core/log.h"
#include "core/perf.h"
#include "engine/gl_world.h"
#include "engine/render.h"

namespace pstf::engine {
namespace {

using namespace rolls::die3d;

constexpr unsigned kTriangles = 0x0004, kBlend = 0x0BE2, kVertexShader = 0x8B31, kFragmentShader = 0x8B30,
                   kCompileStatus = 0x8B81, kLinkStatus = 0x8B82, kSrcAlpha = 0x0302, kOneMinusSrcAlpha = 0x0303,
                   kFuncAdd = 0x8006, kScissor = 0x0C11, kDepth = 0x0B71, kCull = 0x0B44, kStencil = 0x0B90,
                   kAlphaTest = 0x0BC0, kTexture2D = 0x0DE1, kTexture0 = 0x84C0, kRgba = 0x1908,
                   kUnsignedByte = 0x1401, kMinFilter = 0x2801, kMagFilter = 0x2800, kLinear = 0x2601,
                   kLinearMipLinear = 0x2703, kWrapS = 0x2802, kWrapT = 0x2803, kClampToEdge = 0x812F,
                   kUnpackAlignment = 0x0CF5, kUnpackRowLength = 0x0CF2;

Gl g_gl = {};
void(__stdcall* g_gen_mipmap)(unsigned) = nullptr;
bool g_tried = false, g_ready = false;
unsigned g_prog = 0, g_tex = 0;
int u_tex = -1, u_e0 = -1, u_e1 = -1, u_e2 = -1, u_e3 = -1, u_face = -1, u_w = -1, u_target = -1, u_ink0 = -1,
    u_ink1 = -1, u_line = -1, u_alpha = -1, u_centre = -1, u_rad = -1, u_cellr = -1, u_mat = -1, u_acc = -1,
    u_linemix = -1, u_shadow = -1, u_speck = -1;
int g_atlas_w = 0, g_atlas_h = 0;
std::wstring g_atlas_path;
constexpr const char* kAtlasKey = "atlas";
int g_drawn = 0, g_failed = 0;
bool g_probe_armed = false, g_probe_done = false;
uint8_t g_probe_rgb[3] = {};
std::string g_why = "not drawn yet";

// Vertices in viewport px (y down); every edge is a signed distance in window px (gl_FragCoord), > 0 inside.
const char* kVs = R"(#version 130
uniform vec2 u_target;
out vec2 v_uv;
void main() {
  gl_Position = vec4(gl_Vertex.x / u_target.x * 2.0 - 1.0, 1.0 - gl_Vertex.y / u_target.y * 2.0, 0.0, 1.0);
  v_uv = gl_MultiTexCoord0.xy;
}
)";
const char* kFs = R"(#version 130
uniform sampler2D u_tex;
uniform vec3 u_e0, u_e1, u_e2, u_e3;  // edge lines: dot(n, p) + c, n unit and inward (a triangle's u_e3 is far away)
uniform vec4 u_face;            // lit face colour, number shade
uniform float u_w;              // edge line half width, px
uniform vec3 u_ink0, u_ink1;    // number outline, number fill
uniform vec3 u_line;            // edge line colour
uniform float u_alpha;          // whole die (fading out)
uniform vec2 u_centre;          // die centre, window px (gl_FragCoord space)
uniform float u_rad;            // die radius, window px
uniform vec4 u_cellr;           // the number's atlas cell (u0, v0, u1, v1): no text outside it
uniform int u_mat;              // 0 bone, 1 ink veins, 2 ember swirl, 3 brushed metal, 4 gem, 5 smoke swirl (all still)
uniform vec3 u_acc;             // the material's second colour
uniform float u_shadow;         // 1: the die's silhouette, flat black (its dark rim); 2: a soft round shadow round
                                // u_centre (u_rad wide)
uniform float u_speck;          // glitter: share of light flecks in the resin (0 none)
uniform float u_lineMix;        // how much of the edge line colour an edge takes (1 = the attack die's solid line)
in vec2 v_uv;
// Material: value noise in face-local coordinates (distances to two edges: the grain turns with the face, never
// swims), a bevel that darkens towards each edge (rounded, worn edges), a round light falloff over the whole die
// and a fine speckle. Only the face colour gets it: numbers and edge lines stay crisp.
float hash(vec2 q) { return fract(sin(dot(q, vec2(12.9898, 78.233))) * 43758.5453); }
float vnoise(vec2 q) {
  vec2 i = floor(q), f = fract(q);
  f = f * f * (3.0 - 2.0 * f);
  return mix(mix(hash(i), hash(i + vec2(1, 0)), f.x), mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), f.x), f.y);
}
void main() {
  vec2 p = gl_FragCoord.xy;
  float d0 = dot(u_e0.xy, p) + u_e0.z, d1 = dot(u_e1.xy, p) + u_e1.z, d2 = dot(u_e2.xy, p) + u_e2.z,
        d3 = dot(u_e3.xy, p) + u_e3.z;
  float edge = min(min(d0, d1), min(d2, d3));
  float inside = clamp(0.5 + edge, 0.0, 1.0);
  if (u_shadow > 0.5 && u_shadow < 1.5) {
    gl_FragColor = vec4(0.0, 0.0, 0.0, inside * u_alpha);
    return;
  }
  if (u_shadow > 1.5) {
    vec2 q = (p - u_centre) / vec2(u_rad, u_rad * 0.78);
    gl_FragColor = vec4(0.0, 0.0, 0.0, (1.0 - smoothstep(0.35, 1.0, length(q))) * u_alpha);
    return;
  }
  // each face paints its own half of an edge line, inside itself: nothing outside the die's outline
  float line = max(max(clamp(u_w + 0.5 - d0, 0.0, 1.0), clamp(u_w + 0.5 - d1, 0.0, 1.0)),
                   max(clamp(u_w + 0.5 - d2, 0.0, 1.0), clamp(u_w + 0.5 - d3, 0.0, 1.0)));
  vec2 t = texture(u_tex, v_uv).rg;
  vec2 inc = step(u_cellr.xy, v_uv) * step(v_uv, u_cellr.zw);
  t *= inc.x * inc.y;
  vec3 txt = mix(u_ink0, u_ink1, t.r);
  float ta = t.r + t.g * (1.0 - t.r);
  float s = 60.0 / max(u_rad, 1.0);  // texture scale: the same look at any die size
  vec2 fq = vec2(d0, d1) * s;
  float grain = vnoise(fq * 0.09) * 0.6 + vnoise(fq * 0.23 + 7.0) * 0.4;   // mottled bone
  float speck = hash(floor(fq * 0.9));                                    // fine speckle
  float bevel = mix(0.70, 1.0, smoothstep(0.0, u_rad * 0.16, edge));      // darker towards the edges
  vec2 rc = (p - u_centre) / max(u_rad, 1.0);
  float lit = 1.10 - 0.28 * dot(rc, rc) + 0.10 * dot(rc, normalize(vec2(-0.45, 0.6)));  // lit from the upper left
  vec3 base = u_face.rgb * bevel * lit;
  vec3 face = base * (0.86 + 0.24 * grain) * (0.96 + 0.08 * speck);
  if (u_mat == 1) {
    // ink running through skin: thin dark ridges of a slow noise
    float n = vnoise(fq * 0.045) * 0.65 + vnoise(fq * 0.11 + 3.0) * 0.35;
    float vein = 1.0 - smoothstep(0.0, 0.05, abs(n - 0.5));
    face = mix(base * (0.92 + 0.16 * grain), u_acc * lit, vein * 0.85);
  } else if (u_mat == 2) {
    // ember swirl: deep red with bands of orange and a little yellow, like fire caught in glass
    float n = vnoise(fq * 0.035) * 0.6 + vnoise(fq * 0.09 + 11.0) * 0.4;
    float band = 0.5 + 0.5 * sin(n * 14.0 + fq.x * 0.05);
    vec3 c = mix(base * 0.75, u_face.rgb * 1.25, smoothstep(0.35, 0.8, band));
    face = mix(c, u_acc * lit, smoothstep(0.82, 0.98, band) * 0.8);
  } else if (u_mat == 3) {
    // brushed metal: fine streaks along one edge, a few cut lines in the second colour
    float streak = vnoise(vec2(fq.x * 0.9, fq.y * 0.025)) * 0.6 + vnoise(vec2(fq.x * 2.3, fq.y * 0.05)) * 0.4;
    face = base * (0.80 + 0.32 * streak);
    float cut = 1.0 - smoothstep(0.0, 0.05, abs(fract(fq.y * 0.035 + vnoise(fq * 0.015) * 0.6) - 0.5));
    face = mix(face, u_acc, cut * 0.45);
  } else if (u_mat == 4) {
    // gem: a deeper core towards the lower right, clouded, a few still flecks of light
    face = base * (0.72 + 0.42 * smoothstep(-1.0, 1.0, rc.x - rc.y)) * (0.90 + 0.16 * grain);
    float fleck = step(0.975, hash(floor(fq * 0.3)));
    face = mix(face, u_acc, fleck * 0.55);
  } else if (u_mat == 5) {
    // smoke swirls through it
    float n = vnoise(fq * 0.04) * 0.6 + vnoise(fq * 0.085 + 4.0) * 0.4;
    face = mix(base * (0.90 + 0.20 * grain), u_acc * lit, smoothstep(0.45, 0.75, n) * 0.8);
  }
  if (u_speck > 0.0) {  // glitter: small light flecks caught in the resin, brighter on the lit faces
    float h = hash(floor(fq * 0.42));
    float fl = step(1.0 - 0.06 * u_speck, h) * (0.55 + 0.45 * hash(floor(fq * 0.42) + 3.1));
    face = mix(face, mix(u_acc, vec3(1.0), 0.6) * lit, fl * min(1.0, 0.5 + u_speck));
  }
  vec3 col = mix(face, txt, ta * u_face.a * inside);
  col = mix(col, u_line, line * u_lineMix);
  gl_FragColor = vec4(col, inside * u_alpha);
}
)";

unsigned Compile(unsigned type, const char* src) {
  const unsigned s = g_gl.CreateShader(type);
  g_gl.ShaderSource(s, 1, &src, nullptr);
  g_gl.CompileShader(s);
  int ok = 0;
  g_gl.GetShaderiv(s, kCompileStatus, &ok);
  if (!ok) {
    char buf[1024] = {};
    g_gl.GetShaderInfoLog(s, sizeof buf - 1, nullptr, buf);
    Log("die3d: shader failed: %s", buf);
    g_gl.DeleteShader(s);
    return 0;
  }
  return s;
}

// The atlas is read and unpacked on a thread (10 ms: the first attack roll of a fight stood still for it).
BackgroundLoads& AtlasLoad() {
  static BackgroundLoads* b = new BackgroundLoads(size_t(16) << 20);  // never destroyed: its thread lives as long as the game
  return *b;
}

// Any thread. aux = width << 32 | height; *why = what is wrong with the file.
bool ReadAtlas(const std::wstring& path, std::vector<uint8_t>* rgba, uint64_t* aux, const char** why) {
  FILE* f = plat::OpenRead(path);
  if (!f) {
    *why = "atlas missing";
    return false;
  }
  std::vector<uint8_t> in;
  uint8_t buf[65536];
  size_t n;
  while ((n = fread(buf, 1, sizeof buf, f)) > 0) in.insert(in.end(), buf, buf + n);
  fclose(f);
  if (in.size() < 12 || in[0] != 'P' || in[1] != 'F' || in[2] != 'D' || in[3] != 'N') {
    *why = "atlas header";
    return false;
  }
  auto u16 = [&](int o) { return int(in[o] | (in[o + 1] << 8)); };
  const int w = u16(4), h = u16(6);
  if (u16(8) != kCell || u16(10) != kCols || w != kCell * kCols || h != kCell * kRows) {
    *why = "atlas layout differs from die3d.h";
    return false;
  }
  std::vector<uint8_t> plain;
  const size_t want = size_t(w) * h * 2;
  if (!ZlibInflate(in.data() + 12, in.size() - 12, &plain, want) || plain.size() != want) {
    *why = "atlas data";
    return false;
  }
  rgba->resize(want * 2);
  for (size_t i = 0; i < want / 2; ++i) {
    (*rgba)[i * 4] = plain[i * 2];
    (*rgba)[i * 4 + 1] = plain[i * 2 + 1];
    (*rgba)[i * 4 + 2] = 0;
    (*rgba)[i * 4 + 3] = 255;
  }
  *aux = uint64_t(w) << 32 | uint64_t(h);
  return true;
}

bool LoadAtlas(std::vector<uint8_t>* rgba) {
  uint64_t size = 0;
  const char* why = "";
  if (!AtlasLoad().Take(kAtlasKey, rgba, &size) && !ReadAtlas(g_atlas_path, rgba, &size, &why)) {
    g_why = why;
    return false;
  }
  g_atlas_w = int(size >> 32), g_atlas_h = int(size & 0xFFFFFFFF);
  return true;
}

bool SetUp() {
  if (g_ready) return true;
  if (g_tried) return false;
  g_tried = true;
  if (!GlWorldAvailable()) {
    g_why = "GL symbols differ";
    return false;
  }
  const std::string err = LoadGl(&g_gl);
  if (!err.empty()) {
    g_why = "GL " + err;
    return false;
  }
  if (!EngineProgram(0)) {
    g_why = "engine runs without shaders";
    return false;
  }
  g_gen_mipmap = reinterpret_cast<void(__stdcall*)(unsigned)>(plat::GlProc("glGenerateMipmap"));
  std::vector<uint8_t> rgba;
  if (!LoadAtlas(&rgba)) return false;
  const unsigned v = Compile(kVertexShader, kVs), f = Compile(kFragmentShader, kFs);
  if (!v || !f) {
    g_why = "shader compile";
    return false;
  }
  const unsigned p = g_gl.CreateProgram();
  g_gl.AttachShader(p, v);
  g_gl.AttachShader(p, f);
  g_gl.LinkProgram(p);
  g_gl.DeleteShader(v);
  g_gl.DeleteShader(f);
  int ok = 0;
  g_gl.GetProgramiv(p, kLinkStatus, &ok);
  if (!ok) {
    g_why = "program link";
    return false;
  }
  g_prog = p;
  u_tex = g_gl.GetUniformLocation(p, "u_tex");
  u_e0 = g_gl.GetUniformLocation(p, "u_e0");
  u_e1 = g_gl.GetUniformLocation(p, "u_e1");
  u_e2 = g_gl.GetUniformLocation(p, "u_e2");
  u_face = g_gl.GetUniformLocation(p, "u_face");
  u_w = g_gl.GetUniformLocation(p, "u_w");
  u_target = g_gl.GetUniformLocation(p, "u_target");
  u_ink0 = g_gl.GetUniformLocation(p, "u_ink0");
  u_ink1 = g_gl.GetUniformLocation(p, "u_ink1");
  u_line = g_gl.GetUniformLocation(p, "u_line");
  u_alpha = g_gl.GetUniformLocation(p, "u_alpha");
  u_centre = g_gl.GetUniformLocation(p, "u_centre");
  u_rad = g_gl.GetUniformLocation(p, "u_rad");
  u_e3 = g_gl.GetUniformLocation(p, "u_e3");
  u_cellr = g_gl.GetUniformLocation(p, "u_cellr");
  u_mat = g_gl.GetUniformLocation(p, "u_mat");
  u_acc = g_gl.GetUniformLocation(p, "u_acc");
  u_linemix = g_gl.GetUniformLocation(p, "u_lineMix");
  u_shadow = g_gl.GetUniformLocation(p, "u_shadow");
  u_speck = g_gl.GetUniformLocation(p, "u_speck");
  GlState saved;
  SaveGlState(g_gl, &saved);
  g_gl.ActiveTexture(kTexture0);
  g_gl.GenTextures(1, &g_tex);
  g_gl.BindTexture(kTexture2D, g_tex);
  g_gl.PixelStorei(kUnpackAlignment, 4);
  g_gl.PixelStorei(kUnpackRowLength, 0);
  g_gl.TexImage2D(kTexture2D, 0, kRgba, g_atlas_w, g_atlas_h, 0, kRgba, kUnsignedByte, rgba.data());
  g_gl.TexParameteri(kTexture2D, kWrapS, kClampToEdge);
  g_gl.TexParameteri(kTexture2D, kWrapT, kClampToEdge);
  g_gl.TexParameteri(kTexture2D, kMagFilter, kLinear);
  if (g_gen_mipmap) {
    g_gen_mipmap(kTexture2D);
    g_gl.TexParameteri(kTexture2D, kMinFilter, kLinearMipLinear);
  } else {
    g_gl.TexParameteri(kTexture2D, kMinFilter, kLinear);
  }
  RestoreGlState(g_gl, saved);
  g_ready = true;
  Log("die3d: GL die ready (atlas %dx%d, mipmaps %s)", g_atlas_w, g_atlas_h, g_gen_mipmap ? "on" : "off");
  return true;
}

// Shader, texture and mipmaps in one of the world's first frames, not in the middle of the first roll. Never fails a
// die that would have worked: until the atlas is here nothing is tried.
void PrepareDie() {
  if (g_ready || g_tried || AtlasLoad().done() + AtlasLoad().failed() == 0) return;
  perf::Scope timed("die set-up");
  SetUp();
}

}  // namespace

void SetDieAtlasPath(const std::wstring& path) {
  if (path == g_atlas_path) return;
  g_atlas_path = path;
  AtlasLoad().Ask(kAtlasKey, [path](std::vector<uint8_t>* rgba, uint64_t* size) {
    const char* why = "";
    return ReadAtlas(path, rgba, size, &why);
  });
  InstallWorldPreDraw(&PrepareDie);
}

void ArmDieProbe() {
  g_probe_armed = true;
  g_probe_done = false;
}
bool DieProbePixel(uint8_t rgb[3]) {
  if (!g_probe_done) return false;
  rgb[0] = g_probe_rgb[0], rgb[1] = g_probe_rgb[1], rgb[2] = g_probe_rgb[2];
  return true;
}

void DieDrawStats(int* drawn, int* failed, std::string* why) {
  *drawn = g_drawn;
  *failed = g_failed;
  *why = g_why;
}

namespace {

// One face as the shader draws it: 3 or 4 vertices (convex, any winding), their atlas coordinates, the number's
// atlas cell (text outside it is masked) and whether it gets the big front-face shade.
struct PolyFace {
  int n = 3;
  int vi[4] = {0, 0, 0, 0};
  double uv[4][2] = {};
  double cell[4] = {0, 0, 1, 1};
};

struct PolyLook {
  const Colors* pal = nullptr;
  int mat = 0;
  double acc[3] = {0, 0, 0};  // 0..255
  float alpha = 1;
  int shadow = 0;         // 1 silhouette, 2 soft round shadow
  float speck = 0;
  float line_mix = 1;     // edge line strength (1: the attack die's solid line)
  double contrast = 0;    // 0: the attack die's light; 1: darker shade side, brighter lit side
};

// Projects `verts` by `pose` round (cx, cy) (viewport px, y down) with `radius` px, sorts the faces back to front
// and draws each face `face_of(f, scr, &out)` returns (false: skip it). line_px: edge line half width.
template <class FaceOf>
bool DrawPoly(const M3& pose, const V3* verts, int nv, int nf, double cx_ui, double cy_ui, double radius_ui, double line_ui,
              float ui_w, float ui_h, const PolyLook& look, FaceOf face_of) {
  const Colors& pal = look.pal ? *look.pal : RollPanelColors();
  if (!SetUp() || ui_w <= 0 || ui_h <= 0) {
    if (g_failed++ == 0) Log("die3d: not drawn (%s): the BAM die is shown", g_why.c_str());
    return false;
  }
  EngineFlushBatch();  // what the menu drew so far goes under the die
  auto& gl = g_gl;
  GlState saved;
  SaveGlState(gl, &saved);
  const int vx = saved.viewport[0], vy = saved.viewport[1], vw = saved.viewport[2], vh = saved.viewport[3];
  if (vw <= 0 || vh <= 0) {
    RestoreGlState(gl, saved);
    ++g_failed;
    g_why = "no viewport";
    return false;
  }
  const double sx = vw / ui_w, sy = vh / ui_h;  // UI -> viewport px
  const double px_scale = 0.5 * (sx + sy);
  const double ccx = cx_ui * sx, ccy = cy_ui * sy;
  const double radius = radius_ui * px_scale;
  const double half_w = line_ui * px_scale;

  for (unsigned cap : {kScissor, kDepth, kCull, kStencil, kAlphaTest}) gl.Disable(cap);
  gl.ColorMask(1, 1, 1, 0);
  gl.UseProgram(g_prog);
  gl.Uniform2f(u_target, float(vw), float(vh));
  gl.Uniform1i(u_tex, 0);
  gl.Uniform1f(u_w, float(half_w));
  gl.Uniform3f(u_ink0, float(pal.ink_dark[0] / 255), float(pal.ink_dark[1] / 255), float(pal.ink_dark[2] / 255));
  gl.Uniform3f(u_ink1, float(pal.ink_light[0] / 255), float(pal.ink_light[1] / 255), float(pal.ink_light[2] / 255));
  gl.Uniform2f(u_centre, float(vx + ccx), float(vy + (vh - ccy)));
  gl.Uniform1f(u_rad, float(radius));
  gl.Uniform1f(u_alpha, look.alpha < 0 ? 0.0f : (look.alpha > 1 ? 1.0f : look.alpha));
  gl.Uniform3f(u_line, float(pal.line[0] / 255), float(pal.line[1] / 255), float(pal.line[2] / 255));
  gl.Uniform1i(u_mat, look.mat);
  gl.Uniform3f(u_acc, float(look.acc[0] / 255), float(look.acc[1] / 255), float(look.acc[2] / 255));
  gl.Uniform1f(u_linemix, look.line_mix);
  gl.Uniform1f(u_shadow, float(look.shadow));
  gl.Uniform1f(u_speck, look.speck);
  gl.ActiveTexture(kTexture0);
  gl.BindTexture(kTexture2D, g_tex);
  gl.Enable(kBlend);
  gl.BlendEquationSeparate(kFuncAdd, kFuncAdd);
  gl.BlendFuncSeparate(kSrcAlpha, kOneMinusSrcAlpha, kSrcAlpha, kOneMinusSrcAlpha);

  V3 view[16];
  double scr[16][2];
  for (int i = 0; i < nv && i < 16; ++i) {
    view[i] = Mul(pose, verts[i]);
    scr[i][0] = ccx + view[i].x * radius;
    scr[i][1] = ccy - view[i].y * radius;
  }
  PolyFace faces[20];
  int order[20];
  double depth[20];
  int count = 0;
  for (int f = 0; f < nf && f < 20; ++f) {
    PolyFace pf;
    if (!face_of(f, scr, &pf)) continue;
    double z = 0;
    for (int k = 0; k < pf.n; ++k) z += view[pf.vi[k]].z;
    faces[count] = pf;
    depth[count] = z / pf.n;
    order[count] = count;
    ++count;
  }
  for (int a = 1; a < count; ++a)
    for (int b = a; b > 0 && depth[order[b]] < depth[order[b - 1]]; --b) std::swap(order[b], order[b - 1]);
  const V3 light = Norm(V3{-0.45, 0.6, 0.66});
  for (int oi = 0; oi < count; ++oi) {
    const PolyFace& pf = faces[order[oi]];
    const V3 a3 = view[pf.vi[0]], b3 = view[pf.vi[1]], c3 = view[pf.vi[pf.n - 1]];
    V3 nrm = Norm(Cross(b3 - a3, c3 - a3));
    if (Dot(nrm, (a3 + b3 + c3) * (1.0 / 3)) < 0) nrm = nrm * -1.0;  // outward, whatever the winding
    if (nrm.z <= 0.02) continue;
    const double lam = std::fmax(0.0, Dot(nrm, light)), spec = std::pow(lam, look.mat == 3 ? 30 : 18);
    const double amb = 0.45 - 0.20 * look.contrast, dif = 0.75 + 0.25 * look.contrast;
    float col[3];
    for (int k = 0; k < 3; ++k)
      col[k] = float(std::fmin(255.0, pal.base[k] * (amb + dif * lam) + pal.hi[k] * spec * (look.mat == 3 ? 0.9 : 0.55)) / 255.0);
    gl.Uniform4f(u_face, col[0], col[1], col[2], float(0.55 + 0.45 * nrm.z));
    gl.Uniform4f(u_cellr, float(pf.cell[0]), float(pf.cell[1]), float(pf.cell[2]), float(pf.cell[3]));
    // edge lines in window px (gl_FragCoord: origin bottom left of the window)
    double wx[4], wy[4], gx = 0, gy = 0;
    for (int k = 0; k < pf.n; ++k) {
      wx[k] = vx + scr[pf.vi[k]][0];
      wy[k] = vy + (vh - scr[pf.vi[k]][1]);
      gx += wx[k] / pf.n, gy += wy[k] / pf.n;
    }
    double e[4][3] = {{0, 0, 1e6}, {0, 0, 1e6}, {0, 0, 1e6}, {0, 0, 1e6}};
    double inr = 1e9;
    for (int k = 0; k < pf.n; ++k) {
      const int p = k, q = (k + 1) % pf.n;
      double nx = -(wy[q] - wy[p]), ny = wx[q] - wx[p];
      const double len = std::sqrt(nx * nx + ny * ny);
      if (len < 1e-6) nx = 0, ny = 0;
      else nx /= len, ny /= len;
      double cc = -(nx * wx[p] + ny * wy[p]);
      if (nx * gx + ny * gy + cc < 0) nx = -nx, ny = -ny, cc = -cc;
      e[k][0] = nx, e[k][1] = ny, e[k][2] = cc;
      inr = std::fmin(inr, nx * gx + ny * gy + cc);
    }
    if (inr < 0.05) continue;  // edge-on sliver
    gl.Uniform3f(u_e0, float(e[0][0]), float(e[0][1]), float(e[0][2]));
    gl.Uniform3f(u_e1, float(e[1][0]), float(e[1][1]), float(e[1][2]));
    gl.Uniform3f(u_e2, float(e[2][0]), float(e[2][1]), float(e[2][2]));
    gl.Uniform3f(u_e3, float(e[3][0]), float(e[3][1]), float(e[3][2]));
    // grow the face about its centroid by the 1 px of edge smoothing, then a fan of triangles
    const double k = std::fmin(6.0, (inr + 1.5) / inr);
    double sgx = 0, sgy = 0, cu = 0, cv = 0;
    for (int q = 0; q < pf.n; ++q) {
      sgx += scr[pf.vi[q]][0] / pf.n, sgy += scr[pf.vi[q]][1] / pf.n;
      cu += pf.uv[q][0] / pf.n, cv += pf.uv[q][1] / pf.n;
    }
    gl.Begin(kTriangles);
    for (int t = 1; t + 1 < pf.n; ++t)
      for (int q : {0, t, t + 1}) {
        gl.TexCoord2f(float(cu + (pf.uv[q][0] - cu) * k), float(cv + (pf.uv[q][1] - cv) * k));
        gl.Vertex2f(float(sgx + (scr[pf.vi[q]][0] - sgx) * k), float(sgy + (scr[pf.vi[q]][1] - sgy) * k));
      }
    gl.End();
  }
  gl.Uniform1f(u_shadow, 0.0f);
  gl.Color4f(1, 1, 1, 1);
  if (g_probe_armed && look.shadow == 0) {  // the die's centre pixel, read back right after the draw
    uint8_t px[4] = {};
    gl.PixelStorei(0x0D05, 1);  // GL_PACK_ALIGNMENT
    gl.ReadPixels(int(vx + ccx), int(vy + vh - ccy), 1, 1, kRgba, kUnsignedByte, px);
    g_probe_rgb[0] = px[0], g_probe_rgb[1] = px[1], g_probe_rgb[2] = px[2];
    g_probe_armed = false;
    g_probe_done = true;
  }
  RestoreGlState(gl, saved);
  ++g_drawn;
  g_why = "ok";
  return true;
}

}  // namespace

bool DrawDie(const Frame& fr, float cx, float cy, float box, float ui_w, float ui_h, const Colors* colors, float alpha) {
  const Mesh& m = D20();
  PolyLook look;
  look.pal = colors;
  look.alpha = alpha;
  const double T = kCell;
  const double AW = g_atlas_w > 0 ? g_atlas_w : kCell * kCols, AH = g_atlas_h > 0 ? g_atlas_h : kCell * kRows;
  return DrawPoly(fr.pose, m.v.data(), 12, 20, cx, cy, 52.0 / 150.0 * box * fr.scale, box / 150.0, ui_w, ui_h, look,
                  [&](int f, const double (*scr)[2], PolyFace* out) {
                    const int a = m.f[f][0], b = m.f[f][1], c = m.f[f][2];
                    // apex, base right, base left of the number cell (keep the text unmirrored, as the BAM does)
                    int vtx[3] = {a, b, c};
                    const double area = (scr[b][0] - scr[a][0]) * (scr[c][1] - scr[a][1]) - (scr[b][1] - scr[a][1]) * (scr[c][0] - scr[a][0]);
                    if (area <= 0) std::swap(vtx[1], vtx[2]);
                    const bool front = f == fr.front_face;
                    const int cell = AtlasCell(front ? fr.front_text : m.num[f], front);
                    const double ox = (cell % kCols) * T, oy = (cell / kCols) * T;
                    const double uv[3][2] = {{(ox + T / 2) / AW, oy / AH}, {(ox + T) / AW, (oy + T * 0.866) / AH}, {ox / AW, (oy + T * 0.866) / AH}};
                    out->n = 3;
                    for (int q = 0; q < 3; ++q) out->vi[q] = vtx[q], out->uv[q][0] = uv[q][0], out->uv[q][1] = uv[q][1];
                    out->cell[0] = 0, out->cell[1] = 0, out->cell[2] = 1, out->cell[3] = 1;  // the triangle stays in its cell
                    return true;
                  });
}

bool DrawD10(const M3& pose, float cx, float cy, float radius, float ui_w, float ui_h, const D10Look& l) {
  namespace t = rolls::d10;
  const t::Mesh& m = t::D10();
  PolyLook look;
  look.pal = l.colors;
  look.mat = l.mat;
  for (int k = 0; k < 3; ++k) look.acc[k] = l.accent[k];
  look.alpha = l.alpha;
  look.shadow = l.shadow;
  look.speck = l.speck;
  look.line_mix = 0.55f;  // thin light edges, as the clip's dice
  look.contrast = 1;
  if (l.shadow == 2) {  // a soft round shadow: one quad round the die, the shader does the falloff
    static const V3 quad[4] = {{-1.25, -1.05, 0}, {1.25, -1.05, 0}, {1.25, 1.05, 0}, {-1.25, 1.05, 0}};
    return DrawPoly(Identity(), quad, 4, 1, cx, cy, radius, 0, ui_w, ui_h, look, [](int, const double (*)[2], PolyFace* out) {
      out->n = 4;
      for (int q = 0; q < 4; ++q) out->vi[q] = q;
      out->cell[0] = out->cell[1] = 2, out->cell[2] = out->cell[3] = 3;  // no text
      return true;
    });
  }
  const double T = kCell;
  const double AW = g_atlas_w > 0 ? g_atlas_w : kCell * kCols, AH = g_atlas_h > 0 ? g_atlas_h : kCell * kRows;
  return DrawPoly(pose, m.v.data(), t::kVerts, t::kFaces, cx, cy, radius, radius / 52.0 * 1.1, ui_w, ui_h, look,
                  [&](int f, const double (*)[2], PolyFace* out) {
                    out->n = 4;
                    // the number's cell mapped onto the kite in model space: its centre on the number point, its top
                    // towards the pole, T texels = kD10TextSpan of the kite's length (big glyph, as a d20's front face)
                    const int cell = AtlasCell(m.num[f], true);
                    const double ox = (cell % kCols) * T, oy = (cell / kCols) * T;
                    const V3 n = t::FaceNormal(f), c = t::NumberCentre(f);
                    V3 up = m.v[m.f[f][0]] - m.v[m.f[f][2]];
                    up = Norm(up - n * Dot(up, n));
                    const V3 rt = Cross(up, n);
                    const double per = T / (t::FaceLength(f) * kD10TextSpan);  // texels per model unit
                    const double tcx = ox + T / 2, tcy = oy + T * 0.866 * 2 / 3;   // number_cell's centre
                    for (int q = 0; q < 4; ++q) {
                      const V3 d = m.v[m.f[f][q]] - c;
                      out->vi[q] = m.f[f][q];
                      out->uv[q][0] = (tcx + Dot(d, rt) * per) / AW;
                      out->uv[q][1] = (tcy - Dot(d, up) * per) / AH;
                    }
                    out->cell[0] = (ox + 1) / AW, out->cell[1] = (oy + 1) / AH;
                    out->cell[2] = (ox + T - 1) / AW, out->cell[3] = (oy + T - 1) / AH;
                    return true;
                  });
}

}  // namespace pstf::engine
