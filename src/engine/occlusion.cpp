// SPDX-License-Identifier: GPL-2.0-or-later
// The per-frame creature occlusion map (engine/occlusion.h): per screen pixel the draw slot of the
// frontmost creature with opaque pixels there. Built during the world pass, one wipe quad + the
// creature's own re-draw + one slot quad per creature blit, in draw order, so the last writer at a pixel
// is the frontmost creature (the engine draws creatures back to front). Particle effects (gore, statusfx)
// sample the map in their fragment shaders and hide a particle pixel where the frontmost creature was
// drawn after the particle's owner: the effect stays anchored to the originating creature's depth.
//
// The scratch target holds the creature's own pixels (wiped per creature, so overlapping frames never
// claim each other's transparent corners); the slot target (R8) holds 0 = none, else slot + 1. Every GL
// state we touch is saved and put back exactly, so the engine's own state cache stays true (the same
// rule as the lighting module's coverage capture, gl_world.cpp CovBegin/CovEnd).
#include "engine/occlusion.h"

#include "platform/platform.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

#include "core/log.h"
#include "engine/frame.h"
#include "engine/lua.h"
#include "engine/render.h"
#include "engine/sprites.h"
#include "modules/dev/lua_bridge.h"
#include "modules/lighting/lighting_logic.h"

namespace pstf::engine {
namespace {

// GL enums (the same values as gl_world.cpp; kept local so the engine stays self-contained). The bind
// targets (0x8CA9 draw, 0x8CA8 read) are not the binding queries (0x8CA6 draw, 0x8CAA read): a query with a
// target is GL_INVALID_ENUM and leaves the value untouched, so a restore then went to framebuffer 0.
constexpr unsigned kVertexShader = 0x8B31, kFragmentShader = 0x8B30, kCompileStatus = 0x8B81,
                   kLinkStatus = 0x8B82, kCurrentProgram = 0x8B8D, kActiveTexture = 0x84E0,
                   kTexture0 = 0x84C0, kTexBinding2D = 0x8069, kDrawFramebuffer = 0x8CA9, kReadFramebuffer = 0x8CA8,
                   kDrawFboBinding = 0x8CA6, kReadFboBinding = 0x8CAA,
                   kFramebuffer = 0x8D40, kColorAttach0 = 0x8CE0, kTexture1 = 0x84C1,
                   kViewport = 0x0BA2, kColorWritemask = 0x0C23, kClearColor = 0x0C22, kBlend = 0x0BE2,
                   kTex2D = 0x0DE1, kRgba8 = 0x8058, kRed = 0x1903, kRgba = 0x1908,
                   kUnsignedByte = 0x1401, kTextureMin = 0x2801, kNearest = 0x2600, kPackAlign = 0x0D05,
                   kColorBit = 0x4000, kQuads = 0x0007;

// Wipe: replace the scratch rect with nothing so the creature's re-draw lands on an empty target.
// Slot pass: the creature's draw slot where its pixels are opaque (alpha > 0.5), nothing elsewhere.
const char* kVs = R"(#version 130
uniform vec2 u_target;
void main() { gl_Position = vec4(gl_Vertex.xy / u_target * 2.0 - 1.0, 0.0, 1.0); }
)";
const char* kFs = R"(#version 130
uniform sampler2D u_scratch;
uniform float u_slot;  // (draw slot + 1) / 255
uniform int u_clear;   // 1 = wipe the quad's rect
void main() {
  if (u_clear == 1) {
    gl_FragColor = vec4(0.0);
    return;
  }
  if (texelFetch(u_scratch, ivec2(gl_FragCoord.xy), 0).a > 0.5)
    gl_FragColor = vec4(u_slot, 0.0, 0.0, 1.0);
  else
    discard;
}
)";
// The frame-start copy of the slot buffer (the probes read the completed frame's map, not the one being
// filled): a plain blit of the previous frame's slots.
const char* kVsCopy = R"(#version 130
uniform vec2 u_size;
void main() { gl_Position = vec4(gl_Vertex.xy / u_size * 2.0 - 1.0, 0.0, 1.0); }
)";
const char* kFsCopy = R"(#version 130
uniform sampler2D u_src;
void main() { gl_FragColor = texelFetch(u_src, ivec2(gl_FragCoord.xy), 0); }
)";

