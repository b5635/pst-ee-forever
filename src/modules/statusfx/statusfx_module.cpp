// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/statusfx/statusfx_module.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <future>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "core/flash_lights.h"
#include "core/hit_fx.h"
#include "core/inflate.h"
#include "core/config.h"
#include "core/live_options.h"
#include "core/log.h"
#include "core/perf.h"
#include "engine/combat.h"
#include "engine/damage_hits.h"
#include "engine/frame.h"
#include "engine/gl_world.h"
#include "engine/lua.h"
#include "engine/occlusion.h"
#include "engine/walls.h"
#include "engine/render.h"
#include "engine/sound.h"
#include "engine/sprite_vvc.h"
#include "engine/sprites.h"
#include "modules/dev/lua_bridge.h"
#include "modules/net/net_bus.h"
#include "modules/tbc/tbc_module.h"
#include "modules/lighting/lighting_logic.h"
#include "modules/statusfx/statusfx_logic.h"
#include "modules/statusfx/statusfx_shaders.h"
#include "modules/tbc/conditions.h"
#include "modules/sound/ui_sounds.h"
#include "platform/files.h"
#include "platform/platform.h"

namespace pstf::statusfx {
namespace {

constexpr unsigned kQuads = 0x0007, kBlend = 0x0BE2, kVertexShader = 0x8B31, kFragmentShader = 0x8B30,
                   kCompileStatus = 0x8B81, kLinkStatus = 0x8B82, kSrcAlpha = 0x0302, kOneMinusSrcAlpha = 0x0303,
                   kOne = 1, kFuncAdd = 0x8006, kScissor = 0x0C11, kDepth = 0x0B71, kCull = 0x0B44,
                   kStencil = 0x0B90, kAlphaTest = 0x0BC0, kTexture2D = 0x0DE1, kTexture0 = 0x84C0,
                   kTexture1 = 0x84C1,
                   kRgba = 0x1908, kUnsignedByte = 0x1401, kMinFilter = 0x2801, kMagFilter = 0x2800,
                   kLinear = 0x2601, kLinearMipLinear = 0x2703, kWrapS = 0x2802, kWrapT = 0x2803,
                   kClampToEdge = 0x812F, kUnpackAlignment = 0x0CF5, kUnpackRowLength = 0x0CF2, kMaxLevel = 0x813D;

System g_sys;
Watcher g_watch;
GlowCutter g_cut;
HitThrottle g_hits;
bool g_damage_light = true;
bool g_damage_iwd = true;  // Icewind Dale's hit VVCs and sounds; false = PST Forever's particles
bool g_art_saved = false;
char g_art_orig[6][2][9];
uint64_t g_iwd_hits = 0, g_iwd_sounds = 0;
constexpr int kArtRows[6] = {0, 5, 6, 8, 10, 11};  // fire, electricity, cold, acid, magic fire, magic cold
constexpr IwdHit kArtHits[6] = {IwdHit::Fire, IwdHit::Electricity, IwdHit::Cold, IwdHit::Acid, IwdHit::Fire, IwdHit::Cold};
struct PendingHit {
  int32_t id;
  uint32_t bits;
  int amount;
};
std::vector<PendingHit> g_pending;  // damage events from inside the engine's apply, handled in PreDraw
uint64_t g_hit_events = 0, g_hit_starts = 0, g_flashes = 0;
std::string g_last_hit = "-";
bool g_resist_on = true;
bool g_resist_sound = false;  // [statusfx] resist_sound: override\PFRESIST.WAV (spell_resist.wav) with the mantle
engine::Gl g_gl = {};
void(__stdcall* g_gen_mipmap)(unsigned) = nullptr;
bool g_gl_tried = false;
unsigned g_prog = 0, g_tex = 0;
int u_target = -1, u_tex = -1;
unsigned g_vfx_tex = 0, g_strip_prog = 0;  // flipbooks (data/vfx_atlas.bin); 0 = missing: strips are not drawn
int s_target = -1, s_tex = -1, u_mono = -1;

// Baldur's Gate II's own status animations are the engine VVCs PFG2HORR / PFG2CONF (override), with their
// BAMs and HD .HDS frames. The module only adds/removes them on the creature; their glow, light and HD
// come from the engine's own effect path / lighting module.
enum Bg2Bit : uint8_t { kBg2HorrorOn = 1, kBg2ConfusionOn = 2 };
Toggles g_opts;                    // the user's status sub-switches (no bg2 style bit)
bool g_bg2 = false;                // [statusfx] bg2: use the engine VVCs for horror and confusion
bool g_bg2_assets = false;         // PFG2HORR/ PFG2CONF VVCs and BAMs exist
std::map<int32_t, uint8_t> g_bg2_on;  // VVCs we currently have on each creature
int u_owner = -1, u_occ = -1, u_occ_on = -1, s_owner = -1, s_occ = -1, s_occ_on = -1;
int u_walls = -1, u_wall_bits = -1, s_walls = -1, s_wall_bits = -1, w_walls = -1, w_wall_bits = -1, w_occ = -1, w_occ_on = -1, w_owner = -1;
engine::WallMask g_wall;
unsigned g_warp_prog = 0, g_scene_tex = 0;  // distortion and arcs
int g_scene_w = 0, g_scene_h = 0;
int w_target = -1, w_scene = -1, w_origin = -1, w_px = -1, w_kind = -1;
bool g_warp_on = true, g_warp_tried = false, g_spell_on = true;
SpellWarps g_spells;
uint64_t g_warps[5] = {};  // drawn, per WarpKind
uint64_t g_spell_warps = 0;
std::string g_why = "not drawn yet";
uint64_t g_area = 0;
uint64_t g_last_tick = 0, g_last_scan = 0;
std::vector<int32_t> g_owners;  // creatures with particles or instances (draw list)
// probes
// Paralysis pulse: the outlines of this frame's paralyzed creatures (window px) and the area they cover.
bool g_pulse_on = true, g_pulse_tried = false;
std::vector<int32_t> g_paralyzed;
double g_pulse_t0 = 0;
unsigned g_mark_tex = 0, g_mark_fbo = 0, g_pulse_prog = 0;
int g_mark_w = 0, g_mark_h = 0, g_mark_prev = 0, g_mark_cmask[4] = {1, 1, 1, 1};
int p_target = -1, p_tex = -1, p_size = -1, p_px = -1, p_walls = -1, p_wall_bits = -1;
unsigned g_mask_tex = 0, g_mask_fbo = 0, g_mask_prog = 0;  // the pulse mask (kPulseMaskFs), from the creatures one by one
bool g_mark_held = false, g_front_on = true;  // the creature being marked is a paralyzed one; probe: 0 = the glow over everybody
int g_mark_blit[4] = {}, m_target = -1, m_tex = -1;
uint32_t g_pulse_wall = 0;  // walls in front of the paralyzed creatures (g_wall's bits)
uint64_t g_pulse_fronts = 0;  // creatures drawn in front of a paralyzed one
int g_mark_n = 0, g_mark_box[4] = {};  // creatures in the buffer this frame; union of their blits, draw space
uint64_t g_pulse_marks = 0, g_pulse_frames = 0;
uint64_t g_quads = 0, g_frames = 0, g_cut_glows = 0, g_blanked = 0, g_resists = 0, g_starts = 0;
std::string g_last = "-";

unsigned Compile(unsigned type, const char* src) {
  const unsigned s = g_gl.CreateShader(type);
  g_gl.ShaderSource(s, 1, &src, nullptr);
  g_gl.CompileShader(s);
  int ok = 0;
  g_gl.GetShaderiv(s, kCompileStatus, &ok);
  if (!ok) {
    char buf[1024] = {};
    g_gl.GetShaderInfoLog(s, sizeof buf - 1, nullptr, buf);
    Log("statusfx: shader failed: %s", buf);
    g_gl.DeleteShader(s);
    return 0;
  }
  return s;
}

// data/statusfx_atlas.bin (tools/make_statusfx_art.py): "PFA1", u16 w, h, cell, columns, zlib RGBA8.
bool LoadAtlas(std::vector<uint8_t>* rgba, int* w, int* h) {
  const std::string path = std::string(DataDir()) + "\\assets\\statusfx\\statusfx_atlas.bin";
  FILE* f = plat::OpenRead(plat::Local(path));
  if (!f) {
    g_why = "atlas missing: " + path;
    return false;
  }
  std::vector<uint8_t> in;
  uint8_t buf[65536];
  size_t n;
  while ((n = fread(buf, 1, sizeof buf, f)) > 0) in.insert(in.end(), buf, buf + n);
  fclose(f);
  auto u16 = [&](size_t o) { return int(in[o] | (in[o + 1] << 8)); };
  if (in.size() < 12 || in[0] != 'P' || in[1] != 'F' || in[2] != 'A' || in[3] != '1') {
    g_why = "atlas header";
    return false;
  }
  *w = u16(4), *h = u16(6);
  if (u16(8) != kAtlasCell || u16(10) != kAtlasCols || *w != kAtlasCell * kAtlasCols || *h != kAtlasCell * kAtlasRows) {
    g_why = "atlas layout differs from statusfx_logic.h";
    return false;
  }
  const size_t want = size_t(*w) * size_t(*h) * 4;
  if (!ZlibInflate(in.data() + 12, in.size() - 12, rgba, want) || rgba->size() != want) {
    g_why = "atlas data";
    return false;
  }
  return true;
}

unsigned Link(const char* vs, const char* fs) {
  const unsigned v = Compile(kVertexShader, vs), f = Compile(kFragmentShader, fs);
  if (!v || !f) return 0;
  const unsigned p = g_gl.CreateProgram();
  g_gl.AttachShader(p, v);
  g_gl.AttachShader(p, f);
  g_gl.LinkProgram(p);
  g_gl.DeleteShader(v);
  g_gl.DeleteShader(f);
  int ok = 0;
  g_gl.GetProgramiv(p, kLinkStatus, &ok);
  return ok ? p : 0;
}

std::string ReadAsset(const char* name) {
  std::ifstream f(plat::Local(std::string(DataDir()) + "\\assets\\statusfx\\" + name), std::ios::binary);
  return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

// data/vfx_atlas.bin (tools/make_vfx_atlas.py): "PFV1", u16 w, h, zlib RGBA8, premultiplied.
bool LoadStrips(std::vector<uint8_t>* rgba) {
  const std::string s = ReadAsset("vfx_atlas.bin");
  const uint8_t* in = reinterpret_cast<const uint8_t*>(s.data());
  if (s.size() < 8 || s.compare(0, 4, "PFV1") != 0 || (in[4] | in[5] << 8) != kVfxW || (in[6] | in[7] << 8) != kVfxH) return false;
  const size_t want = size_t(kVfxW) * kVfxH * 4;
  return ZlibInflate(in + 8, s.size() - 8, rgba, want) && rgba->size() == want;
}

unsigned NewAtlas(int w, int h, const uint8_t* rgba, int max_level) {
  unsigned tex = 0;
  g_gl.GenTextures(1, &tex);
  g_gl.BindTexture(kTexture2D, tex);
  g_gl.PixelStorei(kUnpackAlignment, 4);
  g_gl.PixelStorei(kUnpackRowLength, 0);
  g_gl.TexImage2D(kTexture2D, 0, kRgba, w, h, 0, kRgba, kUnsignedByte, rgba);
  g_gl.TexParameteri(kTexture2D, kWrapS, kClampToEdge);
  g_gl.TexParameteri(kTexture2D, kWrapT, kClampToEdge);
  g_gl.TexParameteri(kTexture2D, kMagFilter, kLinear);
  if (g_gen_mipmap) {
    g_gl.TexParameteri(kTexture2D, kMaxLevel, max_level);  // no further: cells would bleed into each other
    g_gen_mipmap(kTexture2D);
    g_gl.TexParameteri(kTexture2D, kMinFilter, kLinearMipLinear);
  } else {
    g_gl.TexParameteri(kTexture2D, kMinFilter, kLinear);
  }
  return tex;
}

// Both atlases are inflated on a thread from the install on (vfx_atlas.bin is 26 MB of RGBA: ~200 ms on the game thread
// in the area's first frame, 2026-12-10); the first frame only uploads them.
struct Decoded {
  bool atlas_ok = false, strips_ok = false;
  std::vector<uint8_t> atlas, strips;
  int w = 0, h = 0;
  std::string why;
  double ms = 0;
};
std::future<Decoded> g_decode;

Decoded DecodeAtlases() {
  const double t0 = plat::NowMs();
  Decoded d;
  d.atlas_ok = LoadAtlas(&d.atlas, &d.w, &d.h);
  d.why = g_why;  // LoadAtlas says why it failed there; the game thread copies it back
  d.strips_ok = LoadStrips(&d.strips);
  d.ms = plat::NowMs() - t0;
  return d;
}

unsigned g_strip_pending = 0;      // the flipbook texture while its rows go up
std::vector<uint8_t> g_strip_rgba;  // its pixels until then
int g_strip_row = 0, g_strip_frames = 0;
constexpr int kStripRowsPerFrame = 256;  // 2 MB a frame: 13 frames

// One slice of the flipbook atlas per drawn frame; the last one builds its mipmaps and turns the flipbooks on.
void PumpStrips() {
  if (!g_strip_pending) return;
  static auto sub = reinterpret_cast<void(__stdcall*)(unsigned, int, int, int, int, int, unsigned, unsigned, const void*)>(
      plat::GlProc("glTexSubImage2D"));
  if (!sub) {  // no slices: the whole picture at once
    g_gl.DeleteTextures(1, &g_strip_pending);
    g_strip_pending = 0;
    g_vfx_tex = NewAtlas(kVfxW, kVfxH, g_strip_rgba.data(), 3);
    g_strip_rgba = {};
    return;
  }
  perf::Scope timed("statusfx flipbook upload slice");
  engine::GlState saved;
  engine::SaveGlState(g_gl, &saved);
  g_gl.ActiveTexture(kTexture0);
  g_gl.BindTexture(kTexture2D, g_strip_pending);
  g_gl.PixelStorei(kUnpackAlignment, 4);
  g_gl.PixelStorei(kUnpackRowLength, 0);
  const int rows = std::min(kStripRowsPerFrame, kVfxH - g_strip_row);
  sub(kTexture2D, 0, 0, g_strip_row, kVfxW, rows, kRgba, kUnsignedByte, g_strip_rgba.data() + size_t(g_strip_row) * kVfxW * 4);
  g_strip_row += rows;
  ++g_strip_frames;
  if (g_strip_row >= kVfxH) {
    if (g_gen_mipmap) {
      g_gl.TexParameteri(kTexture2D, kMaxLevel, 3);  // no further: cells would bleed into each other
      g_gen_mipmap(kTexture2D);
      g_gl.TexParameteri(kTexture2D, kMinFilter, kLinearMipLinear);
    }
    g_vfx_tex = g_strip_pending;
    g_strip_pending = 0;
    g_strip_rgba = {};
    Log("statusfx: flipbooks uploaded over %d frames", g_strip_frames);
  }
  engine::RestoreGlState(g_gl, saved);
}

bool SetUpGl() {
  if (g_prog) return true;  if (g_gl_tried) return false;
  g_gl_tried = true;
  const std::string err = engine::LoadGl(&g_gl);
  if (!err.empty()) {
    g_why = "GL " + err;
    Log("statusfx: drawing off, %s", g_why.c_str());
    return false;
  }
  if (!engine::EngineProgram(0)) {
    g_why = "the engine runs without shaders";
    Log("statusfx: drawing off, %s", g_why.c_str());
    return false;
  }
  g_gen_mipmap = reinterpret_cast<void(__stdcall*)(unsigned)>(plat::GlProc("glGenerateMipmap"));
  perf::Scope timed("statusfx GL set-up");
  const double t0 = perf::NowMs();
  Decoded d = g_decode.valid() ? g_decode.get() : DecodeAtlases();
  const double waited = perf::NowMs() - t0;
  Log("statusfx: atlases inflated in %.0f ms on a thread (the first frame waited %.1f ms for them)", d.ms, waited);
  std::vector<uint8_t>& rgba = d.atlas;
  const int w = d.w, h = d.h;
  if (!d.atlas_ok) {
    g_why = d.why;
    Log("statusfx: drawing off, %s", g_why.c_str());
    return false;
  }
  const unsigned p = Link(kSpriteVs, kSpriteFs), sp = Link(kSpriteVs, kFsStrip);
  if (!p || !sp) {
    g_why = "shader";
    Log("statusfx: drawing off, a shader does not build");
    return false;
  }
  u_target = g_gl.GetUniformLocation(p, "u_target");
  u_tex = g_gl.GetUniformLocation(p, "u_tex");
  u_owner = g_gl.GetUniformLocation(p, "u_owner");
  u_occ = g_gl.GetUniformLocation(p, "u_occ");
  u_occ_on = g_gl.GetUniformLocation(p, "u_occ_on");
  u_walls = g_gl.GetUniformLocation(p, "u_walls");
  u_wall_bits = g_gl.GetUniformLocation(p, "u_wall_bits");
  engine::GlState saved;
  engine::SaveGlState(g_gl, &saved);
  g_gl.ActiveTexture(kTexture0);
  g_tex = NewAtlas(w, h, rgba.data(), 4);  // 128 px cells -> 8 px
  if (d.strips_ok) {  // 26 MB: uploaded a slice per frame (PumpStrips), not in the area's first frame (22 ms there)
    g_gl.GenTextures(1, &g_strip_pending);
    g_gl.BindTexture(kTexture2D, g_strip_pending);
    g_gl.TexImage2D(kTexture2D, 0, kRgba, kVfxW, kVfxH, 0, kRgba, kUnsignedByte, nullptr);
    g_gl.TexParameteri(kTexture2D, kWrapS, kClampToEdge);
    g_gl.TexParameteri(kTexture2D, kWrapT, kClampToEdge);
    g_gl.TexParameteri(kTexture2D, kMagFilter, kLinear);
    g_gl.TexParameteri(kTexture2D, kMinFilter, kLinear);
    g_strip_rgba = std::move(d.strips);
    g_strip_row = 0;
  }
  else Log("statusfx: assets\\statusfx\\vfx_atlas.bin missing or from another build: no fire, smoke, skulls or acid");
  engine::RestoreGlState(g_gl, saved);
  g_prog = p;
  g_strip_prog = sp;
  s_target = g_gl.GetUniformLocation(sp, "u_target");
  s_tex = g_gl.GetUniformLocation(sp, "u_tex");
  u_mono = g_gl.GetUniformLocation(sp, "u_mono");
  s_owner = g_gl.GetUniformLocation(sp, "u_owner");
  s_occ = g_gl.GetUniformLocation(sp, "u_occ");
  s_occ_on = g_gl.GetUniformLocation(sp, "u_occ_on");
  s_walls = g_gl.GetUniformLocation(sp, "u_walls");
  s_wall_bits = g_gl.GetUniformLocation(sp, "u_wall_bits");
  g_why = "ok";
  Log("statusfx: GL ready (atlas %dx%d, flipbooks %s, mipmaps %s)", w, h, g_strip_pending ? "uploading" : "missing",
      g_gen_mipmap ? "on" : "off");
  return true;
}

bool g_damage_on = false;  // [statusfx] damage
bool g_on = false;         // [statusfx] enabled

// --- per frame ---------------------------------------------------------------------------------------
void Remember(int32_t id) {
  if (std::find(g_owners.begin(), g_owners.end(), id) == g_owners.end()) g_owners.push_back(id);
}

void OnResist(int32_t target) {
  ++g_resists;
  if (!g_on || !g_resist_on) return;
  g_sys.Start(Fx::Mantle, target);
  Remember(target);
  if (g_resist_sound) sound::PlayUiSound(sound::UiSound::SpellResist);  // the game's mixer: its sliders reach it
  ++g_starts;
  g_last = "mantle";
  Log("statusfx: %X resisted a spell: mantle", static_cast<unsigned>(target));
}

// CGameEffectDamage::ApplyEffect took hit points (inside the engine's effect pass): kept for PreDraw.
void OnDamage(int32_t target, uint32_t bits, int amount) {
  if (!g_on || !g_damage_on) return;
  ++g_hit_events;
  if (g_pending.size() < 64) g_pending.push_back({target, bits, amount});
}

// Multiplayer: effects run on the PC that has the creature. It tells the others what they should see.
void OwnResist(int32_t target) {
  net::NetWriter w(net::NetMsg::Resist);
  w.Id(net::IdOf(target));
  net::Send(w.Bytes());
  OnResist(target);
}
void FarResist(int32_t, net::NetReader& r) {
  const int32_t id = net::Local(r.Id());
  if (r.Done() && id != -1) OnResist(id);
}
void OwnDamage(int32_t target, uint32_t bits, int amount) {
  net::NetWriter w(net::NetMsg::Damage);
  w.Id(net::IdOf(target)), w.U32(bits), w.I32(amount);
  net::Send(w.Bytes());
  OnDamage(target, bits, amount);
}
void FarDamage(int32_t, net::NetReader& r) {
  const int32_t id = net::Local(r.Id());
  const uint32_t bits = r.U32();
  const int amount = r.I32();
  if (r.Done() && id != -1) OnDamage(id, bits, amount);
}

void ThrowLight(Fx fx, float x, float y, float power, double now) {
  HitLight hl;
  if (!g_damage_light || !DamageLight(fx, &hl)) return;
  FlashLight f;
  f.x = x;
  f.y = y;
  f.z = hl.z;
  f.radius = hl.radius * PowerSize(power);
  const float bright = std::min(1.2f, 0.4f + 0.6f * power);
  f.r = hl.r * bright, f.g = hl.g * bright, f.b = hl.b * bright;
  f.t0 = now;
  f.attack = hl.attack;
  f.decay = hl.decay;
  f.flicker = hl.flicker;
  PushFlash(f);
  ++g_flashes;
}

// core/hit_fx.h: Ignus' Fire Blast and Flare land. They stand for the fire of the same blow (HandleHits leaves Burn out).
// `strength` (1 = full, 0.5 = the save held): its power drops (fewer particles, a dimmer light) and its size ends at that
// fraction of the common one.
bool ShowFire(int32_t id, bool blast, float strength) {
  engine::SpriteInfo sp;
  if (!g_on || !g_damage_on || (g_gl_tried && !g_prog) || !engine::GetSprite(id, &sp)) return false;
  for (Instance& in : g_sys.inst)
    if (in.owner == id && in.fx == Fx::Burn) in.stopping = true;
  const Fx fx = blast ? Fx::Blast : Fx::Flare;
  float power = 1.0f, size = 1.0f;
  HitStrength(blast ? 1.5f : 1.0f, strength, &power, &size);
  g_sys.Start(fx, id, power, size);
  Remember(id);
  ++g_starts;
  g_last = FxName(fx);
  int x = sp.x, y = sp.y;
  engine::InterpDrawPos(id, &x, &y);
  ThrowLight(fx, float(x), float(y), power, double(plat::TickMs()) / 1000.0);
  Log("statusfx: %X: %s", static_cast<unsigned>(id), FxName(fx));
  return true;
}

// The DMGTYPES ANIMATION1/2 rows: Icewind Dale's VVC/BAM names while that style is on, else the game's own.
bool ApplyDamageArt() {
  if (!g_art_saved) {
    bool ok = true;
    for (int i = 0; i < 6 && ok; ++i)
      ok = engine::ReadDamageAnimations(kArtRows[i], g_art_orig[i][0], g_art_orig[i][1]);
    if (!ok) return false;
    g_art_saved = true;
  }
  const bool iwd = g_on && g_damage_on && g_damage_iwd;
  for (int i = 0; i < 6; ++i) {
    if (iwd) {
      const IwdHitArt* a = IwdHitArtOf(kArtHits[i]);
      engine::WriteDamageAnimations(kArtRows[i], a->vvc, a->linger);
    } else {
      engine::WriteDamageAnimations(kArtRows[i], g_art_orig[i][0], g_art_orig[i][1]);
    }
  }
  return true;
}

// One Icewind Dale damage hit: its hit VVC and lingering BAM through the engine's own effect draw
// (so [hires] effects, glow and the lighting module see them), and its hit sound.
void PlayIwdHit(int32_t id, IwdHit hit, int amount, const engine::SpriteInfo& sp, int x, int y) {
  const IwdHitArt* art = IwdHitArtOf(hit);
  if (!art || !ApplyDamageArt()) return;
  const uint8_t duration = static_cast<uint8_t>(std::max(1, std::min(255, 3 * amount)));
  if (engine::PlayDamageHitEffect(id, art->effect, 0, duration)) ++g_hit_starts;
  const int xyz[3] = {x, y, 0};
  if (engine::PlaySoundFileAt(art->sound, 15, sp.area, xyz, nullptr)) ++g_iwd_sounds;
  ++g_iwd_hits;
  Log("statusfx: %X Icewind hit %s: %s, lingering %s, sound %s (%d ticks)", static_cast<unsigned>(id),
      FxName(hit == IwdHit::Fire ? Fx::Burn : hit == IwdHit::Cold ? Fx::Frost
                                               : hit == IwdHit::Electricity ? Fx::Shock : Fx::Corrode),
      art->vvc, art->linger[0] ? art->linger : "-", art->sound, duration);
}

// Damage hits -> their effects and light flashes.
void HandleHits(uint64_t area, double now) {
  for (PendingHit h : g_pending) {
    if (g_sys.Active(Fx::Blast, h.id) || g_sys.Active(Fx::Flare, h.id)) h.bits &= ~0x8u;  // that fire is burning already
    engine::SpriteInfo sp;
    if (!engine::GetSprite(h.id, &sp) || sp.area != area) continue;
    Fx all[8];
    const int k = DamageFx(h.bits, all);
    if (!k) continue;  // weapon or plain magic damage: nothing of ours
    std::string names;
    for (int i = 0; i < k; ++i) names += std::string(names.empty() ? "" : ",") + FxName(all[i]);
    g_last_hit = names;
    float power = DamagePower(h.amount);
    for (const Instance& in : g_sys.inst)  // with what hit it just before
      if (in.owner == h.id && in.amount > h.amount && std::find(all, all + k, in.fx) != all + k) power = std::max(power, in.power);
    int x = sp.x, y = sp.y;
    engine::InterpDrawPos(h.id, &x, &y);
    if (g_damage_iwd) {
      bool own = false;
      IwdHit seen[8];
      int seen_n = 0;
      for (int i = 0; i < k; ++i) {
        const IwdHit ih = IwdHitFor(all[i]);
        if (ih == IwdHit::None) {  // poison and stunning have no Icewind hit art: keep the particles
          own = true;
          g_sys.Start(all[i], h.id, power);
          Remember(h.id);
          ++g_hit_starts;
          ThrowLight(all[i], float(x), float(y), power, now);
          continue;
        }
        if (std::find(seen, seen + seen_n, ih) != seen + seen_n) continue;
        seen[seen_n++] = ih;
        PlayIwdHit(h.id, ih, h.amount, sp, x, y);
        ThrowLight(all[i], float(x), float(y), power, now);
      }
      Log("statusfx: %X takes %d damage of type %X (max HP %d): %s, power %.2f (%s)", static_cast<unsigned>(h.id),
          h.amount, h.bits, sp.max_hp, names.c_str(), power, own ? "Icewind Dale and particles" : "Icewind Dale");
      continue;
    }
    Fx started[8];
    const int n = g_hits.Hit(h.id, h.bits, h.amount, now, &g_sys, started);
    Remember(h.id);
    g_hit_starts += static_cast<uint64_t>(n);
    Log("statusfx: %X takes %d damage of type %X (max HP %d): %s, power %.2f%s", static_cast<unsigned>(h.id),
        h.amount, h.bits, sp.max_hp, names.c_str(), power, n ? "" : " (grows the running one)");
    for (int i = 0; i < n; ++i) {
      ThrowLight(started[i], float(x), float(y), power, now);
      if ((started[i] == Fx::Frost || started[i] == Fx::Rime) && g_ice_chips) g_ice_chips(h.id, power);
    }
  }
  g_pending.clear();
}

// States -> effects, and the engine's colour glows cut (10 times a second).
void Scan(double now) {
  std::vector<int32_t> held;
  std::set<int32_t> present;
  for (const engine::SpriteInfo& sp : engine::AllSprites()) {
    if (sp.area != g_area) continue;
    const int64_t st = engine::SpriteState(sp.id);
    if (st < 0) continue;
    present.insert(sp.id);
    const size_t before = g_sys.inst.size();
    g_watch.Step(sp.id, static_cast<uint32_t>(st), now, &g_sys);
    const Bg2Rings want = Bg2RingsFor(static_cast<uint32_t>(st), g_opts, g_bg2);
    const auto old = g_bg2_on.find(sp.id);
    uint8_t have = old == g_bg2_on.end() ? 0 : old->second;
    const auto sync_ring = [&](bool on, uint8_t bit, const char* res, const char* ring) {
      if (on && g_bg2_assets) {
        if (!(have & bit)) {
          // A ring from a save or from the other area may already be on the creature: drop it and add ours
          // after the snapshot, so AnchorHitVvcs draws the new one in front.
          engine::RemoveSpriteVVC(sp.id, res);
          engine::SnapshotHitVvc(sp.id);
        }
        if (engine::AddSpriteVVC(sp.id, res)) {
          if (!(have & bit)) Log("statusfx: %X BG2 %s ring on (%s)", static_cast<unsigned>(sp.id), ring, res);
          have |= bit;
        }
      } else {
        engine::RemoveSpriteVVC(sp.id, res);
        if (have & bit) Log("statusfx: %X BG2 %s ring off (%s)", static_cast<unsigned>(sp.id), ring, res);
        have &= static_cast<uint8_t>(~bit);
      }
    };
    sync_ring(want.horror, kBg2HorrorOn, kBg2HorrorVvc, "horror");
    sync_ring(want.confusion, kBg2ConfusionOn, kBg2ConfusionVvc, "confusion");
    if (have) g_bg2_on[sp.id] = have;
    else if (old != g_bg2_on.end()) g_bg2_on.erase(old);
    if (g_sys.inst.size() != before) {
      g_starts += g_sys.inst.size() - before;
      g_last = FxName(g_sys.inst.back().fx);
      Remember(sp.id);
      Log("statusfx: %X state %X: %s", static_cast<unsigned>(sp.id), static_cast<unsigned>(st), g_last.c_str());
    }
    std::vector<EffectInfo> effs;
    const std::vector<engine::EffectEntry> entries = engine::EffectEntries(sp.id);
    if (g_pulse_on && sp.alive && (st & tbc::kCondHelpless)) {
      std::vector<tbc::ConditionEffect> fx;
      for (const engine::EffectEntry& e : entries) fx.push_back({e.opcode, e.type, e.left, e.parent});
      if (!net::Mine(sp.id) ? tbc::RemoteParalyzed(sp.id) : tbc::IsParalyzed(static_cast<uint32_t>(st), fx)) held.push_back(sp.id);
    }
    for (const engine::EffectEntry& e : entries) {
      if (!IsGlowOpcode(e.opcode) && !ReplacedStateOpcode(e.opcode, g_cut.on) && e.opcode != 369 && e.opcode != 74)
        continue;
      EffectInfo i;
      i.key = e.key;
      i.opcode = e.opcode;
      i.type = e.type;
      i.equipped = e.equipped;
      i.parent = e.parent;
      i.res = e.res;
      effs.push_back(i);
    }
    const CutPlan plan = g_cut.Plan(sp.id, effs, now);
    // quiet the colour at once (a creature waiting for its turn keeps its effect clock still), and let the
    // effect end the engine's way when its clock runs
    for (uint64_t k : plan.expire) {
      const bool quiet = engine::QuietColorEffect(sp.id, k);
      engine::ExpireEffectNow(sp.id, k);
      if (quiet) ++g_cut_glows;
    }
    for (uint64_t k : plan.blank)
      if (engine::SetEffectResource(sp.id, k, kBlankBam)) {
        ++g_blanked;
        Log("statusfx: %X: blinding overlay blanked", static_cast<unsigned>(sp.id));
      }
  }
  // creatures gone from the area (destroyed, vanished): their loops and particles go with them
  for (auto it = g_bg2_on.begin(); it != g_bg2_on.end();)
    if (!present.count(it->first)) it = g_bg2_on.erase(it);
    else ++it;
  for (int32_t id : g_owners)
    if (!present.count(id)) g_cut.Forget(id), g_hits.Forget(id);
  if (const int n = g_watch.Keep(present, &g_sys))
    Log("statusfx: %d creature(s) gone from the area: their effects forgotten", n);
  if (held != g_paralyzed) {
    for (int32_t id : held)
      if (std::find(g_paralyzed.begin(), g_paralyzed.end(), id) == g_paralyzed.end())
        Log("statusfx: %X paralyzed: pulse on", static_cast<unsigned>(id));
    for (int32_t id : g_paralyzed)
      if (std::find(held.begin(), held.end(), id) == held.end()) Log("statusfx: %X pulse off", static_cast<unsigned>(id));
    if (g_paralyzed.empty()) g_pulse_t0 = now;
    g_paralyzed = held;
  }
}

// --- paralysis pulse: the marked creatures' pixels into our buffer (gl_world SetSpriteMark) ----------------
bool MarkWant(int ax, int ay, const int blit[4]) {
  if (g_paralyzed.empty() || !g_prog) return false;
  bool known = false;
  const int32_t who = engine::RenderingSprite(&known);
  bool hit = false;
  if (known) {
    hit = who != -1 && std::find(g_paralyzed.begin(), g_paralyzed.end(), who) != g_paralyzed.end();
  } else {
    float ox, oy;
    engine::WorldPassOffset(&ox, &oy);
    for (int32_t id : g_paralyzed) {
      int x = 0, y = 0;
      if (engine::InterpDrawPos(id, &x, &y)) hit |= SameFeet(ax + int(ox), ay + int(oy), x, y);
    }
  }
  std::copy(blit, blit + 4, g_mark_blit);
  g_mark_held = hit;
  if (!hit) {  // somebody else: only one drawn later over a paralyzed creature or its halo takes pixels from the glow
    constexpr int kHalo = 14;
    return g_front_on && g_mark_n && (!known || who != -1) && blit[0] < g_mark_box[2] + kHalo && blit[2] > g_mark_box[0] - kHalo &&
           blit[1] < g_mark_box[3] + kHalo && blit[3] > g_mark_box[1] - kHalo;
  }
  if (!g_mark_n) {
    std::copy(blit, blit + 4, g_mark_box);
  } else {
    g_mark_box[0] = std::min(g_mark_box[0], blit[0]), g_mark_box[1] = std::min(g_mark_box[1], blit[1]);
    g_mark_box[2] = std::max(g_mark_box[2], blit[2]), g_mark_box[3] = std::max(g_mark_box[3], blit[3]);
  }
  return true;
}

bool MarkBegin() {
  auto& gl = g_gl;
  int vp[4];
  gl.GetIntegerv(0x0BA2 /*viewport*/, vp);
  const int w = vp[0] + vp[2], h = vp[1] + vp[3];
  if (w <= 0 || h <= 0 || w > 16384 || h > 16384) return false;
  gl.GetIntegerv(0x8CA6 /*draw fbo*/, &g_mark_prev);
  if (w != g_mark_w || h != g_mark_h) {
    engine::GlState saved;
    engine::SaveGlState(gl, &saved);
    gl.ActiveTexture(kTexture0);
    auto target = [&](unsigned* tex, unsigned* fbo) {
      if (!*tex) gl.GenTextures(1, tex);
      if (!*fbo) gl.GenFramebuffers(1, fbo);
      gl.BindTexture(kTexture2D, *tex);
      gl.TexImage2D(kTexture2D, 0, 0x8058 /*RGBA8*/, w, h, 0, kRgba, kUnsignedByte, nullptr);
      gl.TexParameteri(kTexture2D, kWrapS, kClampToEdge);
      gl.TexParameteri(kTexture2D, kWrapT, kClampToEdge);
      gl.TexParameteri(kTexture2D, kMagFilter, kLinear);
      gl.TexParameteri(kTexture2D, kMinFilter, kLinear);
      gl.BindFramebuffer(0x8D40, *fbo);
      gl.FramebufferTexture2D(0x8D40, 0x8CE0, kTexture2D, *tex, 0);
      return gl.CheckFramebufferStatus(0x8D40) == 0x8CD5;
    };
    if (!g_mask_prog && (g_mask_prog = Link(kSpriteVs, kPulseMaskFs)) != 0) {
      m_target = gl.GetUniformLocation(g_mask_prog, "u_target");
      m_tex = gl.GetUniformLocation(g_mask_prog, "u_tex");
    }
    const bool complete = target(&g_mark_tex, &g_mark_fbo) && target(&g_mask_tex, &g_mask_fbo) && g_mask_prog;
    engine::RestoreGlState(gl, saved);
    if (!complete) {
      Log("statusfx: pulse buffer %dx%d incomplete: no paralysis pulse", w, h);
      g_pulse_on = false;
      g_paralyzed.clear();
      return false;
    }
    g_mark_w = w, g_mark_h = h;
  }
  gl.BindFramebuffer(0x8CA9 /*draw*/, g_mark_fbo);
  gl.GetIntegerv(0x0C23 /*colour writemask*/, g_mark_cmask);
  gl.ColorMask(1, 1, 1, 1);  // the engine draws with alpha writes off
  float cc[4];
  gl.GetFloatv(0x0C22, cc);
  const bool sc = gl.IsEnabled(kScissor) != 0;
  if (sc) gl.Disable(kScissor);
  gl.ClearColor(0, 0, 0, 0);
  if (!g_mark_n) {  // the frame's first: an empty mask
    gl.BindFramebuffer(0x8CA9 /*draw*/, g_mask_fbo);
    gl.Clear(0x4000);
    gl.BindFramebuffer(0x8CA9 /*draw*/, g_mark_fbo);
  }
  gl.Clear(0x4000);  // one creature at a time
  gl.ClearColor(cc[0], cc[1], cc[2], cc[3]);
  if (sc) gl.Enable(kScissor);
  if (g_mark_held) ++g_mark_n, ++g_pulse_marks;
  else ++g_pulse_fronts;
  return true;
}

void MarkEnd() {
  // The creature just drawn into the buffer goes over what the mask has: kPulseMaskFs.
  {
    auto& gl = g_gl;
    engine::GlState saved;
    engine::SaveGlState(gl, &saved);
    float st[4], ox, oy;
    engine::WorldMatrix(st);
    engine::WorldPassOffset(&ox, &oy);
    gl.BindFramebuffer(0x8CA9 /*draw*/, g_mask_fbo);
    gl.Viewport(0, 0, g_mark_w, g_mark_h);
    for (unsigned cap : {kScissor, kDepth, kCull, kStencil, kAlphaTest}) gl.Disable(cap);
    gl.UseProgram(g_mask_prog);
    gl.Uniform2f(m_target, float(g_mark_w), float(g_mark_h));
    gl.Uniform1i(m_tex, 0);
    gl.ActiveTexture(kTexture0);
    gl.BindTexture(kTexture2D, g_mark_tex);
    gl.Enable(kBlend);
    gl.BlendEquationSeparate(kFuncAdd, kFuncAdd);
    gl.BlendFuncSeparate(0x0302 /*SRC_ALPHA*/, 0x0303 /*1-SRC_ALPHA*/, kOne, kOne);
    gl.Color4f(g_mark_held ? 0.0f : 1.0f, g_mark_held ? 1.0f : 0.0f, 0, 1);
    float x0 = 0, y0 = 0, x1 = float(g_mark_w), y1 = float(g_mark_h);
    if (st[0] != 0 && st[1] != 0) {
      const lighting::ViewMap vm = lighting::MakeViewMap(g_mark_w, g_mark_h, st, ox, oy);
      lighting::ToPhys(vm, float(g_mark_blit[0]) + ox - 2, float(g_mark_blit[1]) + oy - 2, &x0, &y0);
      lighting::ToPhys(vm, float(g_mark_blit[2]) + ox + 2, float(g_mark_blit[3]) + oy + 2, &x1, &y1);
    }
    gl.Begin(kQuads);
    gl.TexCoord2f(0, 0);
    gl.Vertex2f(x0, y0);
    gl.Vertex2f(x1, y0);
    gl.Vertex2f(x1, y1);
    gl.Vertex2f(x0, y1);
    gl.End();
    gl.Color4f(1, 1, 1, 1);
    engine::RestoreGlState(gl, saved);
  }
  g_gl.ColorMask(g_mark_cmask[0] != 0, g_mark_cmask[1] != 0, g_mark_cmask[2] != 0, g_mark_cmask[3] != 0);
  g_gl.BindFramebuffer(0x8CA9 /*draw*/, unsigned(g_mark_prev));
}

void PreDraw() {
  if (!g_on) return;
  engine::ArmWorldComposite();
  g_mark_n = 0;
  if (!g_paralyzed.empty()) SetUpGl();  // before the creatures are drawn
  const uint64_t area = engine::WorldPassArea();
  const uint64_t now = plat::TickMs();
  float dt = g_last_tick ? float(std::min<uint64_t>(now - g_last_tick, 100)) / 1000.0f : 0.0f;
  g_last_tick = now;
  if (area != g_area) {  // another area: nothing carries over
    g_sys.Clear();
    g_watch.Clear();
    g_hits.Clear();
    g_pending.clear();
    g_spells.Clear();
    g_owners.clear();
    g_paralyzed.clear();
    engine::ClearHitVvcs();
    g_bg2_on.clear();  // Scan re-adds what this area's creatures still have, in front
    g_area = area;
    dt = 0;
  }
  if (!area) return;
  if (!g_pending.empty()) HandleHits(area, double(now) / 1000.0);
  engine::AnchorHitVvcs(area);
  if (now - g_last_scan >= 100) {
    g_last_scan = now;
    Scan(double(now) / 1000.0);
  }
  g_sys.Update(dt);
  g_owners.erase(std::remove_if(g_owners.begin(), g_owners.end(),
                                [](int32_t id) {
                                  if (g_sys.Count(id)) return false;
                                  for (const Instance& in : g_sys.inst)
                                    if (in.owner == id) return false;
                                  return true;
                                }),
                 g_owners.end());
}

// After the world pass: the Icewind hit VEF cells get their own object type back (see AnchorHitVvcs).
void PostDraw() { engine::RestoreHitVvcTypes(); }

// Distortions (arcs = false) or arcs, in the current GL state (saved by the caller).
void SetWallBits(int uniform, uint32_t bits) {
  float b[4];
  engine::WallBitsVec(bits, b);
  g_gl.Uniform4f(uniform, b[0], b[1], b[2], b[3]);
}

void DrawWarps(const std::vector<Warp>& warps, bool arcs, const engine::GlState& saved, const lighting::ViewMap& vm) {
  bool any = false;
  for (const Warp& w : warps) any |= (w.kind == WarpKind::Arc) == arcs;
  if (!any) return;
  auto& gl = g_gl;
  if (!g_warp_prog) {
    if (g_warp_tried) return;
    g_warp_tried = true;
    g_warp_prog = Link(kWarpVs, kWarpFs);
    if (!g_warp_prog) {
      Log("statusfx: distortion and arcs off, the shader does not build");
      return;
    }
    w_target = gl.GetUniformLocation(g_warp_prog, "u_target");
    w_scene = gl.GetUniformLocation(g_warp_prog, "u_scene");
    w_origin = gl.GetUniformLocation(g_warp_prog, "u_origin");
    w_px = gl.GetUniformLocation(g_warp_prog, "u_px");
    w_kind = gl.GetUniformLocation(g_warp_prog, "u_kind");
    w_walls = gl.GetUniformLocation(g_warp_prog, "u_walls");
    w_wall_bits = gl.GetUniformLocation(g_warp_prog, "u_wall_bits");
    w_occ = gl.GetUniformLocation(g_warp_prog, "u_occ");
    w_occ_on = gl.GetUniformLocation(g_warp_prog, "u_occ_on");
    w_owner = gl.GetUniformLocation(g_warp_prog, "u_owner");
  }
  const int vx = saved.viewport[0], vy = saved.viewport[1], vw = saved.viewport[2], vh = saved.viewport[3];
  gl.UseProgram(g_warp_prog);
  gl.Uniform2f(w_target, float(vw), float(vh));
  gl.Uniform2f(w_origin, float(vx), float(vy));
  gl.Uniform1f(w_px, 1.0f / std::fabs(vm.ax));
  gl.Uniform1i(w_scene, 0);
  gl.Uniform1i(w_walls, engine::kWallTexUnit);
  const bool occ = engine::OcclusionReady() && engine::OcclusionTex() != 0;
  gl.Uniform1i(w_occ, 1);
  gl.Uniform1i(w_occ_on, occ ? 1 : 0);
  gl.ActiveTexture(kTexture1);
  if (occ) gl.BindTexture(kTexture2D, engine::OcclusionTex());
  gl.ActiveTexture(kTexture0);
  if (arcs) {
    gl.BlendFuncSeparate(kOne, kOne, kOne, kOne);
  } else {
    if (!g_scene_tex || g_scene_w != vw || g_scene_h != vh) {
      if (!g_scene_tex) gl.GenTextures(1, &g_scene_tex);
      gl.BindTexture(kTexture2D, g_scene_tex);
      gl.TexImage2D(kTexture2D, 0, kRgba, vw, vh, 0, kRgba, kUnsignedByte, nullptr);
      gl.TexParameteri(kTexture2D, kWrapS, kClampToEdge);
      gl.TexParameteri(kTexture2D, kWrapT, kClampToEdge);
      gl.TexParameteri(kTexture2D, kMagFilter, kLinear);
      gl.TexParameteri(kTexture2D, kMinFilter, kLinear);
      g_scene_w = vw, g_scene_h = vh;
    }
    gl.BlendFuncSeparate(kSrcAlpha, kOneMinusSrcAlpha, kSrcAlpha, kOneMinusSrcAlpha);
  }
  const int k0 = arcs ? int(WarpKind::Arc) : int(WarpKind::Haze), k1 = arcs ? int(WarpKind::Arc) : int(WarpKind::Frost);
  for (int kind = k0; kind <= k1; ++kind) {
    bool begun = false;
    uint32_t wall = 0;  // of the open batch
    int slot = -1;
    for (const Warp& w : warps) {
      if (int(w.kind) != kind) continue;
      float nx = w.w * 0.5f, ny = 0, x2 = w.x, y1 = w.y - w.h * 0.5f, y2 = w.y + w.h * 0.5f;  // a rect ...
      if (arcs) {  // ... or a strip from one end to the other
        const float dx = w.x2 - w.x, dy = w.y2 - w.y, len = std::sqrt(dx * dx + dy * dy);
        if (len < 4) continue;
        nx = -dy / len * w.w * 0.5f, ny = dx / len * w.w * 0.5f;
        x2 = w.x2, y1 = w.y, y2 = w.y2;
      }
      const float c[4][2] = {{w.x - nx, y1 - ny}, {w.x + nx, y1 + ny}, {x2 + nx, y2 + ny}, {x2 - nx, y2 - ny}};
      if (begun && (w.wall != wall || w.slot != slot)) {  // other walls or creatures in front of it: a new batch, same scene copy
        gl.End();
        gl.Uniform1f(w_owner, float(slot = w.slot));
        SetWallBits(w_wall_bits, wall = w.wall);
        gl.Begin(kQuads);
      }
      if (!begun) {
        SetWallBits(w_wall_bits, wall = w.wall);
        gl.Uniform1f(w_owner, float(slot = w.slot));
        if (!arcs) {  // each kind bends what the one before left
          gl.BindFramebuffer(0x8CA8 /*read*/, unsigned(saved.draw_fbo));
          gl.BindTexture(kTexture2D, g_scene_tex);
          gl.CopyTexSubImage2D(kTexture2D, 0, 0, 0, vx, vy, vw, vh);
        }
        gl.Uniform1i(w_kind, kind);
        gl.Begin(kQuads);
        begun = true;
      }
      gl.Color4f(w.a, w.f, 0, 1);
      static const float kUv[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
      for (int i = 0; i < 4; ++i) {
        float px, py;
        lighting::ToPhys(vm, c[i][0], c[i][1], &px, &py);
        gl.TexCoord4f(kUv[i][0], kUv[i][1], w.seed, w.age);
        gl.Vertex2f(px, py);
      }
      ++g_warps[kind];
    }
    if (begun) gl.End();
  }
}

// The effect cells the engine drew this frame that a spellwarp.tsv row names.
void GatherSpellWarps(std::vector<Warp>* out) {
  if (!g_spell_on || g_spells.rows.empty()) return;
  int n = 0;
  const engine::EngineGlowDraw* d = engine::GlowDraws(&n);
  float ox, oy;
  engine::WorldPassOffset(&ox, &oy);
  std::vector<SpellDraw> draws;
  for (int i = 0; i < n; ++i) {
    if (!d[i].resref[0] || d[i].w <= 0 || d[i].h <= 0) continue;
    draws.push_back({d[i].resref, float(d[i].x) + ox + float(d[i].w) * 0.5f, float(d[i].y) + oy + float(d[i].h) * 0.5f,
                     float(d[i].w), float(d[i].h)});
  }
  const size_t before = out->size();
  const uint64_t shocks = g_spells.shocks;
  g_spells.Step(draws, double(plat::TickMs()) / 1000.0, out);
  g_spell_warps += out->size() - before;
  static int logged = 0;
  if (g_spells.shocks != shocks && logged++ < 40)
    Log("statusfx: shock wave %llu from a spell effect", static_cast<unsigned long long>(g_spells.shocks));
}

// The glow over the marked creatures, in the current GL state (saved by the caller).
void DrawPulse(const engine::GlState& saved, const lighting::ViewMap& vm) {
  if (!g_mark_n) return;
  auto& gl = g_gl;
  if (!g_pulse_prog) {
    if (g_pulse_tried) return;
    g_pulse_tried = true;
    g_pulse_prog = Link(kSpriteVs, kPulseFs);
    if (!g_pulse_prog) {
      Log("statusfx: paralysis pulse off, the shader does not build");
      return;
    }
    p_target = gl.GetUniformLocation(g_pulse_prog, "u_target");
    p_tex = gl.GetUniformLocation(g_pulse_prog, "u_tex");
    p_size = gl.GetUniformLocation(g_pulse_prog, "u_size");
    p_px = gl.GetUniformLocation(g_pulse_prog, "u_px");
    p_walls = gl.GetUniformLocation(g_pulse_prog, "u_walls");
    p_wall_bits = gl.GetUniformLocation(g_pulse_prog, "u_wall_bits");
  }
  gl.UseProgram(g_pulse_prog);
  gl.Uniform2f(p_target, float(saved.viewport[2]), float(saved.viewport[3]));
  gl.Uniform1i(p_tex, 0);
  gl.Uniform1i(p_walls, engine::kWallTexUnit);
  SetWallBits(p_wall_bits, g_pulse_wall);
  gl.Uniform2f(p_size, float(g_mark_w), float(g_mark_h));
  gl.Uniform1f(p_px, std::fabs(vm.ax) > 0 ? 1.0f / std::fabs(vm.ax) : 1.0f);
  gl.ActiveTexture(kTexture0);
  gl.BindTexture(kTexture2D, g_mask_tex);
  gl.BlendFuncSeparate(kOne, 0x0301 /*1-SRC_COLOR*/, kOne, kOne);
  float ox, oy;
  engine::WorldPassOffset(&ox, &oy);
  constexpr float kPad = 14;  // the halo
  const float x0 = float(g_mark_box[0]) + ox - kPad, y0 = float(g_mark_box[1]) + oy - kPad,
              x1 = float(g_mark_box[2]) + ox + kPad, y1 = float(g_mark_box[3]) + oy + kPad;
  const float xs[4] = {x0, x1, x1, x0}, ys[4] = {y0, y0, y1, y1};
  gl.Color4f(PulseAt(double(plat::TickMs()) / 1000.0 - g_pulse_t0), 0, 0, 1);
  gl.Begin(kQuads);
  for (int i = 0; i < 4; ++i) {
    float px, py;
    lighting::ToPhys(vm, xs[i], ys[i], &px, &py);
    gl.TexCoord2f(0, 0);
    gl.Vertex2f(px, py);
  }
  gl.End();
  ++g_pulse_frames;
}

void Draw() {
  if (!g_on) return;
  const uint64_t area = engine::WorldPassArea();
  if (!area || engine::SceneShown(area) < 0.04f) return;  // a spell has turned the world black
  if (!g_prog && !g_gl_tried) {  // set up in the first world frame, so the flipbooks are up before the first effect
    engine::EngineFlushBatch();
    SetUpGl();
  }
  if (g_prog) {
    PumpStrips();
  }
  std::vector<Quad> quads;
  std::vector<Warp> warps;
  if (g_warp_on) GatherSpellWarps(&warps);
  struct Owned {  // what each creature's effects added: its feet decide which walls hide them
    float x, y;
    size_t quads, quads_end, warps, warps_end;
  };
  std::vector<Owned> owned;
  for (int32_t id : g_owners) {
    engine::SpriteInfo sp;
    if (!engine::GetSprite(id, &sp) || sp.area != area || engine::HiddenSprite(sp, "status effects")) continue;
    Anchor a;
    int x = sp.x, y = sp.y;
    engine::InterpDrawPos(id, &x, &y);
    a.x = float(x);
    a.y = float(y);
    const int h = engine::SpriteTextHeight(id);
    a.head_px = h > 0 ? float(h) : 70.0f;
    const size_t first = quads.size(), first_warp = warps.size();
    g_sys.Draw(id, a, &quads, &warps);
    owned.push_back({a.x, a.y, first, quads.size(), first_warp, warps.size()});
    const int slot = engine::CreatureDrawSlot(id);  // issue #2: the owner's depth anchor for its quads
    for (size_t i = first_warp; i < warps.size(); ++i) warps[i].slot = int16_t(slot);
    float k[3];
    engine::SceneTint(area, x, y, k);
    for (size_t i = first; i < quads.size(); ++i) {  // solid things and smoke only as bright as the scene there
      Quad& q = quads[i];
      q.slot = int16_t(slot);
      if (q.lit <= 0) continue;
      q.r *= 1 - q.lit + q.lit * std::max(0.3f, k[0]);
      q.g *= 1 - q.lit + q.lit * std::max(0.3f, k[1]);
      q.b *= 1 - q.lit + q.lit * std::max(0.3f, k[2]);
    }
  }
  if (quads.empty() && warps.empty() && !g_mark_n) return;
  if (!quads.empty() || !warps.empty()) engine::OcclusionWant();  // effects to gate: keep the creature map coming
  engine::EngineFlushBatch();
  if (!SetUpGl()) return;
  auto& gl = g_gl;
  engine::GlState saved;
  engine::SaveGlState(gl, &saved);
  const int vw = saved.viewport[2], vh = saved.viewport[3];
  float st[4], ox, oy;
  engine::WorldMatrix(st);
  engine::WorldPassOffset(&ox, &oy);
  if (vw <= 0 || vh <= 0 || st[0] == 0 || st[1] == 0) {
    engine::RestoreGlState(gl, saved);
    return;
  }
  const lighting::ViewMap vm = lighting::MakeViewMap(vw, vh, st, ox, oy);
  g_pulse_wall = 0;
  if (g_wall.Begin(area, vm, vw, vh)) {  // walls: the owner's feet decide, as for its own sprite (engine/walls.h)
    for (const Owned& o : owned) {
      for (size_t i = o.quads; i < o.quads_end; ++i) {
        Quad& q = quads[i];
        const float r = 0.5f * std::sqrt(q.w * q.w + q.h * q.h);  // whatever its turn
        q.wall = g_wall.Bits(o.x, o.y, q.x - r, q.y - r, q.x + r, q.y + r);
      }
      for (size_t i = o.warps; i < o.warps_end; ++i) {
        Warp& w = warps[i];
        const bool arc = w.kind == WarpKind::Arc;
        const float hw = w.w * 0.5f, hh = arc ? hw : w.h * 0.5f, x2 = arc ? w.x2 : w.x, y2 = arc ? w.y2 : w.y;
        w.wall = g_wall.Bits(o.x, o.y, std::min(w.x, x2) - hw, std::min(w.y, y2) - hh, std::max(w.x, x2) + hw,
                             std::max(w.y, y2) + hh);
      }
    }
    for (int32_t id : g_paralyzed) {  // the halo of the paralysis glow
      int x, y;
      if (g_mark_n && engine::InterpDrawPos(id, &x, &y))
        g_pulse_wall |= g_wall.Bits(float(x), float(y), float(x) - 80, float(y) - 140, float(x) + 80, float(y) + 40);
    }
    g_wall.Render(saved, vm);
  }
  // Issue #2: draw in the owner's draw-slot order (stable: owners keep their order inside a slot) so the
  // batch loop can switch the shader's occlusion anchor once per owner instead of per quad.
  std::stable_sort(quads.begin(), quads.end(), [](const Quad& a, const Quad& b) {
    return a.slot != b.slot ? a.slot < b.slot : a.wall < b.wall;
  });
  if (!g_warp_on)  // arcs stay: they are the lightning itself
    warps.erase(std::remove_if(warps.begin(), warps.end(), [](const Warp& w) { return w.kind != WarpKind::Arc; }),
                warps.end());
  for (unsigned cap : {kScissor, kDepth, kCull, kStencil, kAlphaTest}) gl.Disable(cap);
  gl.ColorMask(1, 1, 1, 0);
  gl.Enable(kBlend);
  gl.BlendEquationSeparate(kFuncAdd, kFuncAdd);
  DrawPulse(saved, vm);
  DrawWarps(warps, false, saved, vm);
  const float cw = 1.0f / kAtlasCols, ch = 1.0f / kAtlasRows;
  // Issue #2: the occlusion map on texture unit 1 (the batch programs read it at gl_FragCoord); the
  // quads are in owner-slot order, so one batch per (draw state, owner slot) switches u_owner once.
  const bool occ = engine::OcclusionReady() && engine::OcclusionTex() != 0;
  if (occ) {
    gl.ActiveTexture(kTexture1);
    gl.BindTexture(kTexture2D, engine::OcclusionTex());
    gl.ActiveTexture(kTexture0);
  }
  int state = -1;   // 0 additive sprites, 1 normal ones, 2 flipbooks, 3 recoloured flipbooks
  int open_owner = -2;  // the open batch's owner slot; -2 = no batch open
  uint32_t open_wall = 0;
  unsigned open_tex = 0;
  auto open_batch = [&](const Quad& q, int want, unsigned tex) {
    if (state >= 0) gl.End();
    state = want;
    open_owner = q.slot;
    open_wall = q.wall;
    open_tex = tex;
    const bool strip = want >= 2;
    gl.UseProgram(strip ? g_strip_prog : g_prog);
    gl.Uniform2f(strip ? s_target : u_target, float(vw), float(vh));
    gl.Uniform1i(strip ? s_tex : u_tex, 0);
    if (strip) gl.Uniform1i(u_mono, q.mono ? 1 : 0);
    gl.Uniform1f(strip ? s_owner : u_owner, float(q.slot));
    gl.Uniform1i(strip ? s_occ : u_occ, 1);
    gl.Uniform1i(strip ? s_occ_on : u_occ_on, occ ? 1 : 0);
    gl.Uniform1i(strip ? s_walls : u_walls, engine::kWallTexUnit);
    SetWallBits(strip ? s_wall_bits : u_wall_bits, q.wall);
    gl.ActiveTexture(kTexture0);
    gl.BindTexture(kTexture2D, tex);
    if (want == 0) gl.BlendFuncSeparate(kSrcAlpha, kOne, kSrcAlpha, kOne);
    else if (want == 1) gl.BlendFuncSeparate(kSrcAlpha, kOneMinusSrcAlpha, kSrcAlpha, kOneMinusSrcAlpha);
    else gl.BlendFuncSeparate(kOne, kOneMinusSrcAlpha, kOne, kOneMinusSrcAlpha);
    gl.Begin(kQuads);
  };
  auto emit = [&](const Quad& q, float u0, float v0, float u1, float v1) {
    const float c = std::cos(q.rot), s = std::sin(q.rot), hw = q.w * 0.5f, hh = q.h * 0.5f;
    const float cx[4] = {-hw, hw, hw, -hw}, cy[4] = {-hh, -hh, hh, hh};
    const float tu[4] = {u0, u1, u1, u0}, tv[4] = {v0, v0, v1, v1};
    for (int i = 0; i < 4; ++i) {
      const float ax = q.x + cx[i] * c - cy[i] * s, ay = q.y + cx[i] * s + cy[i] * c;
      float px, py;
      lighting::ToPhys(vm, ax, ay, &px, &py);
      gl.TexCoord2f(tu[i], tv[i]);
      gl.Vertex2f(px, py);
    }
    ++g_quads;
  };
  for (const Quad& q : quads) {
    if (q.strip != kNoStrip && !g_vfx_tex) continue;
    const int want = q.strip == kNoStrip ? (q.additive ? 0 : 1) : (q.mono ? 3 : 2);
    const unsigned tex = q.strip == kNoStrip ? g_tex : g_vfx_tex;
    if (want != state || tex != open_tex || q.slot != open_owner || q.wall != open_wall) open_batch(q, want, tex);
    if (q.strip == kNoStrip) {
      gl.Color4f(q.r, q.g, q.b, q.a);
      const float u0 = (q.cell % kAtlasCols) * cw, v0 = (q.cell / kAtlasCols) * ch;
      emit(q, u0, v0, u0 + cw, v0 + ch);
      continue;
    }
    int n, cols, sx, sy, sw, sh, aw, ah;
    const StripDef& s = kStrips[q.strip];
    n = s.n, cols = s.cols, sx = s.x, sy = s.y, sw = s.w, sh = s.h, aw = kVfxW, ah = kVfxH;
    const int f0 = std::min(n - 1, std::max(0, int(q.frame)));
    const float mix = q.frame - float(f0);
    for (int k = 0; k < 2; ++k) {  // this frame and the next, each by its share
      const float a = q.a * (k ? mix : 1 - mix);
      if (a <= 0.003f) continue;
      const int f = (f0 + k) % n;
      const float x0 = float(sx + (f % cols) * sw), y0 = float(sy + (f / cols) * sh);
      gl.Color4f(q.r * a, q.g * a, q.b * a, a);
      emit(q, (x0 + 0.5f) / aw, (y0 + 0.5f) / ah, (x0 + sw - 0.5f) / aw, (y0 + sh - 0.5f) / ah);
    }
  }
  if (state >= 0) gl.End();
  DrawWarps(warps, true, saved, vm);
  ++g_frames;
  gl.Color4f(1, 1, 1, 1);
  engine::RestoreGlState(gl, saved);
}

// --- Lua probes --------------------------------------------------------------------------------------
// PSTF_StatusFx() -> effects running, particles, quads drawn, frames drawn, glows cut, overlays blanked,
// spells resisted, effects started, last effect name, GL status.
int __cdecl LuaState(engine::LuaState* L) {
  static uint64_t last_sig = ~0ull, calls = 0;  // log when something but the draw counters changed
  const uint64_t sig = g_sys.inst.size() * 1000003ull + g_cut_glows * 1009ull + g_blanked * 101ull + g_resists * 7ull + g_starts;
  if (sig != last_sig || ++calls % 200 == 1)
  Log("lua: PSTF_StatusFx -> inst %zu particles %zu quads %llu frames %llu cut %llu blanked %llu resists %llu "
      "starts %llu last %s gl %s",
      g_sys.inst.size(), g_sys.p.size(), static_cast<unsigned long long>(g_quads),
      static_cast<unsigned long long>(g_frames), static_cast<unsigned long long>(g_cut_glows),
      static_cast<unsigned long long>(g_blanked), static_cast<unsigned long long>(g_resists),
      static_cast<unsigned long long>(g_starts), g_last.c_str(), g_why.c_str());
  last_sig = sig;
  engine::LuaPushNumber(L, double(g_sys.inst.size()));
  engine::LuaPushNumber(L, double(g_sys.p.size()));
  engine::LuaPushNumber(L, double(g_quads));
  engine::LuaPushNumber(L, double(g_frames));
  engine::LuaPushNumber(L, double(g_cut_glows));
  engine::LuaPushNumber(L, double(g_blanked));
  engine::LuaPushNumber(L, double(g_resists));
  engine::LuaPushNumber(L, double(g_starts));
  engine::LuaPushString(L, g_last.c_str());
  engine::LuaPushString(L, g_why.c_str());
  return 10;
}

// PSTF_StatusFxOn(id) -> "fx,fx" running on that creature (loops still emitting), particles of it, the
// state bits the watcher saw, the overhead text height px.
int __cdecl LuaOn(engine::LuaState* L) {
  const int32_t id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  std::string names;
  for (const Instance& in : g_sys.inst)
    if (in.owner == id && !in.stopping) names += std::string(names.empty() ? "" : ",") + FxName(in.fx);
  const int n = g_sys.Count(id);
  const int h = engine::SpriteTextHeight(id);
  Log("lua: PSTF_StatusFxOn(%X) -> %s particles %d bits %X height %d", static_cast<unsigned>(id),
      names.empty() ? "-" : names.c_str(), n, g_watch.Bits(id), h);
  engine::LuaPushString(L, names.c_str());
  engine::LuaPushNumber(L, n);
  engine::LuaPushNumber(L, double(g_watch.Bits(id)));
  engine::LuaPushNumber(L, h);
  return 4;
}

// PSTF_StatusFxPlay(id, name[, power]) -> 1: plays an effect on a creature (screenshots; "stop:<name>" stops a loop).
int __cdecl LuaPlay(engine::LuaState* L) {
  const int32_t id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  std::string name = engine::LuaStringArg(L, 2);
  const bool stop = name.rfind("stop:", 0) == 0;
  if (stop) name = name.substr(5);
  Fx fx;
  engine::SpriteInfo sp;
  const bool ok = FxFromName(name, &fx) && engine::GetSprite(id, &sp);
  if (ok) {
    if (stop) g_sys.Stop(fx, id);
    else g_sys.Start(fx, id, float(engine::LuaNumberArg(L, 3, 1)));
    Remember(id);
    g_last = name;
  }
  Log("lua: PSTF_StatusFxPlay(%X, %s%s) -> %d", static_cast<unsigned>(id), stop ? "stop:" : "", name.c_str(), ok ? 1 : 0);
  engine::LuaPushNumber(L, ok ? 1 : 0);
  return 1;
}

// Test probe: PSTF_StatusFxApply(id, opcode, param1, param2, seconds) -> 1: one effect from no source, no
// save, timing 0 (lasts `seconds`), the engine's way (engine::ApplyEffect).
int __cdecl LuaApply(engine::LuaState* L) {
  const int32_t id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  engine::EffectSpec e;
  e.opcode = static_cast<uint16_t>(engine::LuaNumberArg(L, 2, 0));
  e.param1 = static_cast<uint32_t>(engine::LuaNumberArg(L, 3, 0));
  e.param2 = static_cast<uint32_t>(engine::LuaNumberArg(L, 4, 0));
  e.timing = 0;
  e.duration = static_cast<uint32_t>(engine::LuaNumberArg(L, 5, 10));
  const bool ok = engine::ApplyEffect(id, -1, e);
  Log("lua: PSTF_StatusFxApply(%X, op %u, %u, %X, %u s) -> %d", static_cast<unsigned>(id), e.opcode, e.param1,
      e.param2, e.duration, ok ? 1 : 0);
  engine::LuaPushNumber(L, ok ? 1 : 0);
  return 1;
}

// Probe: PSTF_StatusFxEffects(id) -> "op:type:parent:res:equipped:param1;..." of every effect on the creature (the
// glow cutter's view: type 4096 running timed, 6/7/8 delayed, others untimed).
int __cdecl LuaEffects(engine::LuaState* L) {
  const int32_t id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  std::string out;
  for (const engine::EffectEntry& e : engine::EffectEntries(id)) {
    char buf[96];
    snprintf(buf, sizeof buf, "%d:%u:%s:%s:%d:%X;", e.opcode, e.type, e.parent, e.res, e.equipped ? 1 : 0, e.param1);
    out += buf;
  }
  Log("lua: PSTF_StatusFxEffects(%X) -> %s", static_cast<unsigned>(id), out.c_str());
  engine::LuaPushString(L, out.c_str());
  return 1;
}

// PSTF_StatusFxHit(id, bits, amount) -> 1: a damage event as the engine's damage effect reports one (its
// effects and flash; no hit points taken).
int __cdecl LuaHit(engine::LuaState* L) {
  const int32_t id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  const uint32_t bits = static_cast<uint32_t>(engine::LuaNumberArg(L, 2, 0));
  const int amount = static_cast<int>(engine::LuaNumberArg(L, 3, 5));
  engine::SpriteInfo sp;
  const bool ok = engine::GetSprite(id, &sp);
  if (ok) OwnDamage(id, bits, amount);
  Log("lua: PSTF_StatusFxHit(%X, %X, %d) -> %d", static_cast<unsigned>(id), bits, amount, ok ? 1 : 0);
  engine::LuaPushNumber(L, ok ? 1 : 0);
  return 1;
}

// PSTF_StatusFxHits() -> damage events seen, hit effects started, light flashes thrown, frames the lighting
// pass drew a flash, flashes in flight, the last hit's effect names.
int __cdecl LuaHits(engine::LuaState* L) {
  Log("lua: PSTF_StatusFxHits -> events %llu starts %llu flashes %llu lit frames %llu live %zu last %s",
      static_cast<unsigned long long>(g_hit_events), static_cast<unsigned long long>(g_hit_starts),
      static_cast<unsigned long long>(g_flashes), g_flash_lit_frames, g_flash_lights.size(), g_last_hit.c_str());
  engine::LuaPushNumber(L, double(g_hit_events));
  engine::LuaPushNumber(L, double(g_hit_starts));
  engine::LuaPushNumber(L, double(g_flashes));
  engine::LuaPushNumber(L, double(g_flash_lit_frames));
  engine::LuaPushNumber(L, double(g_flash_lights.size()));
  engine::LuaPushString(L, g_last_hit.c_str());
  return 6;
}

// PSTF_StatusFxIwd() -> Icewind hit style on, Icewind hits started, sounds played, the fire, electricity,
// cold and acid rows' ANIMATION1/2 now (PFFIREH / PFFIREL etc. when patched, the game's own when not), then
// the VVC anchor counts. The original 11 return values keep their places; the cold and acid names come last.
int __cdecl LuaIwd(engine::LuaState* L) {
  char a1[9] = {}, a2[9] = {}, e1[9] = {}, e2[9] = {}, c1[9] = {}, c2[9] = {}, d1[9] = {}, d2[9] = {};
  const bool read = engine::ReadDamageAnimations(0, a1, a2) && engine::ReadDamageAnimations(5, e1, e2) &&
                    engine::ReadDamageAnimations(6, c1, c2) && engine::ReadDamageAnimations(8, d1, d2);
  int tracked = 0, gap = -1, deferred = 0;
  uint64_t moved = 0;
  engine::HitVvcAnchorStats(&tracked, &moved, &gap, &deferred);
  Log("lua: PSTF_StatusFxIwd -> iwd %d hits %llu sounds %llu fire %s/%s electricity %s/%s cold %s/%s acid %s/%s%s; "
      "VVC anchored %d, moved %llu, gap %d, deferred %d", g_damage_iwd ? 1 : 0,
      static_cast<unsigned long long>(g_iwd_hits), static_cast<unsigned long long>(g_iwd_sounds), a1, a2, e1, e2,
      c1, c2, d1, d2, read ? "" : " (no rule table)", tracked, static_cast<unsigned long long>(moved), gap, deferred);
  engine::LuaPushNumber(L, g_damage_iwd ? 1 : 0);
  engine::LuaPushNumber(L, double(g_iwd_hits));
  engine::LuaPushNumber(L, double(g_iwd_sounds));
  engine::LuaPushString(L, a1);
  engine::LuaPushString(L, a2);
  engine::LuaPushString(L, e1);
  engine::LuaPushString(L, e2);
  engine::LuaPushNumber(L, tracked);
  engine::LuaPushNumber(L, double(moved));
  engine::LuaPushNumber(L, gap);
  engine::LuaPushNumber(L, deferred);
  engine::LuaPushString(L, c1);
  engine::LuaPushString(L, c2);
  engine::LuaPushString(L, d1);
  engine::LuaPushString(L, d2);
  return 15;
}

// [hires] effects as the ini says now (the in-game panel may have changed it since the start); PSTF_HIRES=0
// is the one run without any HD art.
bool HiresEffectsOn() {
  bool on = IniBool(ConfigOnDisk(), "hires.effects", false);
  if (plat::EnvVar("PSTF_HIRES").rfind("0", 0) == 0) on = false;
  return on;
}

// PSTF_StatusFxBg2([quiet]) -> "bg2 1 assets 1 hires 1 vvc 1 bam 1 rings 2 H2 C1": the style switch, whether the
// PF VVCs and BAMs are installed, the HD switch, and the rings this module currently has on creatures. The
// files are checked once in Install (filesystem, before the engine's resource manager is up).
int __cdecl LuaBg2(engine::LuaState* L) {
  int h = 0, c = 0;
  for (const auto& [id, bits] : g_bg2_on) {
    h += (bits & kBg2HorrorOn) != 0;
    c += (bits & kBg2ConfusionOn) != 0;
  }
  char b[256];
  snprintf(b, sizeof b, "bg2 %d assets %d hires %d vvc %d bam %d rings %d H%d C%d", g_bg2 ? 1 : 0,
           g_bg2_assets ? 1 : 0, HiresEffectsOn() ? 1 : 0, g_bg2_assets ? 1 : 0, g_bg2_assets ? 1 : 0, h + c, h, c);
  if (engine::LuaNumberArg(L, 1, 0) == 0) Log("lua: PSTF_StatusFxBg2 -> %s", b);
  engine::LuaPushString(L, b);
  return 1;
}

// PSTF_StatusFxPulseMask(x, y, w, h) -> px of that area rect where a paralyzed creature is frontmost, px where another one
// stands in front of it (the last frame's pulse mask, -1 = none yet), creatures drawn in front so far.
int __cdecl LuaPulseMask(engine::LuaState* L) {
  int held = -1, front = -1;
  if (g_mask_fbo && g_mark_w > 0) {
    auto& gl = g_gl;
    float st[4], ox = 0, oy = 0;
    engine::WorldTransformSnapshot(st, &ox, &oy);
    if (st[0] != 0 && st[1] != 0) {
      const lighting::ViewMap vm = lighting::MakeViewMap(g_mark_w, g_mark_h, st, ox, oy);
      const float ax = float(engine::LuaNumberArg(L, 1, 0)), ay = float(engine::LuaNumberArg(L, 2, 0));
      float xa, ya, xb, yb;
      lighting::ToPhys(vm, ax, ay, &xa, &ya);
      lighting::ToPhys(vm, ax + float(engine::LuaNumberArg(L, 3, 1)), ay + float(engine::LuaNumberArg(L, 4, 1)), &xb, &yb);
      const int x0 = std::max(0, int(std::min(xa, xb))), x1 = std::min(g_mark_w, int(std::max(xa, xb)) + 1);
      const int y0 = std::max(0, int(std::min(ya, yb))), y1 = std::min(g_mark_h, int(std::max(ya, yb)) + 1);
      held = front = 0;
      if (x1 > x0 && y1 > y0) {
        std::vector<unsigned char> px(size_t(x1 - x0) * size_t(y1 - y0) * 4);
        engine::GlState saved;
        engine::SaveGlState(gl, &saved);
        gl.BindFramebuffer(0x8CA8 /*read*/, g_mask_fbo);
        gl.PixelStorei(0x0D05 /*pack alignment*/, 1);
        gl.ReadPixels(x0, y0, x1 - x0, y1 - y0, kRgba, kUnsignedByte, px.data());
        engine::RestoreGlState(gl, saved);
        for (size_t i = 0; i < px.size(); i += 4) front += px[i] > 127, held += px[i + 1] > 127;
      }
    }
  }
  Log("lua: PSTF_StatusFxPulseMask -> held %d px, in front %d px, %llu creatures drawn in front", held, front,
      static_cast<unsigned long long>(g_pulse_fronts));
  engine::LuaPushNumber(L, held);
  engine::LuaPushNumber(L, front);
  engine::LuaPushNumber(L, double(g_pulse_fronts));
  return 3;
}

// PSTF_StatusFxPulse([on[, front]]) -> on, paralyzed creatures in the area, creature draws marked, frames with the glow, their ids ("X,Y").
// front: 0 = the glow also lies over creatures in front of the paralyzed one, as it did (A/B in tests).
int __cdecl LuaPulse(engine::LuaState* L) {
  const double on = engine::LuaNumberArg(L, 1, -1);
  if (on >= 0) g_pulse_on = on != 0;
  const double front = engine::LuaNumberArg(L, 2, -1);
  if (front >= 0) g_front_on = front != 0;
  std::string ids;
  for (int32_t id : g_paralyzed) ids += (ids.empty() ? "" : ",") + std::to_string(id);
  Log("lua: PSTF_StatusFxPulse -> on %d, paralyzed %s, marks %llu, frames %llu", g_pulse_on ? 1 : 0, ids.empty() ? "-" : ids.c_str(),
      static_cast<unsigned long long>(g_pulse_marks), static_cast<unsigned long long>(g_pulse_frames));
  engine::LuaPushNumber(L, g_pulse_on ? 1 : 0);
  engine::LuaPushNumber(L, double(g_paralyzed.size()));
  engine::LuaPushNumber(L, double(g_pulse_marks));
  engine::LuaPushNumber(L, double(g_pulse_frames));
  engine::LuaPushString(L, ids.c_str());
  return 5;
}

// PSTF_StatusFxWarp([on]) -> on, haze, shock, frost, arc quads drawn, warps on engine spells, spell shock waves.
// on: 0/1 = distortion off / on (A/B in tests; arcs stay).
int __cdecl LuaWarp(engine::LuaState* L) {
  const double on = engine::LuaNumberArg(L, 1, -1);
  if (on >= 0) g_warp_on = on != 0;
  Log("lua: PSTF_StatusFxWarp -> on %d haze %llu shock %llu frost %llu arc %llu spells %llu waves %llu", g_warp_on ? 1 : 0,
      static_cast<unsigned long long>(g_warps[1]), static_cast<unsigned long long>(g_warps[2]),
      static_cast<unsigned long long>(g_warps[3]), static_cast<unsigned long long>(g_warps[4]),
      static_cast<unsigned long long>(g_spell_warps), static_cast<unsigned long long>(g_spells.shocks));
  engine::LuaPushNumber(L, g_warp_on ? 1 : 0);
  for (int i = 1; i <= 4; ++i) engine::LuaPushNumber(L, double(g_warps[i]));
  engine::LuaPushNumber(L, double(g_spell_warps));
  engine::LuaPushNumber(L, double(g_spells.shocks));
  return 7;
}

// Each part's hooks and data go in the first time it is on. False = its site differs.
bool ResistPart(bool on) {
  if (on) {
    if (!engine::InstallRollHooks()) return false;
    engine::SetResistListener(&OwnResist);
  }
  g_resist_on = on;
  return true;
}

void ResistSound(bool on) { g_resist_sound = on; }

bool DamagePart(bool on) {
  static bool in = false;
  if (on && !in && !(in = engine::InstallDamageListener(&OwnDamage))) return false;
  g_damage_on = on;
  g_show_fire = &ShowFire;
  return true;
}

void SpellPart(bool on) {
  if (on && g_spells.rows.empty()) g_spells.rows = ParseSpellWarps(ReadAsset("spellwarp.tsv"));
  g_spell_on = on;
}

bool PulsePart(bool on) {
  if (on) {
    if (!engine::InstallGlowGather()) return false;
    engine::SetSpriteMark(&MarkWant, &MarkBegin, &MarkEnd);
  }
  g_pulse_on = on;
  return true;
}

// The watcher only runs the module's own particles. While the BG2 style is on, its fear/confusion particles
// are suppressed and the engine VVCs carry those two states; the glow cutter still replaces their spell glow.
void SyncToggles() {
  g_watch.on = g_opts;
  if (g_bg2) g_watch.on.fear = g_watch.on.confusion = false;
  g_cut.on = g_opts;
}

// Remove both BG2 rings from every creature in the loaded area (switch off/on, bg2 on/off). Cheap when no
// creature has a VVC container: the engine returns at once.
void ClearBg2Rings() {
  for (const engine::SpriteInfo& sp : engine::AllSprites()) {
    engine::RemoveSpriteVVC(sp.id, kBg2HorrorVvc);
    engine::RemoveSpriteVVC(sp.id, kBg2ConfusionVvc);
  }
  g_bg2_on.clear();
}

// Nothing of the effects running now carries over a switch off or on.
void ClearAll() {
  g_sys.Clear(), g_watch.Clear(), g_hits.Clear(), g_spells.Clear();
  g_pending.clear(), g_owners.clear(), g_paralyzed.clear();
  engine::ClearHitVvcs();
  ClearBg2Rings();
  g_last_tick = 0;
}

// The in-game options panel ([statusfx] keys read at each use).
void LiveStatusFx(std::string_view id, int v) {
  const bool on = v != 0;
  bool ok = true;
  Toggles& t = g_opts;
  if (id == "statusfx.fear") t.fear = on;
  else if (id == "statusfx.stun") t.stun = on;
  else if (id == "statusfx.blind") t.blind = on;
  else if (id == "statusfx.poison") t.poison = on;
  else if (id == "statusfx.silence") t.silence = on;
  else if (id == "statusfx.confusion") t.confusion = on;
  else if (id == "statusfx.bg2") {
    ok = !on || g_bg2_assets;
    g_bg2 = on && g_bg2_assets;
    if (ok) ClearAll();  // running states start again with the other art
  }
  else if (id == "statusfx.size") g_sys.scale = float(std::max(25, std::min(400, v))) / 100.0f;
  else if (id == "statusfx.distortion") g_warp_on = on;
  else if (id == "statusfx.spell_distortion") SpellPart(on);
  else if (id == "statusfx.damage_light") g_damage_light = on;
  else if (id == "statusfx.paralysis") ok = !g_on || PulsePart(on);  // off as a whole: read again when it comes on
  else if (id == "statusfx.resist") ok = !g_on || ResistPart(on);
  else if (id == "statusfx.resist_sound") ResistSound(on);
  else if (id == "statusfx.damage_iwd") g_damage_iwd = on;
  else if (id == "statusfx.damage") {
    ok = !g_on || DamagePart(on);
    ApplyDamageArt();
  }
  if (id == "statusfx.damage_iwd" && g_on) ApplyDamageArt();
  SyncToggles();
  Log("statusfx: %.*s = %d from the options panel", static_cast<int>(id.size()), id.data(), v);
  if (!ok) LiveFailed();
}

// Reads every setting and puts the hooks in: at the start, or when the options panel switches it on.
void Install(const IniMap& ini) {
  g_opts.fear = IniBool(ini, "statusfx.fear", true);
  g_opts.stun = IniBool(ini, "statusfx.stun", true);
  g_opts.blind = IniBool(ini, "statusfx.blind", true);
  g_opts.poison = IniBool(ini, "statusfx.poison", true);
  g_opts.silence = IniBool(ini, "statusfx.silence", true);
  g_opts.confusion = IniBool(ini, "statusfx.confusion", true);
  const bool want_bg2 = IniBool(ini, "statusfx.bg2", true);
  if (!g_bg2_assets) {
    // A file check, not dimmResourceExists: module install runs before the engine's resource manager is up.
    const auto present = [](const char* name) {
      return plat::Exists(plat::LocalAnyCase(plat::GameDir() / "override" / name));
    };
    g_bg2_assets = present("PFG2HORR.VVC") && present("PFG2CONF.VVC") && present("PFG2HORR.BAM") &&
                   present("PFG2CONF.BAM");
  }
  g_bg2 = want_bg2 && g_bg2_assets;
  if (want_bg2 && !g_bg2_assets)
    Log("statusfx: PFG2HORR/PFG2CONF VVC or BAM missing: BG2 art off, own effects on");
  g_cut.on = g_opts;
  SyncToggles();
  g_watch.repeat = float(std::max(0, std::min(600, IniInt(ini, "statusfx.repeat", 6))));
  g_cut.cut_after = float(std::max(0, std::min(600, IniInt(ini, "statusfx.glow_seconds", 2))));
  g_sys.scale = float(std::max(25, std::min(400, IniInt(ini, "statusfx.size", 100)))) / 100.0f;
  g_sys.rng.s = uint32_t(plat::TickMs()) | 1u;
  ResistSound(IniBool(ini, "statusfx.resist_sound", true));
  g_resist_on = false;
  if (!ResistPart(IniBool(ini, "statusfx.resist", true))) Log("statusfx: CheckSave hook failed: no spell mantle");
  g_damage_light = IniBool(ini, "statusfx.damage_light", true);
  g_damage_iwd = IniBool(ini, "statusfx.damage_iwd", true);
  g_damage_on = false;
  if (!DamagePart(IniBool(ini, "statusfx.damage", true))) Log("statusfx: damage hook failed: no hit effects");
  ApplyDamageArt();
  g_warp_on = IniBool(ini, "statusfx.distortion", true);
  SpellPart(IniBool(ini, "statusfx.spell_distortion", true));
  Log("statusfx: distortion %d, on spells %d (%zu rows)", g_warp_on ? 1 : 0, g_spell_on ? 1 : 0, g_spells.rows.size());
  g_pulse_on = false;
  if (!PulsePart(IniBool(ini, "statusfx.paralysis", true))) Log("statusfx: creature draw hooks failed: no paralysis pulse");
  static bool in = false;
  if (!in) {
    in = true;
    net::On(net::NetMsg::Damage, &FarDamage);
    net::On(net::NetMsg::Resist, &FarResist);
    const bool draw = engine::InstallWorldPreDraw(&PreDraw) && engine::InstallWorldComposite(&Draw, 65);
    if (!engine::InstallSpriteDrawHook()) Log("statusfx: CGameSprite::Render differs: who stands in front goes by the feet");
    if (draw && !engine::InstallWorldPostDraw(&PostDraw))
      Log("statusfx: post-draw hook failed (Icewind hit VVC object types are restored at the next pre-draw)");
    if (!draw) Log("statusfx: draw hooks failed (effects are computed but not drawn)");
    if (draw) g_decode = std::async(std::launch::async, &DecodeAtlases);
    dev::AddLuaFunction("PSTF_StatusFx", &LuaState);
    dev::AddLuaFunction("PSTF_StatusFxOn", &LuaOn);
    dev::AddLuaFunction("PSTF_StatusFxPlay", &LuaPlay);
    dev::AddLuaFunction("PSTF_StatusFxApply", &LuaApply);
    dev::AddLuaFunction("PSTF_StatusFxEffects", &LuaEffects);
    dev::AddLuaFunction("PSTF_StatusFxHit", &LuaHit);
    dev::AddLuaFunction("PSTF_StatusFxHits", &LuaHits);
    dev::AddLuaFunction("PSTF_StatusFxIwd", &LuaIwd);
    dev::AddLuaFunction("PSTF_StatusFxWarp", &LuaWarp);
    dev::AddLuaFunction("PSTF_StatusFxBg2", &LuaBg2);
    dev::AddLuaFunction("PSTF_StatusFxPulse", &LuaPulse);
    dev::AddLuaFunction("PSTF_StatusFxPulseMask", &LuaPulseMask);
  }
  Log("statusfx: installed (fear %d stun %d blind %d poison %d silence %d confusion %d bg2 %d resist %d, damage %d icewind %d "
      "light %d, glows %.0f s, repeat %.0f s, size %.2f)",
      g_opts.fear, g_opts.stun, g_opts.blind, g_opts.poison, g_opts.silence, g_opts.confusion, g_bg2 ? 1 : 0,
      g_resist_on ? 1 : 0, g_damage_on ? 1 : 0,
      g_damage_iwd ? 1 : 0, g_damage_light ? 1 : 0, g_cut.cut_after, g_watch.repeat, g_sys.scale);
}

void LiveEnabled(std::string_view, int v) {
  ClearAll();
  g_on = v != 0;
  if (g_on) Install(ConfigOnDisk());
  else ApplyDamageArt();
  Log("statusfx: %s from the options panel", g_on ? "on" : "off");
}

}  // namespace

void InstallStatusFx(const IniMap& ini) {
  g_on = IniBool(ini, "statusfx.enabled", false);
  if (g_on) Install(ini);
  else Log("statusfx: disabled in ini");
  RegisterLive("statusfx.enabled", &LiveEnabled);
  for (const char* id : {"statusfx.fear", "statusfx.stun", "statusfx.blind", "statusfx.poison", "statusfx.silence", "statusfx.confusion",
                         "statusfx.bg2", "statusfx.size", "statusfx.distortion", "statusfx.spell_distortion", "statusfx.damage",
                         "statusfx.damage_iwd", "statusfx.damage_light", "statusfx.paralysis", "statusfx.resist",
                         "statusfx.resist_sound"})
    RegisterLive(id, &LiveStatusFx);
}

}  // namespace pstf::statusfx
