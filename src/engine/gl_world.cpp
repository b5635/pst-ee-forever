// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/gl_world.h"

#include "engine/cinematic.h"
#include "engine/render.h"

#include "platform/platform.h"

#include <algorithm>
#include <cctype>
#include <cstring>

#include "core/crashlog.h"
#include "core/engine_names.h"
#include "core/log.h"
#include "core/patch.h"
#include "core/perf.h"
#include "engine/frame.h"
#include "engine/occlusion.h"
#include "engine/sprite_ptr.h"
#include "modules/lighting/lighting_logic.h"
#include "engine/symbols.h"

namespace pstf::engine {
namespace {

// GL enums (glcorearb.h / gl.h).
constexpr unsigned kCurrentProgram = 0x8B8D, kActiveTexture = 0x84E0, kTexture0 = 0x84C0,
                   kTexBinding2D = 0x8069, kDrawFbo = 0x8CA6, kReadFbo = 0x8CAA, kDrawFramebuffer = 0x8CA9,
                   kReadFramebuffer = 0x8CA8, kViewport = 0x0BA2, kBlendSrcRgb = 0x80C9, kBlendDstRgb = 0x80C8,
                   kBlendSrcA = 0x80CB, kBlendDstA = 0x80CA, kBlendEqRgb = 0x8009, kBlendEqA = 0x883D,
                   kUnpackAlign = 0x0CF5, kPackAlign = 0x0D05, kUnpackRow = 0x0CF2, kClearColor = 0x0C22,
                   kColorWritemask = 0x0C23, kBlend = 0x0BE2, kScissor = 0x0C11, kDepth = 0x0B71, kCull = 0x0B44,
                   kStencil = 0x0B90, kAlphaTest = 0x0BC0, kTex2D = 0x0DE1, kDither = 0x0BD0;

template <class F>
bool Get(F* out, const char* name) {
  void* p = plat::GlProc(name);
  *out = reinterpret_cast<F>(p);
  return p != nullptr;
}

template <class T>
T R(uint64_t va) {
  return *reinterpret_cast<const volatile T*>(va);
}

using PassFn = uint64_t(__fastcall*)(uint64_t, uint64_t, uint64_t, uint64_t);
struct Site {
  uint32_t rva;
  uint64_t expect;
  PassFn original;
};
Site g_sites[4] = {{sym::kRvaFloatMsgCall, sym::kVaFloatMsgRender, nullptr},
                   {sym::kRvaTransitionsCall, sym::kVaRenderTransitions, nullptr},
                   {sym::kRvaFogCall, sym::kVaRenderFog, nullptr},
                   {sym::kRvaPostRenderCall, sym::kVaPostRender, nullptr}};
struct Cb {
  CompositeFn fn;
  int order;
  bool faulted;
};
Cb g_cbs[6] = {};
int g_cb_n = 0;
Cb g_floor[8] = {};
int g_floor_n = 0;
bool g_sites_installed = false, g_floor_installed = false;
bool g_armed = false, g_floor_armed = false;

void CallCb(uint64_t p) { reinterpret_cast<Cb*>(p)->fn(); }

void RunList(Cb* list, int n, const char* what) {
  static uint64_t calls = 0;
  ++calls;
  perf::Scope timed(what[0] == 'c' ? "world composite (lighting, statusfx)" : "floor draws (gore, ground effects)");
  for (int i = 0; i < n; ++i) {
    if (list[i].faulted) continue;
    uint32_t code = 0;
    const bool inject = FaultWanted(what, i, calls);
    if (!GuardedCall(inject ? &InjectedFault : &CallCb, reinterpret_cast<uint64_t>(&list[i]), &code)) {
      list[i].faulted = true;
      Log("gl_world: %s callback %d faulted (%08X); it is off for this session", what, i, code);
    }
  }
}

CompositeFn g_before = nullptr;

void RunComposite() {
  if (g_before) g_before();
  if (!g_armed || !g_cb_n) return;
  g_armed = false;
  RunList(g_cbs, g_cb_n, "composite");
}

// Each detour forwards up to four integer arguments unchanged (x64: rcx, rdx, r8, r9).
template <int I>
uint64_t __fastcall Detour(uint64_t a, uint64_t b, uint64_t c, uint64_t d) {
  RunComposite();
  return g_sites[I].original(a, b, c, d);
}
void* const kDetours[4] = {reinterpret_cast<void*>(&Detour<0>), reinterpret_cast<void*>(&Detour<1>),
                           reinterpret_cast<void*>(&Detour<2>), reinterpret_cast<void*>(&Detour<3>)};

const sym::Symbol* Find(uint32_t rva) {
  for (const auto& s : sym::kAll)
    if (s.rva == rva) return &s;
  return nullptr;
}

// --- BAM contact shadows -----------------------------------------------------------------------------
}  // namespace

namespace {
bool g_shadows_hidden = false;
}

bool HideBamShadows() {
  if (g_shadows_hidden) return true;
  const uint32_t rvas[] = {sym::kRvaShadowKeepFx, sym::kRvaShadowKeep3d, sym::kRvaShadowKeepRanged,
                           sym::kRvaShadowKeepFade};
  for (uint32_t r : rvas) {
    const sym::Symbol* s = Find(r);
    if (!s || !CheckSymbol(*s)) return false;
  }
  static const uint8_t kNop2[] = {0x66, 0x90};  // jnz skip -> nop: palette entry 1 always cleared
  bool ok = true;
  for (uint32_t r : rvas) ok = PatchCode(*Find(r), kNop2, sizeof kNop2) && ok;
  g_shadows_hidden = ok;
  return ok;
}

void ShowBamShadows() {
  if (!g_shadows_hidden) return;
  g_shadows_hidden = false;
  for (uint32_t r : {sym::kRvaShadowKeepFx, sym::kRvaShadowKeep3d, sym::kRvaShadowKeepRanged, sym::kRvaShadowKeepFade})
    RestoreCode(*Find(r), 2);
}

namespace {
std::unordered_map<std::string, lighting::BamShadow> g_shadow_table;
uint64_t g_shadow_draws = 0;
}  // namespace

bool SetBamShadowTable(std::unordered_map<std::string, lighting::BamShadow> table) {
  const sym::Symbol* s = Find(sym::kRvaTempPalLea);
  if (!s || !CheckSymbol(*s)) return false;
  g_shadow_table = std::move(table);
  return true;
}
uint64_t BamShadowDraws() { return g_shadow_draws; }

namespace {
// --- glow gather -------------------------------------------------------------------------------------
constexpr int kMaxGlow = 256;
EngineGlowDraw g_glow[kMaxGlow];
int g_glow_n = 0, g_glow_dropped = 0;
uint64_t g_cell = 0;  // CVidCell of the Render3d / FXRender3d being run (0 outside)
uint32_t g_cell_flags = 0;  // its draw flags (palette realize: 0x10000 = the global tint)
// Effects draw in two steps: CInfinity::FXRender(cell) -> CVidCell::FXRender3d into the FX surface, then
// CInfinity::FXBltFrom -> CVidMode::FXBltToBack -> RenderTexture without a cell (lin 3A86D0, 681150).
// The last FX cell is the one that surface holds.
uint64_t g_fx_cell = 0;

using RenderTextureFn = uint64_t(__fastcall*)(int, int, const int*, uint64_t, const int*, const int*, uint32_t);
using Cell10Fn = uint64_t(__fastcall*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t,
                                       uint64_t, uint64_t, uint64_t);
RenderTextureFn g_render_texture = nullptr;
Cell10Fn g_render3d = nullptr, g_fx_render3d = nullptr;

// Cells drawn into the FX surface since the last cell-less RenderTexture (the blit of that surface).
struct FxCell {
  char res[9];
  uint16_t cyc, frm;
  uint64_t cell;
  int x, y;          // draw point in the surface (FXRender3d x, y)
  int w, h, cx, cy;  // frame header (0 when unreadable)
  uint32_t flags;
};
constexpr int kMaxFxCells = 32;
FxCell g_fx_cells[kMaxFxCells];
int g_fx_n = 0;
uint64_t g_fx_blits = 0, g_fx_pure = 0, g_fx_soft = 0, g_fx_cells_seen = 0;
// Sprite buffer: creature draws of this frame.
constexpr int kMaxSprites = 96;
EngineSpriteDraw g_sprites[kMaxSprites];
int g_sprite_n = 0;
// The last completed frame's list: readers outside the world pass (the Lua tick runs after the per-frame
// reset in ArmWorldComposite) match against it, together with the occlusion map snapshot of the same frame.
EngineSpriteDraw g_sprite_snap[kMaxSprites];
int g_sprite_snap_n = 0;
// The world pass offset of that frame: WorldPassOffset reads the engine's area object, which is only set
// during a pass (0 between frames), so the snapshot pair needs its own copy, taken at the captures.
float g_blit_ox = 0, g_blit_oy = 0, g_world_ox_snap = 0, g_world_oy_snap = 0;
float g_blit_st[4] = {};  // the world matrix of those blits, for the same readers (only valid mid-pass)
SpriteWantFn g_sprite_want = nullptr;
CaptureBeginFn g_cov_begin = nullptr;
CaptureEndFn g_cov_end = nullptr;
ReplaceWantFn g_rep_want = nullptr, g_rep_want_fx = nullptr;
ReplaceLayersFn g_rep_layers = nullptr;
CaptureBeginFn g_rep_begin = nullptr;
ReplaceEndFn g_rep_end = nullptr;
MarkWantFn g_mark_want = nullptr;
CaptureBeginFn g_mark_begin = nullptr;
CaptureEndFn g_mark_end = nullptr;
BodyWantFn g_body_want = nullptr;
CaptureBeginFn g_body_begin = nullptr;
BodyDrawFn g_body_draw = nullptr;

void ReadFrameHeader(uint64_t cell, FxCell* f) {
  const uint64_t hdr = R<uint64_t>(cell + sym::kOffCellFrameHdr);
  if (!hdr || !PlausiblePtr(hdr)) return;
  f->w = R<uint16_t>(hdr);
  f->h = R<uint16_t>(hdr + 2);
  f->cx = R<int16_t>(hdr + 4);
  f->cy = R<int16_t>(hdr + 6);
}

EngineGlowDraw* NewGlow() {
  if (g_glow_n >= kMaxGlow) {
    ++g_glow_dropped;
    return nullptr;
  }
  EngineGlowDraw& d = g_glow[g_glow_n++];
  d = {};
  d.tint = FloorLightTint();
  return &d;
}

void Gather(int x, int y, const int* frame, uint32_t flags) {
  if (!g_armed || !WorldPassArea() || !frame) return;
  EngineGlowDraw* dp = NewGlow();
  if (!dp) return;
  EngineGlowDraw& d = *dp;
  d.x = x + frame[0];
  d.y = y + frame[1];
  d.w = frame[2] - frame[0];
  d.h = frame[3] - frame[1];
  d.anchor_x = d.x + d.w / 2;
  d.anchor_y = d.y + d.h;
  d.flags = flags;
  d.resref[0] = 0;
  d.cycle = d.frame = 0;
  const uint64_t cell = g_cell ? g_cell : g_fx_cell;
  if (cell && PlausiblePtr(cell)) {
    for (int i = 0; i < 8; ++i) d.resref[i] = R<char>(cell + sym::kOffCellResRef + i);
    d.resref[8] = 0;
    d.cycle = R<uint16_t>(cell + sym::kOffCellSeq);
    d.frame = R<uint16_t>(cell + sym::kOffCellFrame);
  }
}

EmitFn g_emit_fn = nullptr;
EmisBeginFn g_cap_begin = nullptr;
CaptureEndFn g_cap_end = nullptr;
FxMaskBeginFn g_fxm_begin = nullptr;
CaptureEndFn g_fxm_end = nullptr;

// Probe counters (GlowStats): every RenderTexture call, those inside the armed world pass, OR of their flags.
uint64_t g_rt_calls = 0, g_rt_world = 0, g_r3d_calls = 0;
uint32_t g_rt_flags_or = 0;

// Draw trace (probe TraceDraws): logs each distinct (path, resref, flags) of cells whose resref starts with
// the prefix, up to 96 lines.
char g_trace[64] = {};
int g_trace_lines = 0;
struct TraceKey {
  char path, res[9];
  uint32_t flags, colour;
};
TraceKey g_trace_seen[96];

void ReadRes(uint64_t cell, char out[9]) {
  out[0] = 0;
  if (!cell || !PlausiblePtr(cell)) return;
  for (int i = 0; i < 8; ++i) out[i] = R<char>(cell + sym::kOffCellResRef + i);
  out[8] = 0;
}

void Trace(char path, uint64_t cell, uint32_t flags, int w, int h) {
  if (!g_trace[0] || g_trace_lines >= 96) return;
  char res[9];
  ReadRes(cell, res);
  if (strcmp(g_trace, "*") != 0) {  // one prefix, or several split by commas ("A0,SP2")
    bool hit = false;
    for (const char* p = g_trace; *p && !hit;) {
      const char* e = strchr(p, ',');
      const size_t n = e ? size_t(e - p) : strlen(p);
      hit = n > 0 && plat::CompareNoCase(res, p, n) == 0;
      p = e ? e + 1 : p + n;
    }
    if (!hit) return;
  }
  const uint32_t colour = R<uint32_t>(sym::kVaDrawColor);
  for (int i = 0; i < g_trace_lines; ++i)
    if (g_trace_seen[i].path == path && g_trace_seen[i].flags == flags && g_trace_seen[i].colour == colour &&
        !strcmp(g_trace_seen[i].res, res))
      return;
  TraceKey& k = g_trace_seen[g_trace_lines++];
  k.path = path;
  k.flags = flags;
  k.colour = colour;
  memcpy(k.res, res, 9);
  Log("lighting: trace %c %-8s seq %u frame %u flags %08X colour %08X %dx%d world %d", path, res,
      cell ? R<uint16_t>(cell + sym::kOffCellSeq) : 0, cell ? R<uint16_t>(cell + sym::kOffCellFrame) : 0, flags,
      colour, w,
      h, (g_armed && WorldPassArea()) ? 1 : 0);
}

// Scratch-surface region of the quad being drawn (symbols.h kVaScratch): both surfaces' [2]/[3].
struct ScratchRegion {
  int v[4];
};
// The base is read from the engine's own `lea` at install, not folded from a constant. MSVC 17.x at /O2
// vectorises a write to a *constant* address into four MOVD stores, and MOVD cannot carry a 64-bit
// absolute displacement: the shipped build folded all four to disp32 = 0 and every HD sprite
// replacement died writing to address 0 (pst_forever.dll+0x95343, right after the batch flush below).
// A base computed at run time keeps the address in a register, whatever the optimiser does.
uint64_t g_scratch = 0;  // scratch surface base; 0 until InstallGlowGather checked the reference

ScratchRegion ReadScratch() {
  ScratchRegion r = {};
  if (!g_scratch) return r;
  for (int i = 0; i < 2; ++i) {
    r.v[2 * i] = R<int>(g_scratch + i * sym::kScratchStride + sym::kOffScratchX);
    r.v[2 * i + 1] = R<int>(g_scratch + i * sym::kScratchStride + sym::kOffScratchY);
  }
  return r;
}
void WriteScratch(const ScratchRegion& r) {
  if (!g_scratch) return;
  for (int i = 0; i < 2; ++i) {
    *reinterpret_cast<int*>(g_scratch + i * sym::kScratchStride + sym::kOffScratchX) = r.v[2 * i];
    *reinterpret_cast<int*>(g_scratch + i * sym::kScratchStride + sym::kOffScratchY) = r.v[2 * i + 1];
  }
}
bool g_scratch_ok = false;  // the scratch reference checked (InstallGlowGather); no re-draws without it
int g_rep_trace = 0;  // probe (SetReplaceTrace): replacement draws left to log with the scratch surface's dwords
uint64_t g_tex_state = 0;  // the draw state dword (symbols.h kVaTexState), read out of the flush's own `mov` at install
uint64_t g_tex_kept = 0;   // probe: re-draws whose texture field the flush had moved to the other surface

uint32_t TexField() { return g_tex_state ? R<uint32_t>(g_tex_state) & sym::kTexStateMask : 0; }
// After our extra flush, the quad we queue again must sample the surface its cell was decoded into (symbols.h
// kTexStateReadBytes): the field as the engine had it when it asked for this quad.
bool g_tex_fix = true;  // probe: SetTexFieldFix(false) = the old re-draw (test toggle check)
void PutTexField(uint32_t field) {
  if (!g_tex_state || !g_tex_fix) return;
  const uint32_t v = R<uint32_t>(g_tex_state);
  if ((v & sym::kTexStateMask) == field) return;
  *reinterpret_cast<uint32_t*>(g_tex_state) = (v & ~sym::kTexStateMask) | field;
  ++g_tex_kept;
}
// The outline the engine's shader would draw round the quad being queued (symbols.h kToneMask). Addresses are read out of
// the flush's own instructions at install.
uint64_t g_select_colors = 0, g_blur_amount = 0;  // 0 = not found: outlines stay the engine's
bool g_outline_fix = true;                        // probe: SetOutlineFix
void ReadOutline(EngineSpriteDraw* d) {
  d->outline = kOutlineNone;
  if (!g_outline_fix || !g_tex_state || !g_select_colors || !g_blur_amount) return;
  const uint32_t slot = R<uint32_t>(g_tex_state) & sym::kToneSlotMask;
  if (slot == sym::kToneSprite) {
    d->outline = kOutlineRim;
    d->outline_blur = R<float>(g_blur_amount);
    for (int i = 0; i < 2; ++i) d->outline_step[i] = 0.0005f * float(R<int>(g_scratch + 4ull * uint64_t(i)));  // width, height
  } else if (slot == sym::kToneSelect) {
    d->outline = kOutlineHighlight;
    const uint64_t c = g_select_colors + uint64_t(sym::kSelectColorSize) * (R<uint32_t>(g_tex_state + 4) & 7u);
    for (int i = 0; i < 4; ++i) d->outline_rgba[i] = R<float>(c + 4ull * uint64_t(i));
  }
}
void PutTone(uint32_t bits) {
  const uint32_t v = R<uint32_t>(g_tex_state);
  *reinterpret_cast<uint32_t*>(g_tex_state) = (v & ~sym::kToneMask) | (bits & sym::kToneMask);
}
std::string ScratchDump() {
  std::string s;
  if (!g_scratch) return s;
  char b[16];
  for (int i = 0; i < 2; ++i) {
    s += i ? " | " : "";
    for (int k = 0; k < 12; ++k) {  // [10] = the surface's texture id
      snprintf(b, sizeof b, "%s%d", k ? "," : "", R<int>(g_scratch + i * sym::kScratchStride + 4 * k));
      s += b;
    }
  }
  return s;
}

void GatherFxCell(int x, int y, const int* frame, const FxCell& c, uint32_t flags, bool pure) {
  EngineGlowDraw* d = NewGlow();
  if (!d) return;
  FxCellRect(x, frame[0], frame[2], c.x, c.w, c.cx, (flags & 0x10u) != 0, &d->anchor_x, &d->x);
  d->anchor_y = y + c.y;
  d->y = d->anchor_y - c.cy;
  d->w = c.w;
  d->h = c.h;
  d->flags = flags | c.flags;
  memcpy(d->resref, c.res, 9);
  d->cycle = c.cyc;
  d->frame = c.frm;
  d->from_fx = 1;
  d->pure = pure ? 1 : 0;
}

uint64_t __fastcall RenderTextureDetour(int x, int y, const int* frame, uint64_t size, const int* clip,
                                        const int* clip2, uint32_t flags) {
  ++g_rt_calls;
  const ScratchRegion region = ReadScratch();  // the region this quad samples (a flush resets it)
  const uint32_t tex = TexField();             // and its surface's texture (a flush can move it to the other one)
  const bool world = g_armed && WorldPassArea();
  if (world) {
    ++g_rt_world;
    g_rt_flags_or |= flags;
  }
  if (g_trace[0] && frame)
    Trace(g_cell ? 'R' : 'F', g_cell ? g_cell : g_fx_cell, flags, frame[2] - frame[0], frame[3] - frame[1]);
  int emit = 0;
  bool pure = false;
  const bool fx_blit = !g_cell && g_fx_n > 0;
  if (world && frame && g_emit_fn) {
    if (fx_blit) {
      // Judge each cell of the FX surface: pure effect blits are drawn and captured per pixel.
      int emit_cells = 0, pixel_cells = 0, soft_cells = 0, whole_cells = 0, e[kMaxFxCells];
      for (int i = 0; i < g_fx_n; ++i) {
        const FxCell& c = g_fx_cells[i];
        e[i] = c.res[0] ? g_emit_fn(c.res, c.cyc, c.frm, flags) : 0;
        if (e[i] & 3) ++emit_cells;
        if (e[i] & 1) ++pixel_cells;
        if (e[i] & 4) ++soft_cells;
        if (e[i] & 8) ++whole_cells;
      }
      pure = pixel_cells == g_fx_n;  // light-only cells (Ignus' hand light) never make a pixel capture
      ++g_fx_blits;
      g_fx_cells_seen += uint64_t(g_fx_n);
      if (pure) ++g_fx_pure;
      for (int i = 0; i < g_fx_n; ++i)
        if (e[i] & 3) {
          FxCell c = g_fx_cells[i];
          if (c.w <= 0) {  // no header: the blit rect, anchored at its bottom centre
            c.w = frame[2] - frame[0];
            c.h = frame[3] - frame[1];
            c.cx = c.x - frame[0];
            c.cy = c.y - frame[1];
          }
          GatherFxCell(x, y, frame, c, flags, pure);
        }
      if (pure) {
        emit = 1;
        if (soft_cells == g_fx_n) emit |= 4;
        if (whole_cells == g_fx_n) emit |= 8;
      } else if (emit_cells) {
        emit = 2;  // a creature composite: lights per emitting cell, no pixels
      }
    } else {
      const uint64_t cell = g_cell ? g_cell : g_fx_cell;
      char res[9];
      ReadRes(cell, res);
      const uint16_t cyc = res[0] ? R<uint16_t>(cell + sym::kOffCellSeq) : 0;
      const uint16_t frm = res[0] ? R<uint16_t>(cell + sym::kOffCellFrame) : 0;
      emit = g_emit_fn(res, cyc, frm, flags);
      if (emit) Gather(x, y, frame, flags);
    }
  }
  // A body that looks different (stone, ice, char) or is gone.
  bool shade = false;
  if (world && frame && fx_blit && g_body_want && g_scratch_ok && (!(emit & 1) || (emit & 8)) && !(flags & (0x208u | 0x20000000u))) {
    bool known = false;
    const int32_t who = RenderingSprite(&known);
    if (known && who != -1) {
      const FxCell& c = g_fx_cells[0];
      const int blit[4] = {x + frame[0], y + frame[1], x + frame[2], y + frame[3]};
      int ax = 0, left = 0;
      FxCellRect(x, frame[0], frame[2], c.x, c.w, c.cx, (flags & 0x10u) != 0, &ax, &left);
      const BodyLook look = g_body_want(who, blit, ax, y + c.y);
      if (look == BodyLook::kHide) {
        // It keeps its place in the draw order, without a pixel in the map: what flies off it stays behind whoever is in front.
        if (OcclusionWanted() && OcclusionReady()) OcclusionSlotFor(who);
        g_fx_n = 0;
        return 1;
      }
      shade = look == BodyLook::kShade;
    }
  }
  // Sprite buffer: a creature (its cells are no effects and have depth files: CreatureCells). A self-lit one
  // (emit 8: Ignus) is only listed, for the shadow of his body: his pixels are in the emissive capture (his HD
  // picture, when he has one, is what that capture covers).
  bool sprite = false;
  int body = -1, body_n = 0;  // the creature's own entry in g_sprites; body_n = with the weapon layers after it
  if (world && frame && fx_blit && g_sprite_want && (g_fx_n == 1 ? !(emit & 1) || (emit & 8) : emit == 0 || (emit & 8))) {
    int cells[kMaxFxCells];
    const int layers = CreatureCells(g_fx_cells, g_fx_n, [](const FxCell& c) { return g_sprite_want(c.res); }, cells);
    for (int i = 0; i < layers && g_sprite_n < kMaxSprites; ++i) {
      const FxCell& c = g_fx_cells[cells[i]];
      if (i == 0) body = g_sprite_n;
      EngineSpriteDraw& sd = g_sprites[g_sprite_n++];
      sd.layer = i > 0 ? 1 : 0;
      ++body_n;
      memcpy(sd.resref, c.res, 9);
      sd.cycle = c.cyc;
      sd.frame = c.frm;
      sd.mirror = (flags & 0x10u) ? 1 : 0;
      // The frame header can be unloaded for still frames (+0x128 null): the module takes the frame size
      // and centre from the depth file, the anchor is enough here.
      FxCellRect(x, frame[0], frame[2], c.x, c.w, c.cx, sd.mirror != 0, &sd.anchor_x, &sd.x);
      sd.anchor_y = y + c.y;
      sd.y = sd.anchor_y - c.cy;
      sd.w = c.w;
      sd.h = c.h;
      sd.hd = 0;
      sd.self_lit = (emit & 8) ? 1 : 0;
      sprite = !sd.self_lit;
      // The transform these blits used (matrix and offset), for the readers between frames: the engine's
      // own copies are only valid during the pass.
      WorldMatrix(g_blit_st);
      WorldPassOffset(&g_blit_ox, &g_blit_oy);
    }
  }
  // Sprite replacement: the first cell of a creature blit the module wants (HD sprites).
  bool replace = false;
  EngineSpriteDraw rep_cell = {};
  const bool ask_fx = g_rep_want_fx && g_fx_n == 1 && !(flags & 0x20000020u);  // not multiply, not upside down
  const bool ask_body = g_rep_want && WantsSpriteBody(emit, flags);
  if (world && frame && fx_blit && (ask_fx || ask_body) && g_scratch_ok) {
    auto to_draw = [&](FxCell c) {
      rep_cell.header = c.w > 0 ? 1 : 0;
      if (c.w <= 0) {  // frame header not loaded (still frames): the blit rect, as GatherFxCell
        c.w = frame[2] - frame[0];
        c.h = frame[3] - frame[1];
        c.cx = c.x - frame[0];
        c.cy = c.y - frame[1];
      }
      memcpy(rep_cell.resref, c.res, 9);
      rep_cell.cycle = c.cyc;
      rep_cell.frame = c.frm;
      rep_cell.cell = c.cell;
      rep_cell.mirror = (flags & 0x10u) ? 1 : 0;
      FxCellRect(x, frame[0], frame[2], c.x, c.w, c.cx, rep_cell.mirror != 0, &rep_cell.anchor_x, &rep_cell.x);
      rep_cell.anchor_y = y + c.y;
      rep_cell.y = rep_cell.anchor_y - c.cy;
      rep_cell.w = c.w;
      rep_cell.h = c.h;
    };
    int order[kMaxFxCells];
    Layers layers = Layers::kNotMine;
    const int pieces = ask_body && g_rep_layers && g_fx_n > 1 ? LayerOrder(g_fx_cells, g_fx_n, order) : 0;
    if (pieces > 1) {
      EngineSpriteDraw cells[kMaxFxCells];
      for (int i = 0; i < pieces; ++i) {
        to_draw(g_fx_cells[order[i]]);
        cells[i] = rep_cell;
      }
      layers = g_rep_layers(cells, pieces);
      replace = layers == Layers::kReplace;
      if (replace) to_draw(g_fx_cells[0]);  // the body: its feet and mirroring are the whole creature's
    }
    for (int i = 0; i < g_fx_n && !replace && layers == Layers::kNotMine; ++i) {
      if (!g_fx_cells[i].res[0]) continue;
      to_draw(g_fx_cells[i]);
      rep_cell.fx = ask_fx && g_rep_want_fx(rep_cell) ? 1 : 0;
      replace = rep_cell.fx || (ask_body && g_rep_want(rep_cell));
    }
  }
  // Effect mask: a draw the engine made without its global tint (an FX blit when no cell in it is tinted).
  bool untinted = false;
  if (world && frame && g_fxm_begin) {
    if (fx_blit) {
      untinted = true;
      for (int i = 0; i < g_fx_n && untinted; ++i) untinted = lighting::UntintedCell(g_fx_cells[i].flags);
    } else if (g_cell) {
      untinted = lighting::UntintedCell(g_cell_flags);
    }
  }
  // A creature the module marks: its first cell's draw point is the feet.
  bool mark = false;
  if (world && frame && fx_blit && g_mark_want && g_scratch_ok && !rep_cell.fx && (!(emit & 1) || (emit & 8)) &&
      !(flags & (0x208u | 0x20000000u))) {
    const FxCell& c = g_fx_cells[0];
    const int blit[4] = {x + frame[0], y + frame[1], x + frame[2], y + frame[3]};
    int ax = 0, left = 0;
    FxCellRect(x, frame[0], frame[2], c.x, c.w, c.cx, (flags & 0x10u) != 0, &ax, &left);
    mark = g_mark_want(ax, y + c.y, blit);
  }
  if (fx_blit) g_fx_n = 0;  // the surface has been blitted; the next FXRender3d starts a new one
  const bool additive = (flags & 0x208u) && !(flags & 0x20000000u);
  const bool multiply = (flags & 0x20000000u) != 0;
  uint32_t draw_flags = flags;
  // Soften: a normal-alpha HD effect uses the screen blend (engine flag 8: 1-DST, ONE), so its dark parts let the scene
  // through instead of painting over it. The light it adds stays colour * opacity, as the normal blend has it: the module
  // does that (rep_cell.soft). The engine's own shader cannot (it would add the whole colour, and a half bright halo came
  // out twice as bright: a white blob round Spiritual Hammer), so what the engine draws itself keeps its own blend.
  if ((emit & 4) && !additive && !multiply && pure && replace && rep_cell.fx) {
    draw_flags |= 8u;
    rep_cell.soft = 1;
    ++g_fx_soft;
  }
  uint64_t r = 0;
  ScratchRegion shade_after = {};
  if (shade) {
    EngineFlushBatch();  // what is queued lands in the world first
    shade = g_body_begin();
    shade_after = ReadScratch();
    WriteScratch(region);
    PutTexField(tex);
  }
  ScratchRegion rep_after = {};
  int rep_blit[4] = {};
  if (replace) {
    rep_blit[0] = x + frame[0];
    rep_blit[1] = y + frame[1];
    rep_blit[2] = x + frame[2];
    rep_blit[3] = y + frame[3];
  }
  const bool trace = replace && g_rep_trace > 0;
  std::string tr;
  if (trace) {
    --g_rep_trace;
    tr = "entry " + ScratchDump() + " tex " + std::to_string(tex >> 21);
  }
  if (replace) {
    EngineFlushBatch();  // what the engine queued before this creature lands first
    if (trace) tr += "; flushed " + ScratchDump() + " tex " + std::to_string(TexField() >> 21);
    replace = g_rep_begin();
    if (!replace && rep_cell.soft) draw_flags = flags;
    rep_after = ReadScratch();
    WriteScratch(region);  // the flush reset the quad's region
    PutTexField(tex);      // and may have left the other surface's texture current
    if (replace && !rep_cell.fx) ReadOutline(&rep_cell);
  }
  constexpr uint32_t kBlendBits = 0x208u | 0x20000000u;
  // Creatures go into the module's buffer with the normal blend, effects with the screen blend: over nothing that
  // leaves their colour and alpha exactly as the engine's shader gave them (SRC_ALPHA would multiply them).
  const uint32_t to_buffer = (draw_flags & ~kBlendBits) | (rep_cell.fx || (shade && !replace) ? 8u : 0u);
  const uint32_t tone = rep_cell.outline ? R<uint32_t>(g_tex_state) : 0;
  if (rep_cell.outline) PutTone(0);  // the plain shader: the module draws the outline
  r = g_render_texture(x, y, frame, size, clip, clip2, replace || shade ? to_buffer : draw_flags);
  if (rep_cell.outline) PutTone(tone);
  if (trace) {
    tr += "; queued " + ScratchDump();
    Log("gl_world: replace %s %u/%u at %d,%d frame %d,%d..%d,%d: %s", rep_cell.resref, rep_cell.cycle, rep_cell.frame, x, y, frame[0], frame[1],
        frame[2], frame[3], tr.c_str());
  }
  if (replace) {
    EngineFlushBatch();
    WriteScratch(rep_after);
    g_rep_end(rep_cell, rep_blit, false, draw_flags);
    for (int i = 0; sprite && i < body_n; ++i) g_sprites[body + i].hd = 1;
  }
  if (shade) {
    EngineFlushBatch();
    WriteScratch(shade_after);
    g_body_draw(false, !replace);
  }
  // Each re-draw: the engine's batch is flushed so each copy lands in its own target, then the quad's
  // scratch region is put back (the flush reset it to 0,0, which holds another object) for the copy.
  auto redraw = [&](bool begun, uint32_t f, CaptureEndFn end, bool hd = false) {
    if (!begun) return;
    if (shade) {
      g_body_draw(true, !replace);
      end();
      return;
    }
    if (replace && (rep_cell.fx || hd)) {  // an effect's copies, and a self-lit creature's whole cover, are the HD image too
      g_rep_end(rep_cell, rep_blit, true, f);
      end();
      return;
    }
    const ScratchRegion after = ReadScratch();
    WriteScratch(region);
    PutTexField(tex);
    g_render_texture(x, y, frame, size, clip, clip2, f);
    EngineFlushBatch();
    WriteScratch(after);
    end();
  };
  if (untinted && g_scratch_ok) {
    const int kind = lighting::FxMaskKind(flags, (draw_flags & 8u) && !(flags & 8u));
    if (kind) {
      EngineFlushBatch();
      redraw(g_fxm_begin(kind), draw_flags, g_fxm_end);
    }
  }
  // Emissive capture: the same quad again, normal blend (premultiplied over black), into the module's
  // buffer. Normal-blend blits of the FX surface that hold a creature (CInfinity::FXRender per object then
  // one FXBltToBack) are composites: re-drawing one would capture the creature too. Those give lights per
  // emitting cell (gathered above) but no pixels; additive blits, pure-effect blits and draws with
  // their own cell (Render3d) are effect pixels only. A whole self-lit creature (emit 8: Ignus) is the one
  // replaced creature whose capture is his HD picture too: the composite shows the scene's pixels of him
  // unlit and takes this buffer's alpha as his cover, so both have to be the same picture.
  if (sprite && g_cov_begin && g_scratch_ok) {  // coverage: the creature's pixels as drawn (wall clipping included)
    EngineFlushBatch();
    if (!replace || shade) {
      redraw(g_cov_begin(), flags & ~(0x208u | 0x20000000u), g_cov_end);
    } else if (g_cov_begin()) {
      g_rep_end(rep_cell, rep_blit, true, 0);
      g_cov_end();
    }
  }
  // Occlusion map (issue #2): the creature's own pixels, then its draw slot where those pixels are
  // opaque, so particle effects can stay behind a creature the engine drew in front of them. Same
  // re-draw as the coverage capture (normal blend, wall clipping included), into our own scratch target.
  // Any creature counts (inside CGameSprite::Render): a burning one, one with no depth file, and with the lighting off.
  if (world && frame && fx_blit && g_scratch_ok && OcclusionWanted() && OcclusionReady()) {
    bool known = false;
    const int32_t who = RenderingSprite(&known);
    int slot = sprite && body < 254 ? body : -1;
    if (known) {
      const bool mine = who != -1 && !rep_cell.fx && (!(emit & 1) || (emit & 8)) && !(flags & (0x208u | 0x20000000u));
      slot = mine ? OcclusionSlotFor(who) : -1;
    }
    WorldMatrix(g_blit_st);  // for the probes between frames, also with no creature list (lighting off)
    WorldPassOffset(&g_blit_ox, &g_blit_oy);
    EngineFlushBatch();
    if (slot >= 0 && OcclusionBegin(slot, x + frame[0], y + frame[1], x + frame[2], y + frame[3]))
      redraw(true, flags & ~(0x208u | 0x20000000u), OcclusionIdPass);
  }
  if (mark) {
    EngineFlushBatch();
    if (!replace || shade) {
      redraw(g_mark_begin(), flags, g_mark_end);
    } else if (g_mark_begin()) {
      g_rep_end(rep_cell, rep_blit, true, 0);
      g_mark_end();
    }
  }
  if ((emit & 1) && g_cap_begin && g_scratch_ok && (additive || g_cell || pure)) {
    EngineFlushBatch();
    redraw(g_cap_begin((emit & 8) != 0), flags & ~(0x208u | 0x20000000u), g_cap_end, (emit & 8) != 0);
  }
  return r;
}

#ifdef PSTF_LINUX_GAME
// CVidMode::FXBltToBack (creatures, effects) calls a second CVidCell::RenderTexture with one clip rect. On Windows it is a wrapper that
// passes that rect twice, so we do the same and everything goes through the one detour.
uint64_t FxRenderTextureDetour(int x, int y, const int* frame, uint64_t size, const int* clip, uint32_t flags) {
  return RenderTextureDetour(x, y, frame, size, clip, clip, flags);
}
#endif

// Render3d has 9 arguments, FXRender3d 7: forwarding 10 register/stack slots covers both (the extra
// slots are read from the caller's frame and ignored by the callee).
uint64_t __fastcall Render3dDetour(uint64_t c, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5, uint64_t a6,
                                   uint64_t a7, uint64_t a8, uint64_t a9, uint64_t a10) {
  const uint64_t keep = g_cell;
  const uint32_t keep_flags = g_cell_flags;
  g_cell = c;
  g_cell_flags = uint32_t(a8);
  ++g_r3d_calls;
  if (g_trace[0]) Trace('3', c, uint32_t(a8), 0, 0);  // Render3d(x, y, rect, clip, poly, n, flags, alpha)
  const uint64_t r = g_render3d(c, a2, a3, a4, a5, a6, a7, a8, a9, a10);
  g_cell = keep;
  g_cell_flags = keep_flags;
  return r;
}
uint64_t __fastcall FxRender3dDetour(uint64_t c, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5, uint64_t a6,
                                     uint64_t a7, uint64_t a8, uint64_t a9, uint64_t a10) {
  const uint64_t keep = g_cell;
  const uint32_t keep_flags = g_cell_flags;
  g_cell = c;
  g_cell_flags = uint32_t(a6);
  if (g_trace[0]) Trace('X', c, uint32_t(a6), 0, 0);  // FXRender3d(x, y, rect, clip, flags, alpha)
  FxCell* pushed = nullptr;
  if (g_armed && g_fx_n < kMaxFxCells && PlausiblePtr(c)) {
    FxCell& f = g_fx_cells[g_fx_n++];
    pushed = &f;
    f.cell = c;
    ReadRes(c, f.res);
    f.cyc = R<uint16_t>(c + sym::kOffCellSeq);
    f.frm = R<uint16_t>(c + sym::kOffCellFrame);
    f.x = int(a2);
    f.y = int(a3);
    f.flags = uint32_t(a6);
    f.w = f.h = f.cx = f.cy = 0;
    ReadFrameHeader(c, &f);
  }
  if (g_shadows_hidden && !g_shadow_table.empty() && PlausiblePtr(c)) {
    char res[9];
    ReadRes(c, res);
    const auto it = g_shadow_table.find(res);
    if (it != g_shadow_table.end()) {
      lighting::FixShadowPalette(it->second, reinterpret_cast<uint32_t*>(sym::kVaTempPal));
      if (g_shadow_draws++ == 0) Log("lighting: %s: shadow is palette entry %d, hidden there", res, it->second.shadow);
    }
  }
  const uint64_t r = g_fx_render3d(c, a2, a3, a4, a5, a6, a7, a8, a9, a10);
  // The frame header may be loaded lazily inside FXRender3d (vtable +64 when +0x128 is null): retry after.
  if (pushed && pushed->w == 0) ReadFrameHeader(c, pushed);
  g_cell = keep;
  g_cell_flags = keep_flags;
  g_fx_cell = c;
  return r;
}
}  // namespace

bool InstallGlowGather() {
  if (g_render_texture) return true;
  const sym::Symbol* rt = Find(sym::kRvaRenderTexture);
  const sym::Symbol* r3 = Find(sym::kRvaRender3d);
  const sym::Symbol* fx = Find(sym::kRvaFxRender3d);
  const sym::Symbol* bl = Find(sym::kRvaRenderTextureBlend);
  const sym::Symbol* fh = Find(sym::kRvaCellFrameHdrLoad);
  if (!rt || !r3 || !fx || !bl || !fh || !CheckSymbol(*rt) || !CheckSymbol(*r3) || !CheckSymbol(*fx) ||
      !CheckSymbol(*bl) || !CheckSymbol(*fh))
    return false;
  const sym::Symbol* sc = Find(sym::kRvaScratchLea);
  g_scratch_ok = sc && CheckSymbol(*sc);
  // The base is read out of the lea we just verified, so it is a run-time value: MSVC folds a constant
  // destination into MOVD stores that cannot encode it (gl_world.cpp WriteScratch).
#ifdef PSTF_LINUX_GAME  // the engine's own symbols and one block of draw state (F18C40): no reading out of the code needed
  g_scratch = g_scratch_ok ? sym::kVaScratch : 0;
  g_tex_state = g_scratch_ok ? sym::kVaTexState : 0;
  g_select_colors = sym::kVaSelectColors;
  g_blur_amount = sym::kVaBlurAmount;
#else
  const uint64_t site = g_scratch_ok ? sym::kImageBase + sc->rva : 0;
  g_scratch = g_scratch_ok ? sym::LeaTarget(site, R<uint32_t>(site + 3)) : 0;
  const sym::Symbol* ts = Find(sym::kRvaTexStateRead);
  if (g_scratch_ok && ts && CheckSymbol(*ts)) {
    const uint64_t at = sym::kImageBase + ts->rva;  // mov eax, [rip+disp32]: 6 bytes
    g_tex_state = at + 6ull + R<uint32_t>(at + 2);
  } else {
    Log("lighting: draw state reference changed: re-drawn quads keep whatever texture the flush left");
  }
  const sym::Symbol *sel = Find(sym::kRvaSelectColorLea), *blur = Find(sym::kRvaBlurAmountRead);
  if (sel && blur && CheckSymbol(*sel) && CheckSymbol(*blur)) {
    g_select_colors = sym::kImageBase + R<uint32_t>(sym::kImageBase + sel->rva + 4);  // lea r8, [rcx*8+disp32]
    const uint64_t at = sym::kImageBase + blur->rva;                                  // movss xmm1, [rip+disp32]: 8 bytes
    g_blur_amount = at + 8ull + R<uint32_t>(at + 4);
  } else {
    Log("lighting: outline colours not found: sprite outlines and highlights do not follow HD creatures");
  }
#endif
  if (!g_scratch_ok)
    Log("lighting: scratch surface reference changed: no emissive/coverage/mask re-draws");
  else
    Log("lighting: scratch quad at %llX", static_cast<unsigned long long>(g_scratch));
  // Cell hooks first: RenderTexture only reads what they set.
  g_render3d = reinterpret_cast<Cell10Fn>(InlineHook(*r3, sym::kRender3dCopy, reinterpret_cast<void*>(&Render3dDetour)));
  g_fx_render3d =
      reinterpret_cast<Cell10Fn>(InlineHook(*fx, sym::kFxRender3dCopy, reinterpret_cast<void*>(&FxRender3dDetour)));
  if (!g_render3d || !g_fx_render3d) {
    Log("lighting: cell hooks failed (Render3d %d, FXRender3d %d)", g_render3d ? 1 : 0, g_fx_render3d ? 1 : 0);
    return false;
  }
  g_render_texture = reinterpret_cast<RenderTextureFn>(
      InlineHook(*rt, sym::kRenderTextureCopy, reinterpret_cast<void*>(&RenderTextureDetour)));
#ifdef PSTF_LINUX_GAME
  const sym::Symbol* second = Find(sym::kRvaFxRenderTexture);
  if (!second || !CheckSymbol(*second) || !InlineHook(*second, 0, reinterpret_cast<void*>(&FxRenderTextureDetour)))
    Log("lighting: the FX surface's blit is not hooked: creatures and effects keep the engine's look");
#endif
  return g_render_texture != nullptr;
}

const EngineGlowDraw* GlowDraws(int* n) {
  *n = g_glow_n;
  return g_glow;
}

int GlowDrawsDropped() { return g_glow_dropped; }

void SetFxMaskCallbacks(FxMaskBeginFn begin, CaptureEndFn end) {
  g_fxm_begin = begin;
  g_fxm_end = end;
}

void SetSpriteCallbacks(SpriteWantFn want, CaptureBeginFn cov_begin, CaptureEndFn cov_end) {
  g_sprite_want = want;
  g_cov_begin = cov_begin;
  g_cov_end = cov_end;
}

void SetSpriteReplace(ReplaceWantFn want, CaptureBeginFn begin, ReplaceEndFn end) {
  g_rep_want = want;
  g_rep_begin = begin;
  g_rep_end = end;
}

void SetSpriteLayers(ReplaceLayersFn want) { g_rep_layers = want; }

void SetEffectReplace(ReplaceWantFn want) { g_rep_want_fx = want; }

void SetBodyLook(BodyWantFn want, CaptureBeginFn begin, BodyDrawFn draw) {
  g_body_begin = begin;
  g_body_draw = draw;
  g_body_want = begin && draw ? want : nullptr;
}
void SetSpriteMark(MarkWantFn want, CaptureBeginFn begin, CaptureEndFn end) {
  g_mark_want = want;
  g_mark_begin = begin;
  g_mark_end = end;
}

const EngineSpriteDraw* SpriteDraws(int* n) {
  // This frame's list only: a frame with no creature blit is empty. (Handing out the last completed
  // frame's list here instead gave the lighting composite stale draws whenever no creature was in view,
  // e.g. the map scrolled away from the party: their info quads and key shadows stayed on screen at the
  // old screen spots. Readers between frames use SpriteDrawsSnapshot.)
  *n = g_sprite_n;
  return g_sprites;
}

// The last completed frame's list with the offset that pairs with it (the probes read both between
// frames, where WorldPassOffset is 0 and the live list is the one being filled or already reset).
const EngineSpriteDraw* SpriteDrawsSnapshot(int* n, float* ox, float* oy) {
  *n = g_sprite_snap_n;
  *ox = g_world_ox_snap;
  *oy = g_world_oy_snap;
  return g_sprite_snap;
}

void WorldTransformSnapshot(float* st, float* ox, float* oy) {
  memcpy(st, g_blit_st, 4 * sizeof(float));
  *ox = g_world_ox_snap;
  *oy = g_world_oy_snap;
}

void FxSurfaceStats(uint64_t* blits, uint64_t* pure, uint64_t* softened, uint64_t* cells) {
  *blits = g_fx_blits;
  *pure = g_fx_pure;
  *softened = g_fx_soft;
  *cells = g_fx_cells_seen;
}

void SetReplaceTrace(int n) { g_rep_trace = n; }
uint64_t TexFieldFixes() { return g_tex_kept; }
void SetOutlineFix(bool on) { g_outline_fix = on; }
void SetTexFieldFix(bool on) { g_tex_fix = on; }

void ScratchQuad(uint64_t* base, int xy[4]) {
  *base = g_scratch;
  const ScratchRegion r = ReadScratch();
  for (int i = 0; i < 4; ++i) xy[i] = r.v[i];
}

void SetEmissiveCallbacks(EmitFn emit, EmisBeginFn begin, CaptureEndFn end) {
  g_emit_fn = emit;
  g_cap_begin = begin;
  g_cap_end = end;
}

void TraceDraws(const char* prefix) {
  size_t n = 0;
  for (; prefix && prefix[n] && n < sizeof(g_trace) - 1; ++n) g_trace[n] = prefix[n];
  g_trace[n] = 0;
  g_trace_lines = 0;
  Log("lighting: tracing draws of '%s'", g_trace);
}

void GlowStats(uint64_t* rt_calls, uint64_t* rt_world, uint64_t* render3d, uint32_t* flags_or) {
  *rt_calls = g_rt_calls;
  *rt_world = g_rt_world;
  *render3d = g_r3d_calls;
  *flags_or = g_rt_flags_or;
}

std::string LoadGl(Gl* g) {
  std::string miss;
#define L(member, name) \
  if (!Get(&g->member, name)) miss += std::string(miss.empty() ? "" : " ") + name;
  L(GetIntegerv, "glGetIntegerv") L(GetFloatv, "glGetFloatv") L(IsEnabled, "glIsEnabled") L(Enable, "glEnable")
  L(Disable, "glDisable") L(BindTexture, "glBindTexture") L(GenTextures, "glGenTextures")
  L(DeleteTextures, "glDeleteTextures") L(TexImage2D, "glTexImage2D") L(TexParameteri, "glTexParameteri")
  L(CopyTexSubImage2D, "glCopyTexSubImage2D") L(Viewport, "glViewport") L(BlendFunc, "glBlendFunc")
  L(ClearColor, "glClearColor") L(Clear, "glClear") L(Begin, "glBegin") L(End, "glEnd") L(Vertex2f, "glVertex2f") L(Color4f, "glColor4f") L(TexCoord2f, "glTexCoord2f") L(TexCoord4f, "glTexCoord4f")
  L(ReadPixels, "glReadPixels") L(PixelStorei, "glPixelStorei") L(ReadBuffer, "glReadBuffer") L(ColorMask, "glColorMask")
  L(GetString, "glGetString") L(GetError, "glGetError")
  L(ActiveTexture, "glActiveTexture") L(UseProgram, "glUseProgram") L(CreateShader, "glCreateShader")
  L(ShaderSource, "glShaderSource") L(CompileShader, "glCompileShader") L(GetShaderiv, "glGetShaderiv")
  L(GetShaderInfoLog, "glGetShaderInfoLog") L(DeleteShader, "glDeleteShader") L(CreateProgram, "glCreateProgram")
  L(AttachShader, "glAttachShader") L(LinkProgram, "glLinkProgram") L(GetProgramiv, "glGetProgramiv")
  L(GetProgramInfoLog, "glGetProgramInfoLog") L(GetUniformLocation, "glGetUniformLocation")
  L(Uniform1i, "glUniform1i") L(Uniform1f, "glUniform1f") L(Uniform2f, "glUniform2f") L(Uniform3f, "glUniform3f")
  L(Uniform4f, "glUniform4f") L(GenFramebuffers, "glGenFramebuffers") L(BindFramebuffer, "glBindFramebuffer")
  L(FramebufferTexture2D, "glFramebufferTexture2D") L(CheckFramebufferStatus, "glCheckFramebufferStatus")
  L(DrawBuffers, "glDrawBuffers")
  L(BlendEquationSeparate, "glBlendEquationSeparate") L(BlendFuncSeparate, "glBlendFuncSeparate")
#undef L
  Get(&g->CompressedTexImage2D, "glCompressedTexImage2D");
  return miss.empty() ? "" : "missing " + miss;
}

void SaveGlState(const Gl& gl, GlState* s) {
  gl.GetIntegerv(kCurrentProgram, &s->program);
  gl.GetIntegerv(kActiveTexture, &s->active_tex);
  for (int i = 0; i < 8; ++i) {
    gl.ActiveTexture(kTexture0 + i);
    gl.GetIntegerv(kTexBinding2D, &s->tex[i]);
  }
  gl.ActiveTexture(static_cast<unsigned>(s->active_tex));
  gl.GetIntegerv(kDrawFbo, &s->draw_fbo);
  gl.GetIntegerv(kReadFbo, &s->read_fbo);
  gl.GetIntegerv(kViewport, s->viewport);
  gl.GetIntegerv(kBlendSrcRgb, &s->blend_src_rgb);
  gl.GetIntegerv(kBlendDstRgb, &s->blend_dst_rgb);
  gl.GetIntegerv(kBlendSrcA, &s->blend_src_a);
  gl.GetIntegerv(kBlendDstA, &s->blend_dst_a);
  gl.GetIntegerv(kBlendEqRgb, &s->blend_eq_rgb);
  gl.GetIntegerv(kBlendEqA, &s->blend_eq_a);
  gl.GetIntegerv(kUnpackAlign, &s->unpack_align);
  gl.GetIntegerv(kPackAlign, &s->pack_align);
  gl.GetIntegerv(kUnpackRow, &s->unpack_row);
  gl.GetFloatv(kClearColor, s->clear);
  gl.GetIntegerv(kColorWritemask, s->color_mask);
  s->blend = gl.IsEnabled(kBlend);
  s->scissor = gl.IsEnabled(kScissor);
  s->depth = gl.IsEnabled(kDepth);
  s->cull = gl.IsEnabled(kCull);
  s->stencil = gl.IsEnabled(kStencil);
  s->alpha_test = gl.IsEnabled(kAlphaTest);
  s->tex2d = gl.IsEnabled(kTex2D);
  s->dither = gl.IsEnabled(kDither);
}

void RestoreGlState(const Gl& gl, const GlState& s) {
  auto set = [&](unsigned cap, unsigned char on) { on ? gl.Enable(cap) : gl.Disable(cap); };
  gl.UseProgram(static_cast<unsigned>(s.program));
  for (int i = 7; i >= 0; --i) {
    gl.ActiveTexture(kTexture0 + i);
    gl.BindTexture(kTex2D, static_cast<unsigned>(s.tex[i]));
  }
  gl.ActiveTexture(static_cast<unsigned>(s.active_tex));
  gl.BindFramebuffer(kDrawFramebuffer, static_cast<unsigned>(s.draw_fbo));
  gl.BindFramebuffer(kReadFramebuffer, static_cast<unsigned>(s.read_fbo));
  gl.Viewport(s.viewport[0], s.viewport[1], s.viewport[2], s.viewport[3]);
  gl.BlendFuncSeparate(s.blend_src_rgb, s.blend_dst_rgb, s.blend_src_a, s.blend_dst_a);
  gl.BlendEquationSeparate(s.blend_eq_rgb, s.blend_eq_a);
  gl.PixelStorei(kUnpackAlign, s.unpack_align);
  gl.PixelStorei(kPackAlign, s.pack_align);
  gl.PixelStorei(kUnpackRow, s.unpack_row);
  gl.ClearColor(s.clear[0], s.clear[1], s.clear[2], s.clear[3]);
  gl.ColorMask(s.color_mask[0] != 0, s.color_mask[1] != 0, s.color_mask[2] != 0, s.color_mask[3] != 0);
  set(kBlend, s.blend);
  set(kScissor, s.scissor);
  set(kDepth, s.depth);
  set(kCull, s.cull);
  set(kStencil, s.stencil);
  set(kAlphaTest, s.alpha_test);
  set(kTex2D, s.tex2d);
  set(kDither, s.dither);
}

bool GlWorldAvailable() {
  static int ok = -1;
  if (ok < 0) {
    int n = 0, want = 0;
    for (const auto& s : sym::kAll) {
      const uint32_t r = s.rva;
      if (r == sym::kRvaDrawFlush || r == sym::kRvaBeginScaledFlushCall || r == sym::kRvaEndScaledFlushCall ||
          r == sym::kRvaWorldStStore || r == sym::kRvaProgramTableLea || r == sym::kRvaAreaHeaderCopy ||
          r == sym::kRvaAreaTypeRead) {
        ++want;
        n += CheckSymbol(s) ? 1 : 0;
      }
    }
    ok = (want == 7 && n == 7) ? 1 : 0;
  }
  return ok == 1;
}

bool g_flush_guard = true;
uint64_t g_flush_empty = 0, g_flush_spoiled = 0;

void EngineFlushBatch() {
#ifdef PSTF_LINUX_GAME
  // With no draw waiting, the Windows flush returns at once (win 1404B51E0, its first test). The Linux one (lin 63A370) goes
  // on: it takes "the state of the last draw" from the entry before the first one, so the next flush sees no change of shader
  // and draws plain fills with whatever program is bound (white squares for black ones). The engine's own callers ask first.
  if (R<int>(sym::kVaDrawQueued) <= 0) {
    ++g_flush_empty;
    if (g_flush_guard) return;
    const uint64_t before = R<uint64_t>(sym::kVaDrawLastState);
    reinterpret_cast<void (*)()>(Va(sym::kRvaDrawFlush))();
    if (R<uint64_t>(sym::kVaDrawLastState) != before) ++g_flush_spoiled;
    return;
  }
#endif
  reinterpret_cast<void(__fastcall*)()>(Va(sym::kRvaDrawFlush))();
}

void SetFlushGuard(bool on) { g_flush_guard = on; }
void FlushStats(uint64_t* empty, uint64_t* spoiled) {
  *empty = g_flush_empty;
  *spoiled = g_flush_spoiled;
}

void WorldMatrix(float st[4]) {
  for (int i = 0; i < 4; ++i) st[i] = R<float>(sym::kVaWorldSt + 4ull * i);
}

unsigned EngineProgram(int slot) {
  if (slot < 0 || slot > 8) return 0;
  return R<uint32_t>(sym::kVaProgramTable + uint64_t(sym::kProgramEntrySize) * slot);
}

std::string AreaWed(uint64_t area) {
  if (!PlausiblePtr(area)) return "";
  char name[8];
  for (int i = 0; i < 8; ++i) name[i] = R<char>(area + sym::kOffAreaWed + i);
  return ResName(name);
}

bool AreaSizePx(uint64_t area, int* w, int* h) {
  if (!PlausiblePtr(area)) return false;
  *w = R<int32_t>(area + sym::kOffAreaWidthPx);
  *h = R<int32_t>(area + sym::kOffAreaHeightPx);
  return *w > 0 && *h > 0 && *w <= 32768 && *h <= 32768;
}

namespace {
bool g_tint_guard = true;
uint64_t g_tint_moved = 0;

using TintFn = uint32_t(__fastcall*)(uint64_t, const int*, uint8_t);
uint32_t TintAt(uint64_t area, int x, int y) {
  const int pt[2] = {x, y};
  return reinterpret_cast<TintFn>(Va(sym::kRvaGetTintColor))(area, pt, 0) & 0xFFFFFFu;
}

// Moves (x, y) to where the engine's blend stays inside this light map; false = there is no such point. Only 24 bit maps need it.
bool KeepInside(uint64_t area, uint64_t res, int cell_w, int cell_h, int* x, int* y) {
  if (!PlausiblePtr(res)) return true;
  if (!R<uint8_t>(res + sym::kOffResBmpLoaded)) TintAt(area, 0, 0);  // the engine loads it when asked
  const uint64_t head = R<uint8_t>(res + sym::kOffResBmpLoaded) ? R<uint64_t>(res + sym::kOffResBmpHeader) : 0;
  if (!head || R<uint16_t>(head + 0x0E) != 24) return true;  // no PlausiblePtr: the header lies inside the file, at any address
  *x = LightMapInside(*x, cell_w, R<int32_t>(head + 4));
  *y = LightMapInside(*y, cell_h, R<int32_t>(head + 8));
  return *x >= 0 && *y >= 0;
}

bool TintReady(uint64_t area, int* x, int* y) {
  static const int ok = [] {
    const sym::Symbol* s = Find(sym::kRvaGetTintColor);
    return (s && CheckSymbol(*s)) ? 1 : 0;
  }();
  if (!ok || !PlausiblePtr(area)) return false;
  if (!g_tint_guard) return true;
  const int x0 = *x, y0 = *y;
  const uint64_t night = R<uint64_t>(area + sym::kOffAreaLightNight);
  if (!KeepInside(area, R<uint64_t>(area + sym::kOffAreaLightRes), R<int32_t>(area + sym::kOffAreaLightCellW),
                  R<int32_t>(area + sym::kOffAreaLightCellH), x, y) ||
      (PlausiblePtr(night) && !KeepInside(area, R<uint64_t>(night + sym::kOffVidBitmapRes), 16, 12, x, y)))
    return false;
  if (*x != x0 || *y != y0) ++g_tint_moved;
  return true;
}
}  // namespace

uint64_t TintEdgeGuard(int on) {
  if (on >= 0) g_tint_guard = on != 0;
  return g_tint_moved;
}

bool LightMapBehindGuard(uint64_t area) {
  const uint64_t res = PlausiblePtr(area) ? R<uint64_t>(area + sym::kOffAreaLightRes) : 0;
  if (!PlausiblePtr(res) || !R<uint8_t>(res + sym::kOffResBmpLoaded)) return false;
  const uint64_t head = R<uint64_t>(res + sym::kOffResBmpHeader), pixels = R<uint64_t>(res + sym::kOffResBmpPixels);
  if (!head || !pixels || R<uint16_t>(head + 0x0E) != 24) return false;
  const size_t bytes = size_t(4) * R<uint32_t>(res + sym::kOffResBmpRow) * R<uint32_t>(head + 8);
  void* block = bytes && bytes < (64u << 20) ? plat::AllocAfterGuard(bytes) : nullptr;
  if (!block) return false;
  std::memcpy(block, reinterpret_cast<const void*>(pixels), bytes);
  *reinterpret_cast<uint64_t*>(res + sym::kOffResBmpPixels) = reinterpret_cast<uint64_t>(block);
  return true;
}

float AreaTintLuma(uint64_t area, int x, int y) {
  if (!TintReady(area, &x, &y)) return -1.0f;
  const uint32_t c = TintAt(area, x, y);
  const float r = float(c & 0xFF) / 255.0f, g = float((c >> 8) & 0xFF) / 255.0f, b = float((c >> 16) & 0xFF) / 255.0f;
  return 0.299f * r + 0.587f * g + 0.114f * b;
}

uint32_t AreaTintColor(uint64_t area, int x, int y) { return TintReady(area, &x, &y) ? TintAt(area, x, y) : 0xFFFFFFFFu; }

bool AreaGlobalLight(uint64_t area, GlobalLight* out) {
  if (!PlausiblePtr(area)) return false;
  const uint64_t inf = area + sym::kOffAreaInfinity;
  out->tod = R<uint32_t>(inf + sym::kOffInfTodTint) & 0xFFFFFF;
  out->weather = R<uint32_t>(inf + sym::kOffInfWeatherTint) & 0xFFFFFF;
  out->add = R<uint32_t>(inf + sym::kOffInfAddTint) & 0xFFFFFF;
  out->day_night = (R<uint16_t>(area + sym::kOffAreaFlags) & 0x400) != 0;
  if (R<uint64_t>(inf + sym::kOffInfOverride)) {
    out->applied = R<uint32_t>(inf + sym::kOffInfOverrideTint) & 0xFFFFFF;
    return true;
  }
  uint32_t c = 0;
  for (int sh = 0; sh < 24; sh += 8) {
    const uint32_t v = std::min((out->tod >> sh) & 0xFF, (out->weather >> sh) & 0xFF) + ((out->add >> sh) & 0xFF);
    c |= std::min(v, 255u) << sh;
  }
  out->applied = c;
  return true;
}

float SceneShown(uint64_t area) {
  GlobalLight g;
  if (!AreaGlobalLight(area, &g)) return 1.0f;
  return lighting::TintShown(g.applied, g.tod, g.weather, g.add);
}

void SceneTint(uint64_t area, int x, int y, float rgb[3]) {
  const float least = 0.12f * SceneShown(area);
  GlobalLight g;
  const uint32_t all = AreaGlobalLight(area, &g) ? g.applied : 0xFFFFFFu;
  const uint32_t lm = AreaTintColor(area, x, y);
  for (int i = 0; i < 3; ++i) {
    const float a = float((all >> (8 * i)) & 0xFF) / 255.0f;
    const float b = lm == 0xFFFFFFFFu ? 1.0f : float((lm >> (8 * i)) & 0xFF) / 255.0f;
    rgb[i] = std::max(least, a * b);
  }
}

uint16_t AreaTypeFlags(uint64_t area) { return PlausiblePtr(area) ? R<uint16_t>(area + sym::kOffAreaType) : 0; }

bool InstallCompositeSites();

void SetBeforeComposite(CompositeFn fn) { g_before = fn; }

bool InstallWorldComposite(CompositeFn fn, int order) {
  if (!fn || g_cb_n >= 6) return false;
  if (!g_sites_installed && !InstallCompositeSites()) return false;
  int at = g_cb_n;
  while (at > 0 && g_cbs[at - 1].order > order) {
    g_cbs[at] = g_cbs[at - 1];
    --at;
  }
  g_cbs[at] = {fn, order, false};
  ++g_cb_n;
  return true;
}

namespace {
using TileFn = uint64_t(__fastcall*)(uint64_t, uint64_t, uint64_t, uint64_t);
TileFn g_tile_render = nullptr;
uint64_t __fastcall TileRenderDetour(uint64_t a, uint64_t b, uint64_t c, uint64_t d) {
  const uint64_t r = g_tile_render(a, b, c, d);
  if (g_floor_armed && WorldPassArea()) {
    g_floor_armed = false;
    RunList(g_floor, g_floor_n, "floor");
  }
  return r;
}
}  // namespace

namespace {
UiMarkBeginFn g_mark_ui_begin = nullptr;
UiMarkEndFn g_mark_ui_end = nullptr;
}  // namespace

void SetUiMarkCallbacks(UiMarkBeginFn begin, UiMarkEndFn end) {
  g_mark_ui_begin = begin;
  g_mark_ui_end = end;
}

bool UiMarkBegin(const float* area_rect) {
  return g_mark_ui_begin && g_mark_ui_end && WorldPassArea() && g_mark_ui_begin(area_rect);
}

void UiMarkEnd() {
  if (g_mark_ui_end) g_mark_ui_end();
}

bool InstallWorldFloor(CompositeFn fn) {
  if (!fn || g_floor_n >= 8) return false;
  if (!g_floor_installed) {
    if (!GlWorldAvailable()) return false;
    const sym::Symbol* s = Find(sym::kRvaTileRenderCall);
    if (!s || !CheckSymbol(*s)) return false;
    const uint64_t orig = RedirectCall(*s, reinterpret_cast<void*>(&TileRenderDetour));
    if (orig != sym::kVaInfinityRender) {
      Log("gl_world: tile render call not patched (target %llX)", static_cast<unsigned long long>(orig));
      if (!orig) return false;
    }
    g_tile_render = reinterpret_cast<TileFn>(orig);
    g_floor_installed = true;
  }
  g_floor[g_floor_n++] = {fn, 0, false};
  return true;
}

bool InstallCompositeSites() {
  if (g_sites_installed) return true;
  if (!GlWorldAvailable()) return false;
  const sym::Symbol* s[4];
  for (int i = 0; i < 4; ++i) {
    s[i] = Find(g_sites[i].rva);
    if (!s[i] || !CheckSymbol(*s[i])) return false;
  }
  for (int i = 0; i < 4; ++i) {
    const uint64_t orig = RedirectCall(*s[i], kDetours[i]);
    if (orig != g_sites[i].expect) {
      Log("lighting: call site %X not patched (target %llX)", g_sites[i].rva, static_cast<unsigned long long>(orig));
      if (orig) g_sites[i].original = reinterpret_cast<PassFn>(orig);  // keep the patched site working
      else return false;
    }
    g_sites[i].original = reinterpret_cast<PassFn>(orig);
  }
  g_sites_installed = true;
  return true;
}

void ArmWorldComposite() {
  g_armed = true;
  g_floor_armed = true;
  g_glow_n = 0;
  g_glow_dropped = 0;
  g_fx_cell = 0;
  g_fx_n = 0;
  if (g_sprite_n > 0) {  // the completed frame's list, for the readers between frames (once per frame)
    memcpy(g_sprite_snap, g_sprites, size_t(g_sprite_n) * sizeof(EngineSpriteDraw));
    g_sprite_snap_n = g_sprite_n;
  }
  if (g_sprite_n > 0 || OcclusionCaptured() > 0) g_world_ox_snap = g_blit_ox, g_world_oy_snap = g_blit_oy;
  g_sprite_n = 0;
  OcclusionFrameStart();  // the slot buffer is empty for the new frame's creature blits
}

}  // namespace pstf::engine