Gl g_gl = {};
bool g_gl_loaded = false, g_failed = false;
unsigned g_prog = 0, g_scratch_tex = 0, g_slot_tex = 0, g_scratch_fbo = 0, g_slot_fbo = 0;
int g_u_scratch = -1, g_u_target = -1, g_u_clear = -1, g_u_slot = -1;
unsigned g_copy_prog = 0, g_snap_tex = 0, g_snap_fbo = 0;  // the last completed frame's map, for the probes
int g_u_copy = -1, g_u_copy_size = -1;
int g_w = 0, g_h = 0;
bool g_on = true;
uint64_t g_want_ms = 0;  // the last OcclusionWant (GetTickCount64), 0 = never
bool g_wanted = false;    // OcclusionWanted's last answer (its log line says when it changes)
uint64_t g_captured = 0;
uint64_t g_captured_snap = 0;  // the last completed frame's captures (what the probe reports between frames)
int g_slot = -1;
// Whose slot it is, in draw order: every creature the engine draws, with or without a depth file or the lighting. Only without
// the creature draw hook (RenderingSprite) the slots are places in the lighting's list (SpriteDraws), found by the feet.
constexpr int kMaxSlots = 254;
int32_t g_ids[kMaxSlots], g_ids_snap[kMaxSlots];
int g_ids_n = 0, g_ids_snap_n = 0;
bool ById() {
  bool known = false;
  RenderingSprite(&known);
  return known;
}
float g_rect[4] = {};  // the captured creature's blit rect in screen px (wipe and slot quad)
struct Saved {
  int fbo = 0, viewport[4] = {}, mask[4] = {1, 1, 1, 1}, prog = 0, active = 0, tex0 = 0, blend = 0;
};
Saved g_begin{};  // the world-pass state before the capture (put back at the slot pass)
Saved g_now{};    // the state after the creature's re-draw (program, blend, textures)

unsigned Compile(unsigned type, const char* src) {
  const unsigned s = g_gl.CreateShader(type);
  g_gl.ShaderSource(s, 1, &src, nullptr);
  g_gl.CompileShader(s);
  int ok = 0;
  g_gl.GetShaderiv(s, kCompileStatus, &ok);
  if (!ok) {
    char buf[1024] = {};
    g_gl.GetShaderInfoLog(s, sizeof buf - 1, nullptr, buf);
    Log("occlusion: shader failed: %s", buf);
    return 0;
  }
  return s;
}

bool SetUp() {
  if (g_prog || g_failed) return g_prog != 0;
  if (!g_gl_loaded) {
    const std::string err = LoadGl(&g_gl);
    if (!err.empty()) {
      Log("occlusion: capture off, GL %s", err.c_str());
      g_failed = true;
      return false;
    }
    g_gl_loaded = true;
  }
  const unsigned v = Compile(kVertexShader, kVs), f = Compile(kFragmentShader, kFs);
  if (!v || !f) {
    g_failed = true;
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
    g_failed = true;
    return false;
  }
  g_prog = p;
  g_u_scratch = g_gl.GetUniformLocation(g_prog, "u_scratch");
  g_u_target = g_gl.GetUniformLocation(g_prog, "u_target");
  g_u_clear = g_gl.GetUniformLocation(g_prog, "u_clear");
  g_u_slot = g_gl.GetUniformLocation(g_prog, "u_slot");
  const unsigned cv = g_gl.CreateShader(kVertexShader), cf = g_gl.CreateShader(kFragmentShader);
  g_gl.ShaderSource(cv, 1, &kVsCopy, nullptr);
  g_gl.ShaderSource(cf, 1, &kFsCopy, nullptr);
  g_gl.CompileShader(cv);
  g_gl.CompileShader(cf);
  const unsigned cp = g_gl.CreateProgram();
  g_gl.AttachShader(cp, cv);
  g_gl.AttachShader(cp, cf);
  g_gl.LinkProgram(cp);
  g_gl.DeleteShader(cv);
  g_gl.DeleteShader(cf);
  int okc = 0;
  g_gl.GetProgramiv(cp, kLinkStatus, &okc);
  if (okc) {
    g_copy_prog = cp;
    g_u_copy = g_gl.GetUniformLocation(cp, "u_src");
    g_u_copy_size = g_gl.GetUniformLocation(cp, "u_size");
  }
  else Log("occlusion: the frame copy shader did not link: the probes read no map");  // the program stays: unused
  return true;
}

