// SPDX-License-Identifier: GPL-2.0-or-later
// Engine adapter for the lighting module: our own GL work inside the engine's world pass.
// Evidence for every address: src/engine/symbols.h "lighting". Game thread only.
//
// The composite callback runs once per frame, right before the first of CFloatMessage::Render,
// CInfinity::RenderTransitions, CInfinity::RenderFog or CInfinity::PostRender inside CGameArea::Render:
// after every tile and object, before fog of war and overhead text (the selection circles are drawn with the
// objects, before it: UiMarkBegin below keeps them unlit). The engine's draw batch
// is flushed first and every GL state we may touch is saved and restored around the callback, so the
// engine's own state cache stays true.
#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <unordered_map>

#if !defined(_WIN32) && !defined(__stdcall)
#define __stdcall  // the unit tests build on Linux too (docs/TEST_GAPS.md row 6); x64 Windows has one calling convention
#endif

namespace pstf::lighting { struct BamShadow; }
namespace pstf::engine {

// GL entry points we use (opengl32 exports + wglGetProcAddress). Loaded on the game thread with the
// engine's context current. Null members = not available.
struct Gl {
  // 1.1
  void(__stdcall* GetIntegerv)(unsigned, int*);
  void(__stdcall* GetFloatv)(unsigned, float*);
  unsigned char(__stdcall* IsEnabled)(unsigned);
  void(__stdcall* Enable)(unsigned);
  void(__stdcall* Disable)(unsigned);
  void(__stdcall* BindTexture)(unsigned, unsigned);
  void(__stdcall* GenTextures)(int, unsigned*);
  void(__stdcall* DeleteTextures)(int, const unsigned*);
  void(__stdcall* TexImage2D)(unsigned, int, int, int, int, int, unsigned, unsigned, const void*);
  void(__stdcall* TexParameteri)(unsigned, unsigned, int);
  void(__stdcall* CopyTexSubImage2D)(unsigned, int, int, int, int, int, int, int);
  void(__stdcall* Viewport)(int, int, int, int);
  void(__stdcall* BlendFunc)(unsigned, unsigned);
  void(__stdcall* ClearColor)(float, float, float, float);
  void(__stdcall* Clear)(unsigned);
  void(__stdcall* Begin)(unsigned);
  void(__stdcall* End)();
  void(__stdcall* Vertex2f)(float, float);
  void(__stdcall* Color4f)(float, float, float, float);
  void(__stdcall* TexCoord2f)(float, float);
  void(__stdcall* TexCoord4f)(float, float, float, float);
  void(__stdcall* ReadPixels)(int, int, int, int, unsigned, unsigned, void*);
  void(__stdcall* PixelStorei)(unsigned, int);
  void(__stdcall* ReadBuffer)(unsigned);
  void(__stdcall* ColorMask)(unsigned char, unsigned char, unsigned char, unsigned char);
  const unsigned char*(__stdcall* GetString)(unsigned);
  unsigned(__stdcall* GetError)();
  // 2.0+ / 3.0 (wglGetProcAddress)
  void(__stdcall* ActiveTexture)(unsigned);
  void(__stdcall* UseProgram)(unsigned);
  unsigned(__stdcall* CreateShader)(unsigned);
  void(__stdcall* ShaderSource)(unsigned, int, const char* const*, const int*);
  void(__stdcall* CompileShader)(unsigned);
  void(__stdcall* GetShaderiv)(unsigned, unsigned, int*);
  void(__stdcall* GetShaderInfoLog)(unsigned, int, int*, char*);
  void(__stdcall* DeleteShader)(unsigned);
  unsigned(__stdcall* CreateProgram)();
  void(__stdcall* AttachShader)(unsigned, unsigned);
  void(__stdcall* LinkProgram)(unsigned);
  void(__stdcall* GetProgramiv)(unsigned, unsigned, int*);
  void(__stdcall* GetProgramInfoLog)(unsigned, int, int*, char*);
  int(__stdcall* GetUniformLocation)(unsigned, const char*);
  void(__stdcall* Uniform1i)(int, int);
  void(__stdcall* Uniform1f)(int, float);
  void(__stdcall* Uniform2f)(int, float, float);
  void(__stdcall* Uniform3f)(int, float, float, float);
  void(__stdcall* Uniform4f)(int, float, float, float, float);
  void(__stdcall* GenFramebuffers)(int, unsigned*);
  void(__stdcall* BindFramebuffer)(unsigned, unsigned);
  void(__stdcall* FramebufferTexture2D)(unsigned, unsigned, unsigned, unsigned, int);
  unsigned(__stdcall* CheckFramebufferStatus)(unsigned);
  void(__stdcall* DrawBuffers)(int, const unsigned*);
  void(__stdcall* BlendEquationSeparate)(unsigned, unsigned);
  void(__stdcall* BlendFuncSeparate)(unsigned, unsigned, unsigned, unsigned);
  // 1.3, null when missing (not an error: only the HD sprites need it)
  void(__stdcall* CompressedTexImage2D)(unsigned, int, unsigned, int, int, int, int, const void*);
};
// Loads once; "" on success, else what is missing. Needs a current GL context.
std::string LoadGl(Gl* gl);

// Every piece of GL state the lighting passes change.
struct GlState {
  int program, active_tex, tex[8], draw_fbo, read_fbo, viewport[4];
  int blend_src_rgb, blend_dst_rgb, blend_src_a, blend_dst_a, blend_eq_rgb, blend_eq_a;
  int unpack_align, pack_align, unpack_row;
  float clear[4];
  int color_mask[4];
  unsigned char blend, scissor, depth, cull, stencil, alpha_test, tex2d, dither;
};
void SaveGlState(const Gl& gl, GlState* s);
void RestoreGlState(const Gl& gl, const GlState& s);

bool GlWorldAvailable();  // manifest bytes behind the reads/calls below match in memory
void EngineFlushBatch();  // DrawFlush (sub_63A370): draws everything the engine has queued; nothing queued = nothing done
// Linux only: our flushes that found nothing queued, and those that spoiled the engine's draw state (guard off = the A/B).
void SetFlushGuard(bool on);
void FlushStats(uint64_t* empty, uint64_t* spoiled);
void WorldMatrix(float st[4]);  // uST of the scaled world pass (VPDRAW.GLSL), matrix slot 1
// Program handle of engine shader slot (0 = vpDraw/fpDraw ... 8 = fpSEAM); 0 = shaders off/not made.
unsigned EngineProgram(int slot);
// The current CGameArea's WED resref (8 chars max, upper case; ResName in core/engine_names.h) and ARE area type flags.
std::string AreaWed(uint64_t area);
uint16_t AreaTypeFlags(uint64_t area);
// CGameArea::GetTintColor at an area point (the LM tint a creature standing there gets), as 0..1 luma;
// -1 when the symbol does not match. Game thread.
float AreaTintLuma(uint64_t area, int x, int y);
// Area LM colour at an area point (CGameArea::GetTintColor, 0x00BBGGRR; 0xFFFFFFFF = unreadable).
uint32_t AreaTintColor(uint64_t area, int x, int y);
// Both keep the point off the last row of a 24 bit light map, where the engine reads in front of the picture (LightMapInside). on: 0 = the
// old way (for the A/B), -1 = leave it. Returns the points moved so far.
uint64_t TintEdgeGuard(int on);
// Probe: moves the area's light map behind a page no one may read, so one row too far crashes every time. false = not a loaded 24 bit map.
bool LightMapBehindGuard(uint64_t area);
bool AreaSizePx(uint64_t area, int* w, int* h);
// The engine's global lighting of the area (what CInfinity::GetGlobalLighting gives the tiles, without the
// screen fade): tod = time-of-day tint, applied = min(tod, weather) + add (or the override), 0x00BBGGRR.
struct GlobalLight {
  uint32_t tod = 0xFFFFFF, weather = 0xFFFFFF, add = 0, applied = 0xFFFFFF;
  bool day_night = false;  // the area has the day/night cycle (flag 0x400)
};
bool AreaGlobalLight(uint64_t area, GlobalLight* out);

// How much of the scene a spell's screen tint leaves: 1 = all (no tint, or a coloured one as bright), 0 = the spell has turned the
// world black (Deathbolt's sky, Celestial Host). What we draw into the world (blood, effects, lines) goes out with it.
float SceneShown(uint64_t area);
// What the engine multiplies the floor and the creatures at an area point by: the global tint (time of day,
// weather) times the area lightmap there, 0..1 per channel, never under 0.12 (under a
// spell's dark screen tint less, down to 0). Anything solid of ours that is drawn
// into the world before the composite (blood, dust) takes it: without it, it shines at night, and the lighting pass,
// which divides the tint back out, makes that worse. White when unreadable.
void SceneTint(uint64_t area, int x, int y, float rgb[3]);

using CompositeFn = void (*)();
// Installs the four call-site hooks (once) and adds the callback; callbacks run in `order` (lighting 50:
// gore draws blended particles at 40, before the light pass, and glowing ones at 60, after). Each runs
// under its own SEH guard; a faulting one is turned off.
bool InstallWorldComposite(CompositeFn fn, int order = 50);
// Runs once all objects of the world pass are drawn, before the composites (engine/frame.cpp: creatures it held back).
void SetBeforeComposite(CompositeFn fn);
// Floor draw point: right after the area's tiles (CInfinity::Render), before any object. Arm-gated like
// the composite; callbacks run in install order under SEH.
bool InstallWorldFloor(CompositeFn fn);
// Arms the callback for the frame being drawn (call from a world pre-draw hook).
void ArmWorldComposite();

// UI marks drawn into the world before the composite (the engine's selection circles, our movement line and target rings): the
// lighting module copies what each one changed, and puts those pixels back unlit after the composite (lighting_logic MarkWeight).
// Wrap the draw: if UiMarkBegin(rect) is true, call UiMarkEnd() right after it. rect = area px {x0, y0, x1, y1} the draw stays in,
// nullptr = anywhere in the view. Game thread, inside the world pass; false = nothing kept (no lighting, or the composite has run).
using UiMarkBeginFn = bool (*)(const float* area_rect);
using UiMarkEndFn = void (*)();
void SetUiMarkCallbacks(UiMarkBeginFn begin, UiMarkEndFn end);
bool UiMarkBegin(const float* area_rect);
void UiMarkEnd();

// Glow draws (phase 4): every additive BAM v1 draw of the world pass before the composite, in draw
// space (area = draw + WorldPassOffset). The cell fields are set when the draw came through
// CVidCell::Render3d / FXRender3d (not FXBltToBack).
struct EngineGlowDraw {
  int x, y, w, h;  // for an FX-surface cell: that cell's frame rect (anchor - frame centre), else the blit rect
  uint32_t flags;
  char resref[9];  // "" = unknown cell
  uint16_t cycle, frame;
  int anchor_x, anchor_y;  // the cell's draw point (FX-surface cells; creatures: the feet), else bottom centre
  uint8_t from_fx;         // 1 = one cell of an FX-surface blit (rect from the cell's frame header)
  uint8_t pure;            // the blit held only emitting cells (no creature): drawn per pixel, softened
  uint32_t tint;           // 0x00BBGGRR the engine drew it in beyond its art (a missile's floor light), 0xFFFFFF = none
};
bool InstallGlowGather();
// Hides the BAM contact shadows (palette entry 1 of cells with a shadow): the four cell draw paths clear
// the entry for every cell (symbols.h kRvaShadowKeep*). All sites are checked first; false = nothing patched. Call once at install, before the first palette is realized.
bool HideBamShadows();
void ShowBamShadows();  // the engine's own checks back in place (lighting switched off while the game runs)
// With the shadows hidden: creatures whose shadow is another palette entry (FXRender3d draws). Call after HideBamShadows.
bool SetBamShadowTable(std::unordered_map<std::string, lighting::BamShadow> table);
uint64_t BamShadowDraws();  // draws whose palette was fixed
// Which world draws emit (module decides from the cell's resref/sequence/frame and the blend flags; the
// resref is "" when unknown). Emitting draws are gathered and, with the capture callbacks, drawn a second
// time with the normal blend into the module's emissive buffer: begin binds it (false = skip), end
// restores the engine's target. Game thread, inside the world pass.
// Returns 0 = nothing, 1 = emissive (gathered + captured), 2 = light only (gathered, not captured);
// | 4 = soften: a normal-alpha draw of this effect is drawn with the screen blend (black = see-through);
// | 8 = whole: a self-lit creature (Ignus): its capture also writes alpha, so every pixel of it, the dark
// ones too, shows unlit (begin(true)).
// FX-surface blits (CInfinity::FXRender cells then one FXBltToBack) are judged per cell: when every cell
// in the surface emits, the blit is an effect only and is captured per pixel (and softened); otherwise
// (a creature with attached effects) only the emitting cells are gathered, each with its own frame rect.
using EmitFn = int (*)(const char* resref, uint16_t cycle, uint16_t frame, uint32_t flags);
using CaptureBeginFn = bool (*)();
using CaptureEndFn = void (*)();
using EmisBeginFn = bool (*)(bool whole);
void SetEmissiveCallbacks(EmitFn emit, EmisBeginFn begin, CaptureEndFn end);
// Effect mask: every world draw the engine made without the global tint (cell flags without 0x10000; an
// FX-surface blit when all its cells are) is drawn a second time between begin(kind) and end into the
// module's mask buffer: kind 1 = colour and alpha (normal blend), 2 = colour only (additive / screen).
// Multiply draws are left out. lighting_logic UntintedCell / FxMaskKind decide.
using FxMaskBeginFn = bool (*)(int kind);
void SetFxMaskCallbacks(FxMaskBeginFn begin, CaptureEndFn end);
// Draws gathered since the last ArmWorldComposite (cleared there). Game thread only.
const EngineGlowDraw* GlowDraws(int* n);
int GlowDrawsDropped();  // over the per-frame cap (256)
// Sprite buffer (lighting phase 2): creature draws of the world pass. A creature is one FX-surface blit
// whose cells the emit callback rejects and `want(resref)` accepts (a BAM with a depth file): one cell for
// PST's own bodies, several for BG2/IWD bodies (CreatureCells). Each is recorded (draw space) and its blit is drawn a second time with the normal blend between cov_begin and
// cov_end (the module's coverage buffer: alpha = the creature's pixels after wall clipping).
enum Outline : uint8_t { kOutlineNone, kOutlineRim, kOutlineHighlight };  // symbols.h kToneMask
struct EngineSpriteDraw {
  char resref[9];
  uint16_t cycle, frame;
  int anchor_x, anchor_y;  // the feet (FXRender3d draw point), draw space
  int x, y, w, h;          // the frame rect from the cell's header (w = 0: header not loaded), draw space
  uint8_t mirror;          // blit flag 0x10 (FXBltToBack: x flipped inside the surface)
  uint8_t header;          // sprite replacement: w/h are the frame header's (0 = the blit rect stands in)
  uint8_t hd;              // drawn by the replacement module (smooth outline, up to ~1 px past the x1 one)
  uint8_t self_lit;        // SpriteDraws: captured as an emitter (Ignus), not in the coverage buffer
  uint8_t layer;           // SpriteDraws: a layer (weapon) of the creature recorded before it, same blit and feet
  uint8_t fx;              // replacement: an effect (see SetEffectReplace), not a creature
  uint8_t soft;            // replacement: an effect of the normal blend drawn with the screen blend (fx_soften): its flags say 8
  uint64_t cell;           // replacement: the engine's CVidCell (one per object on screen), only to tell them apart
  uint8_t outline;         // replacement: the outline the engine draws round this blit (Outline); the module draws it
  float outline_rgba[4];   // Outline::Highlight: its colour
  float outline_blur;      // Outline::Rim: uSpriteBlurAmount
  float outline_step[2];   // Outline::Rim: x1 px between the blur's samples (FPSPRITE.GLSL: 0.0005 of the scratch texture)
};
using SpriteWantFn = bool (*)(const char* resref);
void SetSpriteCallbacks(SpriteWantFn want, CaptureBeginFn cov_begin, CaptureEndFn cov_end);
const EngineSpriteDraw* SpriteDraws(int* n);  // since the last ArmWorldComposite (empty between frames)
const EngineSpriteDraw* SpriteDrawsSnapshot(int* n, float* ox, float* oy);  // that list with the world
                                                          // pass offset its blits used (0 between frames)
void WorldTransformSnapshot(float* st, float* ox, float* oy);  // the world matrix and offset of those
                                          // blits (the engine's copies are only valid mid-pass)
// Sprite replacement (HD sprites): every normal-blend FX-surface blit that is not a pure effect asks want(cell)
// for each of its cells (draw space, as EngineSpriteDraw). The first one wanted has the whole blit drawn into
// the module's buffer between begin() and end() instead of the world; end draws the module's sprite over the
// engine's target, at the same place in the draw order, so whatever the engine draws later still covers it.
// blit = the blit's rect (left, top, right, bottom). begin false = the engine's own draw. The lighting module's
// effect mask, occlusion and emissive re-draws are still made from the engine's quad, except the whole cover of a
// self-lit creature (his HD picture: WantsSpriteBody), which is the module's image too.
// A creature's blit as the HD sprite replacement sees it. emit = the lighting module's EmitDecision for the cell:
// bit 1 = emitting pixels (an effect's, or a whole self-lit creature's cover), bit 8 = the whole creature is self-lit
// (Ignus, fire elementals: then bit 1 comes with it). Every other creature body is replaced, and a self-lit one too
// (its HD picture is also what its unlit cover is made of); an effect's pixels, and the additive (0x208) or multiply
// (0x20000000) blends the engine draws itself, are not a body.
inline bool WantsSpriteBody(int emit, uint32_t flags) {
  return ((emit & 1) == 0 || (emit & 8) != 0) && (flags & (0x208u | 0x20000000u)) == 0;
}
using ReplaceWantFn = bool (*)(const EngineSpriteDraw& cell);
// A creature of several cells at one draw point (BG2/IWD bodies: the weapon is its own cell) asks this first, with the
// different cells from the back to the front (LayerOrder). Creature: one HD picture of all of them is ready, begin and end
// follow as above. Engine: the engine's own draw, the pieces do not all have an HD picture. NotMine: ask cell by cell.
enum class Layers { kNotMine, kEngine, kReplace };
using ReplaceLayersFn = Layers (*)(const EngineSpriteDraw* cells, int n);
void SetSpriteLayers(ReplaceLayersFn want);
// The coverage copy of a replaced creature is the module's sprite too: end is called again with again = true, the
// coverage buffer bound, and must only draw. flags = the blit's (blend 0x208, see symbols.h kRvaRenderTexture).
using ReplaceEndFn = void (*)(const EngineSpriteDraw& cell, const int blit[4], bool again, uint32_t flags);
void SetSpriteReplace(ReplaceWantFn want, CaptureBeginFn begin, ReplaceEndFn end);
// The same for spell effects: an FX-surface blit of one cell, whatever its blend (multiply excepted), asks this first.
// Its effect mask and emissive copies are the module's image too. Needs SetSpriteReplace's begin and end.
void SetEffectReplace(ReplaceWantFn want);
// Marked creatures (statusfx's paralysis pulse): each normal-blend creature blit asks want(feet, blit rect), draw space;
// a wanted one is drawn a second time, as it shows (HD or not, walls cut out), between begin and end into the module's buffer.
using MarkWantFn = bool (*)(int anchor_x, int anchor_y, const int blit[4]);
void SetSpriteMark(MarkWantFn want, CaptureBeginFn begin, CaptureEndFn end);
// Bodies that look different (modules/deaths: stone, ice, char): every normal-blend creature blit asks want(who, blit rect, feet), draw
// space. Shade: the creature, HD or not, walls cut out, is drawn into the module's own buffer between begin and draw(false, ..), which
// puts the engine's target back and draws the changed picture there; the copies for the lighting, occlusion and marks are the
// changed picture too (draw(true, ..): only draw, into what is bound). `straight`: the buffer's colour is not multiplied by its
// alpha (the engine's own sprite), else it is (an HD one). Hide: not drawn at all, and no shadow, light or occlusion of it.
enum class BodyLook { kNone, kShade, kHide };
using BodyWantFn = BodyLook (*)(int32_t who, const int blit[4], int feet_x, int feet_y);
using BodyDrawFn = void (*)(bool again, bool straight);
void SetBodyLook(BodyWantFn want, CaptureBeginFn begin, BodyDrawFn draw);
// Pure: the cells of an FX-surface blit that make one creature, body first; returns how many, their indices in `out`
// (room for n). BG2/IWD bodies (CGameAnimationTypeMonsterIcewind::Render, lin 481120 / win 14039A5F0) draw the body
// cell twice in some directions and the weapon as a cell of its own, all at one point. A repeated cell counts once.
// 0 = not a creature: a cell that is not wanted (an effect in the same surface) or one drawn at another point.
// Cell needs res, cyc, frm, x, y; `wanted` is asked for each different cell.
template <class Cell, class Wanted>
int CreatureCells(const Cell* c, int n, Wanted wanted, int* out) {
  int kept = 0;
  for (int i = 0; i < n; ++i) {
    if (!c[i].res[0] || c[i].x != c[0].x || c[i].y != c[0].y) return 0;
    bool again = false;
    for (int k = 0; k < kept && !again; ++k) {
      const Cell& o = c[out[k]];
      again = o.cyc == c[i].cyc && o.frm == c[i].frm && !strncmp(o.res, c[i].res, 8);
    }
    if (again) continue;
    if (!wanted(c[i])) return 0;
    out[kept++] = i;
  }
  return kept;
}
// Pure: the different cells of an FX-surface blit in the order they end up on top of each other, back to front, as indices in
// `out` (room for n). The engine draws a body again after its weapon to put it in front: the last draw counts.
// 0 = cells at different points, or one without a name.
template <class Cell>
int LayerOrder(const Cell* c, int n, int* out) {
  int kept = 0;
  for (int i = 0; i < n; ++i) {
    if (!c[i].res[0] || c[i].x != c[0].x || c[i].y != c[0].y) return 0;
    bool later = false;
    for (int k = i + 1; k < n && !later; ++k)
      later = c[k].cyc == c[i].cyc && c[k].frm == c[i].frm && !strncmp(c[k].res, c[i].res, 8);
    if (!later) out[kept++] = i;
  }
  return kept;
}
// Pure: the feet and frame rect of an FX-surface cell drawn at (cell_x, cell_y) inside a surface whose
// source rect is [f0, f2) and that is blitted at x (FXBltToBack: x = pos - ref; flag 0x10 mirrors).
inline void FxCellRect(int x, int f0, int f2, int cell_x, int w, int cx, bool mirror, int* anchor_x, int* left) {
  if (!mirror) {
    *anchor_x = x + cell_x;
    *left = *anchor_x - cx;
  } else {  // FXBltToBack flips the surface rect: surface column u lands at x + f0 + f2 - u
    *anchor_x = x + f0 + f2 - cell_x;
    *left = *anchor_x - (w - cx);
  }
}
// Probe: FX-surface blits this session (all / pure effect / softened draws) and cells seen in them.
void FxSurfaceStats(uint64_t* blits, uint64_t* pure, uint64_t* softened, uint64_t* cells);
// Probe: the scratch-surface quad our re-draws put back after a batch flush (symbols.h kVaScratch).
// base = the VA the engine's own DrawLockSurface_GL lea points at (0 = that reference did not match,
// so no re-draw is made); xy[0..1] = the nearest surface's last locked region, xy[2..3] = the linear
// one's (what the next textured quad samples). Game thread.
void ScratchQuad(uint64_t* base, int xy[4]);
// Probe: log the next n replacement draws with the scratch surface's dwords at entry, after the flush, after the quad.
void SetReplaceTrace(int n);
// Re-queued quads whose texture field our extra flush had moved to the other scratch surface (symbols.h kTexStateReadBytes).
uint64_t TexFieldFixes();
// A replaced creature's outline: the engine's shader would draw it into the module's buffer with the x1 sprite, where it
// tints the body and is cut at the HD edge. So its quad goes there with the plain shader and the module draws the outline
// (EngineSpriteDraw::outline). Probe: false = the old way (the test's toggle check).
void SetOutlineFix(bool on);
void SetTexFieldFix(bool on);  // probe: false = the old re-draw (for the test's toggle check)
// Probe: RenderTexture calls (all / in the armed world pass), Render3d calls, OR of world-pass flags.
// Probe: log each distinct draw (Render3d '3', FXRender3d 'X', RenderTexture with cell 'R' / from the FX
// surface 'F') of cells whose resref starts with `prefix` ("" = off).
void TraceDraws(const char* prefix);
void GlowStats(uint64_t* rt_calls, uint64_t* rt_world, uint64_t* render3d, uint32_t* flags_or);

}  // namespace pstf::engine