// The viewport-sized targets (recreated when the view does). The slot buffer starts empty (TexImage2D
// with a null pointer), so a frame with no creature blit leaves it cleared.
bool EnsureBuffers(int w, int h) {
  if (g_scratch_tex && g_w == w && g_h == h) return true;
  auto& gl = g_gl;
  // This runs inside the world pass (OcclusionBegin), before that saves the state: the framebuffer
  // bindings (draw and read) and the active unit's texture are the engine's and go back at the end.
  int prev_draw = 0, prev_read = 0, prev_tex = 0;
  gl.GetIntegerv(kDrawFboBinding, &prev_draw);
  gl.GetIntegerv(kReadFboBinding, &prev_read);
  gl.GetIntegerv(kTexBinding2D, &prev_tex);
  struct Back {
    Gl& gl;
    int draw, read, tex;
    ~Back() {
      gl.BindFramebuffer(kDrawFramebuffer, unsigned(draw));
      gl.BindFramebuffer(kReadFramebuffer, unsigned(read));
      gl.BindTexture(kTex2D, unsigned(tex));
    }
  } back{gl, prev_draw, prev_read, prev_tex};
  if (g_scratch_tex) {
    gl.DeleteTextures(1, &g_scratch_tex);
    gl.DeleteTextures(1, &g_slot_tex);
    gl.DeleteTextures(1, &g_snap_tex);
    g_scratch_tex = g_slot_tex = g_snap_tex = 0;
  }
  if (w <= 0 || h <= 0 || w > 16384 || h > 16384) {
    Log("occlusion: view %dx%d cannot hold the buffers", w, h);
    g_w = g_h = 0;
    return false;
  }
  gl.GenTextures(1, &g_scratch_tex);
  gl.BindTexture(kTex2D, g_scratch_tex);
  gl.TexImage2D(kTex2D, 0, kRgba8, w, h, 0, kRgba, kUnsignedByte, nullptr);
  gl.TexParameteri(kTex2D, kTextureMin, kNearest);
  gl.GenTextures(1, &g_slot_tex);
  gl.BindTexture(kTex2D, g_slot_tex);
  gl.TexImage2D(kTex2D, 0, kRed, w, h, 0, kRed, kUnsignedByte, nullptr);
  gl.TexParameteri(kTex2D, kTextureMin, kNearest);
  gl.GenTextures(1, &g_snap_tex);
  gl.BindTexture(kTex2D, g_snap_tex);
  gl.TexImage2D(kTex2D, 0, kRed, w, h, 0, kRed, kUnsignedByte, nullptr);
  gl.TexParameteri(kTex2D, kTextureMin, kNearest);
  gl.GenFramebuffers(1, &g_scratch_fbo);
  gl.BindFramebuffer(kFramebuffer, g_scratch_fbo);
  gl.FramebufferTexture2D(kFramebuffer, kColorAttach0, kTex2D, g_scratch_tex, 0);
  gl.GenFramebuffers(1, &g_slot_fbo);
  gl.BindFramebuffer(kFramebuffer, g_slot_fbo);
  gl.FramebufferTexture2D(kFramebuffer, kColorAttach0, kTex2D, g_slot_tex, 0);
  if (g_copy_prog) {
    gl.GenFramebuffers(1, &g_snap_fbo);
    gl.BindFramebuffer(kFramebuffer, g_snap_fbo);
    gl.FramebufferTexture2D(kFramebuffer, kColorAttach0, kTex2D, g_snap_tex, 0);
  }
  g_w = w;
  g_h = h;
  Log("occlusion: capture buffers %dx%d", w, h);
  return true;
}

void Quad(float x0, float y0, float x1, float y1) {
  auto& gl = g_gl;
  gl.Begin(kQuads);
  gl.Vertex2f(x0, y0);
  gl.Vertex2f(x1, y0);
  gl.Vertex2f(x1, y1);
  gl.Vertex2f(x0, y1);
  gl.End();
}

// The wipe and slot quads run between the engine's own draws: everything they touch is saved and put
// back, above all texture unit 0 and the active unit (the engine's state cache believes them, and its
// next draw would sample whatever unit 0 held otherwise) -- so the quads sample the scratch on unit 1.
void QuadsSave(Saved* s) {
  auto& gl = g_gl;
  gl.GetIntegerv(kCurrentProgram, &s->prog);
  s->blend = gl.IsEnabled(kBlend) ? 1 : 0;
  gl.GetIntegerv(kActiveTexture, &s->active);
  gl.ActiveTexture(kTexture1);
  gl.GetIntegerv(kTexBinding2D, &s->tex0);
}

void QuadsRestore(const Saved* s) {
  auto& gl = g_gl;
  gl.ActiveTexture(kTexture1);
  gl.BindTexture(kTex2D, unsigned(s->tex0));
  gl.ActiveTexture(unsigned(s->active));
  gl.UseProgram(unsigned(s->prog));
  if (s->blend) gl.Enable(kBlend);
  else gl.Disable(kBlend);
}

void SetPassUniforms(int clear, float slot) {
  auto& gl = g_gl;
  gl.UseProgram(g_prog);
  gl.Uniform1i(g_u_scratch, 1);
  gl.Uniform2f(g_u_target, float(g_w), float(g_h));
  gl.Uniform1i(g_u_clear, clear);
  if (!clear) gl.Uniform1f(g_u_slot, slot);
  gl.ActiveTexture(kTexture1);
  gl.BindTexture(kTex2D, g_scratch_tex);
}

}  // namespace

bool OcclusionReady() { return g_on && SetUp(); }
void OcclusionWant() { g_want_ms = plat::TickMs(); }
bool OcclusionWanted() {
  const bool want = g_on && g_want_ms != 0 && plat::TickMs() - g_want_ms < 1000;
  if (want != g_wanted) {
    g_wanted = want;
    Log("occlusion: capture %s (%s)", want ? "on" : "off",
        want ? "gore or statusfx particles to gate" : "no particles to gate for a second");
  }
  return want;
}
bool OcclusionEnabled() { return g_on; }
void SetOcclusionEnabled(bool on) {
  if (g_on == on) return;
  g_on = on;
  Log("occlusion: %s (probe)", on ? "on" : "off");
}
unsigned OcclusionTex() { return g_slot_tex; }
int OcclusionW() { return g_w; }
int OcclusionH() { return g_h; }
uint64_t OcclusionCaptured() { return g_captured; }

// The completed frame's map into the snapshot target, once per frame (on the frame-start call that still
// holds the previous frame's captures): the probes between frames read the snapshot, not the map being
// filled. Every state touched is put back (the same rule as the capture quads).
void CopySnap() {
  auto& gl = g_gl;
  Saved s;
  QuadsSave(&s);
  int fbo = 0, vp[4] = {}, mask[4] = {1, 1, 1, 1};
  gl.GetIntegerv(kDrawFboBinding, &fbo);
  gl.GetIntegerv(kViewport, vp);
  gl.GetIntegerv(kColorWritemask, mask);
  gl.BindFramebuffer(kDrawFramebuffer, g_snap_fbo);
  gl.Viewport(0, 0, g_w, g_h);
  gl.ColorMask(1, 1, 1, 1);
  gl.Disable(kBlend);
  gl.UseProgram(g_copy_prog);
  gl.Uniform1i(g_u_copy, 1);
  gl.Uniform2f(g_u_copy_size, float(g_w), float(g_h));
  gl.ActiveTexture(kTexture1);
  gl.BindTexture(kTex2D, g_slot_tex);
  Quad(0.0f, 0.0f, float(g_w), float(g_h));
  gl.BindFramebuffer(kDrawFramebuffer, unsigned(fbo));
  gl.Viewport(vp[0], vp[1], vp[2], vp[3]);
  gl.ColorMask(mask[0] != 0, mask[1] != 0, mask[2] != 0, mask[3] != 0);
  QuadsRestore(&s);
}

void OcclusionFrameStart() {
  const bool had = g_captured > 0;
  if (had) std::copy(g_ids, g_ids + g_ids_n, g_ids_snap), g_ids_snap_n = g_ids_n;
  g_ids_n = 0;
  if (had) g_captured_snap = g_captured;
  g_captured = 0;
  g_slot = -1;
  if (!g_on || !g_slot_tex || !g_gl_loaded) return;
  auto& gl = g_gl;
  if (had && g_snap_fbo) CopySnap();
  // The clear obeys the colour mask, and the viewport is the engine's: both are put back (its state
  // cache believes them), like everything else the capture touches.
  int prev = 0, vp[4] = {}, mask[4] = {1, 1, 1, 1};
  gl.GetIntegerv(kDrawFboBinding, &prev);
  gl.GetIntegerv(kViewport, vp);
  gl.GetIntegerv(kColorWritemask, mask);
  gl.BindFramebuffer(kDrawFramebuffer, g_slot_fbo);
  gl.Viewport(0, 0, g_w, g_h);
  gl.ColorMask(1, 1, 1, 1);
  float cc[4];
  gl.GetFloatv(kClearColor, cc);
  gl.ClearColor(0, 0, 0, 0);
  gl.Clear(kColorBit);
  gl.ClearColor(cc[0], cc[1], cc[2], cc[3]);
  gl.ColorMask(mask[0] != 0, mask[1] != 0, mask[2] != 0, mask[3] != 0);
  gl.BindFramebuffer(kDrawFramebuffer, unsigned(prev));
  gl.Viewport(vp[0], vp[1], vp[2], vp[3]);
}

int OcclusionSlotFor(int32_t who) {
  if (g_ids_n && g_ids[g_ids_n - 1] == who) return g_ids_n - 1;
  if (g_ids_n >= kMaxSlots) return -1;
  g_ids[g_ids_n] = who;
  return g_ids_n++;
}

bool OcclusionBegin(int slot, int dl, int dt, int dr, int db) {
  if (!g_on || !SetUp()) return false;
  auto& gl = g_gl;
  int vp[4];
  gl.GetIntegerv(kViewport, vp);
  const int w = vp[0] + vp[2], h = vp[1] + vp[3];
  if (!EnsureBuffers(w, h)) return false;
  // The blit rect in screen pixels: draw space + the world pass offset is area px, ToPhys is screen px.
  float st[4], ox = 0, oy = 0;
  WorldMatrix(st);
  WorldPassOffset(&ox, &oy);
  const lighting::ViewMap vm = lighting::MakeViewMap(w, h, st, ox, oy);
  float x0, y0, x1, y1;
  lighting::ToPhys(vm, float(dl) + ox, float(dt) + oy, &x0, &y0);
  lighting::ToPhys(vm, float(dr) + ox, float(db) + oy, &x1, &y1);
  float lo_x = std::floor(std::min(x0, x1)) - 1, hi_x = std::ceil(std::max(x0, x1)) + 1;
  float lo_y = std::floor(std::min(y0, y1)) - 1, hi_y = std::ceil(std::max(y0, y1)) + 1;
  lo_x = std::max(0.0f, std::min(float(w), lo_x));
  hi_x = std::max(lo_x, std::min(float(w), hi_x));
  lo_y = std::max(0.0f, std::min(float(h), lo_y));
  hi_y = std::max(lo_y, std::min(float(h), hi_y));
  if (hi_x - lo_x < 1 || hi_y - lo_y < 1) return false;
  g_rect[0] = lo_x;
  g_rect[1] = lo_y;
  g_rect[2] = hi_x;
  g_rect[3] = hi_y;
  // Save the world-pass state, then the wipe: blend off so the quad replaces the target with nothing.
  gl.GetIntegerv(kDrawFboBinding, &g_begin.fbo);
  gl.GetIntegerv(kViewport, g_begin.viewport);
  gl.GetIntegerv(kColorWritemask, g_begin.mask);
  QuadsSave(&g_begin);
  gl.BindFramebuffer(kDrawFramebuffer, g_scratch_fbo);
  gl.Viewport(0, 0, w, h);
  gl.ColorMask(1, 1, 1, 1);
  gl.Disable(kBlend);
  SetPassUniforms(1, 0);
  Quad(g_rect[0], g_rect[1], g_rect[2], g_rect[3]);
  QuadsRestore(&g_begin);
  g_slot = slot;
  ++g_captured;
  return true;
}

void OcclusionIdPass() {
  if (g_slot < 0 || !g_scratch_tex) return;
  auto& gl = g_gl;
  // The re-draw left the engine's program, blend and textures current: save them, do the slot quad with
  // blend off (replace), then put every state back exactly (the engine's cache stays true).
  QuadsSave(&g_now);
  gl.BindFramebuffer(kDrawFramebuffer, g_slot_fbo);
  gl.Disable(kBlend);
  gl.ColorMask(1, 1, 1, 1);
  SetPassUniforms(0, float(g_slot + 1) / 255.0f);
  Quad(g_rect[0], g_rect[1], g_rect[2], g_rect[3]);
  g_slot = -1;
  // Restore: the engine's own state after its re-draw, then the world-pass state the capture saved.
  QuadsRestore(&g_now);
  gl.BindFramebuffer(kDrawFramebuffer, g_begin.fbo);
  gl.Viewport(g_begin.viewport[0], g_begin.viewport[1], g_begin.viewport[2], g_begin.viewport[3]);
  gl.ColorMask(g_begin.mask[0] != 0, g_begin.mask[1] != 0, g_begin.mask[2] != 0, g_begin.mask[3] != 0);
  if (g_begin.blend) gl.Enable(kBlend);
  else gl.Disable(kBlend);
}

int CreatureDrawSlot(int32_t sprite) {
  if (!g_on || !g_slot_tex) return -1;
  if (ById()) return LastSlotOf(g_ids, g_ids_n, sprite);
  SpriteInfo sp;
  if (!GetSprite(sprite, &sp)) return -1;
  // The capture records anchors in draw space (the blit's own x, y); InterpDrawPos is the drawn position
  // in world space, so the pair is anchor + the world pass offset (valid mid-pass, where this is called).
  int x = sp.x, y = sp.y;
  InterpDrawPos(sprite, &x, &y);
  float ox = 0, oy = 0;
  WorldPassOffset(&ox, &oy);
  int n = 0;
  const EngineSpriteDraw* d = SpriteDraws(&n);
  return MatchDrawSlot(d, n, float(x), float(y), ox, oy, 6);
}

// The same for the probes between frames: the last completed frame's list with the offset its blits used
// (WorldPassOffset is 0 then), paired with the snapshot of the slot map OcclusionSlotAt reads.
int CreatureDrawSlotLast(int32_t sprite) {
  if (!g_on || !g_slot_tex) return -1;
  if (ById()) return LastSlotOf(g_ids_snap, g_ids_snap_n, sprite);
  SpriteInfo sp;
  if (!GetSprite(sprite, &sp)) return -1;
  int x = sp.x, y = sp.y;
  InterpDrawPos(sprite, &x, &y);
  int n = 0;
  float ox = 0, oy = 0;
  const EngineSpriteDraw* d = SpriteDrawsSnapshot(&n, &ox, &oy);
  return MatchDrawSlot(d, n, float(x), float(y), ox, oy, 6);
}

// The slot at an area point, from the snapshot of the last completed frame (the same frame as the draw
// list CreatureDrawSlot matches against), so the two agree between frames.
int OcclusionSlotAt(float ax, float ay, bool* ok) {
  *ok = false;
  if (!g_on || !g_snap_fbo || !g_gl_loaded) return -1;
  auto& gl = g_gl;
  int vp[4];
  gl.GetIntegerv(kViewport, vp);
  const int w = vp[0] + vp[2], h = vp[1] + vp[3];
  if (g_w != w || g_h != h) return -1;
  // The transform of the captured frame (the engine's matrix and offset are only valid mid-pass), the
  // same one the slot buffer was drawn with.
  float st[4], ox = 0, oy = 0;
  WorldTransformSnapshot(st, &ox, &oy);
  const lighting::ViewMap vm = lighting::MakeViewMap(g_w, g_h, st, ox, oy);
  float px, py;
  lighting::ToPhys(vm, ax, ay, &px, &py);
  const int ix = int(std::floor(px)), iy = int(std::floor(py));
  if (ix < 0 || iy < 0 || ix >= g_w || iy >= g_h) return -1;
  int prev = 0;
  gl.GetIntegerv(kReadFboBinding, &prev);
  gl.BindFramebuffer(kReadFramebuffer, g_snap_fbo);
  gl.PixelStorei(kPackAlign, 1);
  unsigned char b = 0;
  gl.ReadPixels(ix, iy, 1, 1, kRed, kUnsignedByte, &b);
  gl.BindFramebuffer(kReadFramebuffer, unsigned(prev));
  *ok = true;
  return b ? int(b) - 1 : -1;
}

// --- dev probes ------------------------------------------------------------------------------------------
int __cdecl LuaOcclusion(engine::LuaState* L) {
  const double on = LuaNumberArg(L, 1, -1);
  if (on == 0 || on == 1) SetOcclusionEnabled(on != 0);
  const uint64_t shown = g_captured > 0 ? g_captured : g_captured_snap;
  Log("lua: PSTF_Occlusion -> on %d ready %d wanted %d captured %llu buffer %dx%d", g_on ? 1 : 0,
      OcclusionReady() ? 1 : 0, g_wanted ? 1 : 0, static_cast<unsigned long long>(shown), g_w, g_h);
  LuaPushNumber(L, g_on ? 1.0 : 0.0);
  LuaPushNumber(L, OcclusionReady() ? 1.0 : 0.0);
  LuaPushNumber(L, static_cast<double>(shown));
  LuaPushNumber(L, g_w);
  LuaPushNumber(L, g_h);
  return 5;
}

int __cdecl LuaOcclusionAt(engine::LuaState* L) {
  const double ax = LuaNumberArg(L, 1, 0), ay = LuaNumberArg(L, 2, 0);
  bool ok = false;
  const int slot = OcclusionSlotAt(float(ax), float(ay), &ok);
  Log("lua: PSTF_OcclusionAt(%.0f, %.0f) -> %d%s", ax, ay, slot, ok ? "" : " (no buffer)");
  LuaPushNumber(L, slot);
  return 1;
}

int __cdecl LuaOcclusionSlot(engine::LuaState* L) {
  const int32_t id = int32_t(LuaNumberArg(L, 1, -1));
  const int slot = CreatureDrawSlotLast(id);
  // Why, when it is -1: the drawn position, how many draws the snapshot holds and the nearest captured
  // anchor with its offset (the gap says which space or smoothing the miss comes from).
  int x = -1, y = -1;
  SpriteInfo sp{};
  if (GetSprite(id, &sp)) InterpDrawPos(id, &x, &y);
  int n = 0;
  float ox = 0, oy = 0;
  const EngineSpriteDraw* d = SpriteDrawsSnapshot(&n, &ox, &oy);
  float best = 1e9f;
  int bi = -1;
  for (int i = 0; i < n; ++i) {
    const float m =
        std::max(std::fabs(d[i].anchor_x + ox - float(x)), std::fabs(d[i].anchor_y + oy - float(y)));
    if (m < best) {
      best = m;
      bi = i;
    }
  }
  Log("lua: PSTF_OcclusionSlot(%X) -> %d (draw %d,%d of %d, off %.0f,%.0f, nearest %d at %.1f,%.1f %.1f px)",
      static_cast<unsigned>(id), slot, x, y, n, ox, oy, bi, bi >= 0 ? d[bi].anchor_x : 0.0f,
      bi >= 0 ? d[bi].anchor_y : 0.0f, best);
  LuaPushNumber(L, slot);
  return 1;
}

void RegisterOcclusionProbes() {
  dev::AddLuaFunction("PSTF_Occlusion", &LuaOcclusion);
  dev::AddLuaFunction("PSTF_OcclusionAt", &LuaOcclusionAt);
  dev::AddLuaFunction("PSTF_OcclusionSlot", &LuaOcclusionSlot);
}

}  // namespace pstf::engine
