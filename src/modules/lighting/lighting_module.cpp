// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Contributors to the GemRB project <https://gemrb.org> (shader math, LightFS)
#include "modules/net/spell_sync.h"
#include "modules/lighting/lighting_module.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <future>
#include <initializer_list>
#include <iterator>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/bg_loads.h"
#include "core/perf.h"
#include "core/unpack.h"
#include "core/flash_lights.h"
#include "core/install_check.h"
#include "core/config.h"
#include "core/live_options.h"
#include "core/log.h"
#include "core/shot.h"
#include "engine/frame.h"
#include "engine/gl_world.h"
#include "engine/hires_tiles.h"
#include "engine/lua.h"
#include "engine/combat.h"
#include "engine/render.h"
#include "engine/sprites.h"
#include "engine/walls.h"
#include "engine/world.h"
#include "modules/atmosphere/atmosphere_module.h"
#include "modules/atmosphere/particles.h"
#include "modules/dev/lua_bridge.h"
#include "modules/lighting/lighting_logic.h"
#include "modules/lighting/sprite_depth.h"
#include "modules/lighting/volume_fog.h"
#include "platform/files.h"
#include "platform/platform.h"

namespace pstf::lighting {
namespace {

// GL enums.
constexpr unsigned kTex2D = 0x0DE1, kTexture0 = 0x84C0, kFramebuffer = 0x8D40, kColorAttach0 = 0x8CE0,
                   kFbComplete = 0x8CD5, kRgba = 0x1908, kRgb = 0x1907, kRed = 0x1903, kRgba8 = 0x8058,
                   kRgb8 = 0x8051, kR8 = 0x8229, kR32F = 0x822E, kRgba16F = 0x881A, kFloat = 0x1406,
                   kUByte = 0x1401, kMinFilter = 0x2801, kMagFilter = 0x2800, kNearest = 0x2600,
                   kLinear = 0x2601, kWrapS = 0x2802, kWrapT = 0x2803, kClampEdge = 0x812F, kColorBit = 0x4000,
                   kBlend = 0x0BE2, kScissor = 0x0C11, kDepth = 0x0B71, kCull = 0x0B44, kStencil = 0x0B90,
                   kAlphaTest = 0x0BC0, kDither = 0x0BD0, kOne = 1, kZero = 0, kFuncAdd = 0x8006,
                   kQuads = 0x0007, kVertexShader = 0x8B31, kFragmentShader = 0x8B30, kCompileStatus = 0x8B81,
                   kLinkStatus = 0x8B82, kUnpackAlign = 0x0CF5, kPackAlign = 0x0D05, kUnpackRow = 0x0CF2,
                   kViewport = 0x0BA2, kVersion = 0x1F02;

struct Settings {
  bool baked_lights = true, height_map = true, occlusion = true, area_normals = true, key_light = true;
  float light_gain = 1.0f, ambient = 1.0f, normal_strength = 0.8f, max_light = 1.25f, keep = 0.6f;
  int occlusion_steps = 16, budget = 64;
  // phase 4
  bool emissive = true, bloom = true, fx_lights = true, fx_soften = true, untinted_fx = true, self_lit = true;
  float emissive_keep = 0.8f, bloom_strength = 0.35f, bloom_threshold = 0.45f, fx_light_gain = 1.0f;
  float fx_boost = 0.15f, fx_fringe = 1.5f, fx_light_saturation = 1.6f;  // additive boost of glowing pixels, bloom colour fringe (px)
  int bloom_passes = 2;                       // blur iterations: 1 tight, 2+ a softer, wider halo
  int fx_budget = 24;
  // phase 5
  bool atmosphere = true;
  float atmosphere_strength = 1.0f;
  // hand lights (vfxlight.tsv) and buff colour lights
  bool hand_lights = true, buff_lights = true;
  // phase 2: sprite buffer (depth maps), LM as the sprites' ambient, sprite occlusion, key-light shadows
  bool sprite_lighting = true, sprite_occlusion = true, wall_block = true, key_shadows = true, point_shadows = true,
       shadow_fill = true, creature_shadows = false, shadow_feet = true, shadow_fall = true,
       shadow_jump = true, shadow_burning = true;
  float shadow_burning_strength = 0.7f;  // share of his own light a burning creature's shadow takes
  float sprite_normal_strength = 0.6f, sprite_light_gain = 1.0f, key_shadow_strength = 0.8f,
        key_shadow_length = 0.55f, key_shadow_blur = 1.0f;
  float weapon_glow_radius = 70.0f, weapon_glow_gain = 0.3f;
  // our own contact shadow under every creature (replaces the BAM blob when bam_shadows = false)
  bool contact_shadows = true, bam_shadows = false;
  float contact_shadow_strength = 0.7f, contact_shadow_size = 22.0f, contact_shadow_flat = 0.5f;
  float sprite_shadow_strength = 1.0f;  // how much a creature blocks a dynamic light (sprite occlusion)
  // day / night: undo the engine's time-of-day tint, our own ambient for the time of day
  bool day_night = true;
  DayNight dn;
  float hand_light_gain = 1.5f, buff_light_gain = 0.7f;
  // sprite AO (ao.bin: creatures in corners and under arches lose part of their ambient), painted emitter
  // glow (the bright pixels of a baked light's painted flame are emissive: kept bright, bloom), hand area
  // lights (arealights.tsv)
  float sprite_ao = 0.6f, painted_glow_gain = 1.0f, painted_core = 0.2f;
  bool painted_glow = true, area_lights = true, anim_lights = true, night_lamps = false;
};
Settings g_set;
DebugMode g_mode = DebugMode::Lit;
bool g_run = false;  // [lighting] enabled (the options panel switches it while the game runs)

engine::Gl g_gl = {};
bool g_ready = false, g_off = false;  // GL set up / turned itself off
unsigned g_light_prog = 0, g_comp_prog = 0, g_fill_prog = 0, g_post_prog = 0, g_paint_prog = 0;
unsigned g_glow_prog = 0, g_glow_tex = 0;  // night glow (glow.bin)
struct GlowUni {
  int target, glow, info, cov, sprites, cov_valid, vp_origin, map, texel, k;
} g_gu = {};
unsigned g_lamp_prog = 0, g_lamp_tex = 0;
struct LampUni {
  int target, atlas, info, cov, sprites, cov_valid, vp_origin, map, rect, cell, k, original, hard_edge;
} g_pu_lamp = {};
SceneMap g_lamp_atlas;                // assets/lighting/nightlamps.bin, uploaded once
std::vector<LampProp> g_lamp_table;   // assets/lighting/nightlamps.tsv
std::vector<LampProp> g_lamps;        // the ones of this area
int g_torch_art = 0;                  // [lighting] torch_art
bool g_hd_area = false;               // the floor of this area is drawn from the HD pack
uint64_t g_hd_tiles = 0;              // HD tiles drawn up to the last frame
int g_lamps_drawn = 0;                // in the last lit frame
unsigned g_scene_tex = 0, g_light_tex = 0, g_light_fbo = 0, g_height_tex = 0, g_normal_tex = 0, g_ao_tex = 0;
unsigned g_emis_tex = 0, g_emis_fbo = 0, g_bloom_tex[2] = {}, g_bloom_fbo[2] = {};
int g_scene_w = 0, g_scene_h = 0, g_light_w = 0, g_light_h = 0;

struct LightUni {
  int target, scene, height, normal, map, to_phys, light_pos, light_color, has_height, has_normals, occl_steps,
      occl_bias, occl_thick, texel, bump, normal_strength, debug, info, cov, sprites, sprite_occl, vp_origin,
      sprite_gain, owner, sprite_shadow, lshadow, use_ls, walls, wall_on, wall_w[8];
} g_lu = {};
struct CompUni {
  int scene, light, vp_origin, vp_size, mode, keep, max_light, emis, bloom, height, map, texel, has_height,
      emis_keep, bloom_strength, atmo, haze_colour, fx_boost, fringe, info, cov, shadow, sprites, ambient,
      shadow_strength, cov_valid, engine_tint, lm, lm_pool, lm_mean, lm_area, ao, sprite_ao, ao_texel, fxm,
      fxm_valid, normal_map, has_normals, height_max, split, split_mode, key_l, key_w, key_k, shadow_fill, n_cast;
  int cast_a[32], cast_w[32], cast_h[32], sil, crowd_cov, emis_valid, spr_ao, air, air_tint, air_time, air_wind, wall_h, wall_h_on, air_light;
} g_cu = {};
float g_height_max = 0;  // highest height of the area (layer view 9)
float g_split = -1;      // wipe: viewport fraction (PSTF_LightSplit), < 0 off; sweeps from g_split_from
float g_split_from = -1;
double g_split_t0 = 0, g_split_ms = 0;
DebugMode g_split_mode = DebugMode::Off;
struct PaintUni {
  int target, scene, vp_origin, map, emitter, gain, engine_tint;
} g_pnu = {};
std::vector<AreaLight> g_area_lights;  // assets/lighting/arealights.tsv
atmosphere::Air g_air;                 // this frame's haze and ground fog (modules/atmosphere)
bool g_has_day = false;                // the area has the day and night cycle
Rgb g_air_hour{1, 1, 1};               // the engine's own night tint, when day_night leaves it in the picture
bool g_air_req = false;                // PSTF_LightAir: measure the next frame
double g_air_fog = -1, g_air_haze = -1, g_air_share = -1, g_air_body = -1, g_air_cost = -1;
double g_air_light_step = -1, g_air_fog_step = -1;  // sharpest step of the light across 2 px (of 255; all but 1 in 1000
// are smaller), and how many in 10000 of the fog's are 4 or more
// Area animations that light the scene (animlights.tsv): built per area from the engine's CGameStatic objects (RebuildAnimLights),
// appended to g_scene.lights from g_anim_first on; each one's strength is its row's while the engine draws it, else 0.
std::vector<AnimLightRow> g_anim_table;
std::vector<BakedLight> g_base_lights;  // the area's baked + hand lights as loaded, before the animations' lights
struct AnimLightSlot {
  int32_t id;
  float strength;
};
std::vector<AnimLightSlot> g_anim_slots;
size_t g_anim_first = 0, g_anim_pools = 0, g_anim_statics = 0, g_anim_shown = 0, g_anim_seated = 0;
uint64_t g_anim_area = 0;
std::string g_anim_names;  // log/probe: "AR0202F1 x20, .."
size_t g_area_added = 0;               // hand area lights in the current area
int g_painted = 0;                     // probe: painted emitters drawn into the emissive buffer this frame
bool g_sprmean_req = false;            // probe: mean luma of the lit creature pixels on the next frame
double g_sprmean = -1;
long long g_sprmean_px = 0;
struct FillUni {
  int target;
} g_fu = {};
unsigned g_air_prog = 0, g_air_tex[3] = {}, g_air_fbo[3] = {};  // AirLightPass; [2] = the finished one
int g_air_w = 0, g_air_h = 0;
VolumeFog g_volume;                       // the fog as layers with light in them ([atmosphere] volumetric)
std::vector<VolumeLight> g_volume_lights;  // what LightPass drew this frame
bool g_volume_on = false;                 // it took the flat fog's place this frame
double g_volume_cost = -1;                // PSTF_LightAir: its ms a frame
struct AirUni {
  int target, mode, a, b, info, cov, cov_valid, sprites, vp_origin, vp_size, dir, sigma, engine_tint;
} g_au = {};
struct PostUni {
  int mode, src, emis, src_size, dir, threshold, to_phys, target, vp_origin, info;
} g_pu = {};

// Phase 4: the effect table and this frame's glow draws.
VfxTable g_vfx, g_vfx_mod;  // vfxauto.tsv (the game's table) and vfxmod.tsv (rows the mod adds)
std::vector<GlowDraw> g_glows;
// Emitters beyond the additive blend: effect BAMs named by the exe's effect code or by effect data
// (assets/vfx/vfxemit.txt from tools/vfxscan.py). Packed upper-case names.
std::vector<uint64_t> g_emit_names;
std::vector<HandLight> g_hand;   // assets/vfx/vfxlight.tsv
std::vector<ResPattern> g_shadowless;  // its "shadowless" lines: air elementals
FireFrames g_fire_frames;              // assets/vfx/fireframes.tsv
bool g_fire_out = true;                // PSTF_LightSet fire_out 0: they burn on when down, as before (A/B only)
struct Burning {  // a creature with a "glow=" light: how much it burns now
  int32_t id = 0;
  float fire = 1.0f;   // the light's share, follows the frame it shows (FireStep)
  int self_lit = -1;   // its last draw glowed 1, was an ordinary creature's 0
  double t = 0;
  bool seen = false;
};
std::vector<Burning> g_burning;
float FireOf(const char* res, int cycle, int frame) { return g_fire_out ? FireAt(g_fire_frames, res, cycle, frame) : 1.0f; }
int g_airy = 0;  // probe: creature draws kept without a shadow this frame
uint64_t g_last_area = 0;  // area of the last composite (probes, game thread)
bool g_has_creature_lights = false;  // g_hand has "anim:N" rows
float g_cl_x = -1, g_cl_y = -1, g_cl_r = 0;  // probe: last creature light (area px, red channel)
std::vector<std::pair<float, float>> g_noshadow;  // feet of "noshadow" creatures this frame (area px)
std::vector<std::pair<float, float>> g_cl_trace;  // creature light position per drawn frame (probe)
std::vector<std::pair<float, float>> g_cl_trace_anchor;  // its sprite draw anchor per drawn frame (probe)
int g_cl_trace_left = 0;
bool NoShadowAt(float x, float y) {
  for (const auto& p : g_noshadow)
    if (std::fabs(p.first - x) < 6.0f && std::fabs(p.second - y) < 6.0f) return true;
  return false;
}
// The sprite draw whose feet are nearest (x, y) within 48 px (draw space + offset): the creature's drawn feet.
void NearestFeet(const engine::EngineSpriteDraw* d, int n, float ox, float oy, float* x, float* y) {
  float best = 48.0f * 48.0f, bx = *x, by = *y;
  for (int i = 0; d && i < n; ++i) {
    const float dx = float(d[i].anchor_x) + ox - *x, dy = float(d[i].anchor_y) + oy - *y;
    if (dx * dx + dy * dy < best) {
      best = dx * dx + dy * dy;
      bx = float(d[i].anchor_x) + ox;
      by = float(d[i].anchor_y) + oy;
    }
  }
  *x = bx;
  *y = by;
}
std::vector<GlowOverride> g_glow_over;  // assets/vfx/vfxglow.tsv
// Buff colour lights: first time each colour effect was seen (age for the fade), pruned each frame.
std::vector<std::pair<uint64_t, double>> g_color_seen;
int g_hand_lights = 0, g_buff_lights = 0;  // probe: this frame
// Emissive capture (engine/gl_world.h SetEmissiveCallbacks): this frame's buffer state.
bool g_cap_used = false;     // something was captured this frame (cleared at the pre-draw)
int g_cap_w = 0, g_cap_h = 0;
int g_cap_prev_fbo = 0;
uint64_t g_cap_draws = 0;    // probe: captured draws since start
bool g_cov_req = false;      // probe: measure the capture's coverage on the next frame with emitters
double g_cov = -1;           // lit capture pixels / sum of the emitting draws' frame rects (px)
int g_fx_lights = 0, g_fx_hits = 0, g_fx_glows = 0;
uint64_t g_fx_frames_with_light = 0;
std::vector<BakedLight> g_last_fx;  // probe: this frame's effect lights
ViewMap g_last_vm;                  // probe: last frame's mapping
float g_last_ox = 0, g_last_oy = 0;  // probe: last composite's draw -> area offset
int g_last_vw = 0, g_last_vh = 0, g_last_vx = 0, g_last_vy = 0;
float g_bloom_max = 0;              // probe: brightest bloom texel of the last frame with glow draws
bool g_bloom_req = false;

// Phase 2: sprite buffer.
unsigned g_info_prog = 0, g_shadow_prog = 0;
unsigned g_sprao_tex = 0;  // second target of the info pass: the AO of the creature drawn there (AoUnder)
unsigned g_info_tex = 0, g_info_fbo = 0, g_cov_tex = 0, g_cov_fbo = 0, g_shadow_tex = 0, g_shadow_fbo = 0;
int g_info_w = 0, g_info_h = 0, g_cov_w = 0, g_cov_h = 0, g_cov_prev_fbo = 0;
bool g_cov_used = false;     // a creature's coverage was captured this frame
// Effect mask (window px): rgb = what untinted draws added, a = normal-blend untinted draws' alpha.
unsigned g_fxm_tex = 0, g_fxm_fbo = 0;
int g_fxm_w = 0, g_fxm_h = 0, g_fxm_prev_fbo = 0, g_fxm_mask[4] = {1, 1, 1, 1};
bool g_fxm_used = false;
uint64_t g_fxm_draws = 0;
// UI marks (lighting_logic MarkWeight): the view before and after each mark draw (window px), and the mark buffer (rgb = the
// colour the mark left, a = how much it made the pixel its own), cleared on the first mark of a frame.
unsigned g_mk_before = 0, g_mk_after = 0, g_mk_tex = 0, g_mk_fbo = 0, g_mk_prog = 0, g_mk_show_prog = 0;
int g_mk_w = 0, g_mk_h = 0;
bool g_mk_used = false;   // the mark buffer holds this frame's marks
bool g_mk_on = true;      // PSTF_LightMarkers(0): marks lit with the floor again (the A/B)
bool g_mk_open = false;   // a begin waits for its end
bool g_comp_done = false; // this frame's composite has run: marks drawn later are over the lit picture already
PxRect g_mk_rect;
struct MarkCount {
  int before = 0, after = 0, kept = 0;  // mark draws before / after the composite, those copied
};
MarkCount g_mk_frame, g_mk_last;  // this frame's, the last whole frame's
long long g_mk_marked = -1, g_mk_shown = -1;  // probe: mark pixels in the view, those that show the mark after the composite
bool g_mk_count_req = false;
bool g_mk_logged = false;
int g_cov_mask[4] = {1, 1, 1, 1};  // the engine's colour write mask around a coverage draw
bool g_sprites_valid = false;  // the info buffer holds this frame's creatures
struct InfoUni {
  int target, depth, map, rect, feet, mirror, lm, strength, hd, self, ao;
} g_iu = {};
int g_self_occluded = 0;  // probe: self-lit draws this frame a creature was drawn in front of
struct ShadowUni {
  int target, cov, map, vp_origin, to_phys, src, feet, dir, k, height, texel, has_height, mode, blur, wid, ax, depth,
      mirror, crowd_cov, lie;
} g_su = {};
// Caster silhouette atlas (lighting_logic kSil*): slot i = g_casters[i]'s own mask, rebuilt every frame.
unsigned g_sil_prog = 0, g_sil_tex = 0, g_sil_fbo = 0;
struct SilUni {
  int target, depth, slot, frame, mirror;
} g_slu = {};
int g_sil_slots = 0;          // probe: casters in the atlas this frame
bool g_fx_edge = true;        // PSTF_LightSet fx_edge 0: any trace of glow leaves the floor unlit, as before (A/B only)
bool g_crowd_cov = false;     // PSTF_LightSet crowd_coverage 1: the old shared-coverage read (A/B only)
double g_shadow_sum = -1;     // probe: shadow buffer darkness summed (light-buffer px), last SpriteCheck
bool g_shadow_drawn = false;  // the shadow buffer holds something this frame (key or contact shadows)
int g_contact_drawn = 0;      // probe: contact shadows this frame
int g_key_drawn = 0;          // probe: key shadows this frame
// Creatures in the sprite buffer this frame (area px): they cast key shadows and point-light shadows.
struct Caster {
  float left, top, w, h, feet, ax;
  unsigned tex = 0;  // its depth frame (the silhouette the cut-outs read)
  int mirror = 0;
  int slot = -1;     // its silhouette atlas slot (-1: past kSilMax)
  bool burning = false;  // the body inside a self-lit creature's flames (shadow_burning)
  bool casts = true;  // false: a burning creature with no body file (it is the light)
  std::shared_ptr<const GroundLine> ground;  // where its feet stand (null: none found)
  float stand = 0;  // ground->stand, 0 in the fall of a creature that floats
  float lie = 0;   // 1 = lies on the floor (shadow_fall)
  float lift = 0;  // px its feet are off the floor in a leap (shadow_jump)
  bool layer = false;  // a weapon drawn as its own cell (BG2/IWD bodies): casts too, after every body
};
std::vector<Caster> g_casters;
unsigned g_lshadow_tex = 0, g_lshadow_fbo = 0;  // one light's creature shadows (light-buffer px), reused per light
int g_lshadow_lights = 0, g_lshadow_casts = 0;  // probe: lights with creature shadows, shadows drawn (last frame)
std::vector<uint64_t> g_dep_names;  // sorted packed names of the .DEP files in assets\sprites\depth
// Burning creatures (Ignus): the body without its flames, same format (assets\sprites\body, data/shadowbody).
std::vector<uint64_t> g_body_names;
constexpr uint64_t kBodyKey = 1ull << 63;  // resrefs are ASCII: marks a body file in the caches below
int g_body_casts = 0;  // probe: burning creatures casting their body's shadow this frame
struct DepEntry {
  uint64_t name = 0;
  DepFile file;
  bool ok = false;
  uint64_t used = 0;
};
std::unordered_map<uint64_t, DepEntry> g_deps;  // loaded depth files, least recently used out past g_max_deps or g_max_dep_bytes
// A party of eight has ~120 animation BAMs: the old 48 made a creature that came back to an animation read its depth
// file again on the game thread (one more frame hitch).
// [hires] preload_area raises both: every creature on the map keeps all its depth files.
size_t g_max_deps = 256, g_max_dep_bytes = size_t(160) << 20;
std::vector<std::string> g_dep_pending;  // asked for by PreloadDepth, not taken from the thread yet
uint64_t g_deps_preloaded = 0;
size_t g_dep_bytes = 0;
uint64_t g_deps_ahead = 0, g_deps_sync = 0;
struct DepTex {
  uint64_t name = 0;
  int index = -1;
  unsigned tex = 0;
  int w = 0, h = 0;
  uint64_t used = 0;
  std::shared_ptr<const GroundLine> ground;
};
struct Fall {
  uint64_t name = 0;
  int cycle = 0;
  bool floats = false;     // Morte: hovers when it is up (FloatsUp)
  std::vector<float> lie;  // per frame of the cycle (lighting_logic LieCurve)
};
struct Leap {
  uint64_t name = 0;
  std::vector<float> lift;  // per frame, every direction (lighting_logic LeapCurve); empty = no leap
};
std::vector<Leap> g_leaps;  // every animation that could hold a leap seen this session
std::vector<Fall> g_falls;  // every death / get-up cycle seen this session (a few floats each)
std::vector<DepTex> g_dep_tex;  // uploaded frames (LRU, 384)
int g_spr_drawn = 0, g_spr_depth = 0, g_spr_seen = 0;  // probe: this frame
float g_spr_lm_sum = 0;
uint64_t g_spr_frames = 0;
bool g_spr_check_req = false;  // probe: read the buffers back on the next frame with creatures
long long g_spr_info_px = -1, g_spr_cov_px = -1, g_spr_both_px = -1;

// Current area.
std::string g_wed;
AreaScene g_scene;
uint16_t g_area_type = 0;
bool g_uploaded = false;
Rgb g_ambient;                     // the area's day ambient (Ambient)
Rgb g_amb{1, 1, 1};                // this frame's ambient (time of day: DayNightFrame)
Rgb g_engine_tint{1, 1, 1};        // the engine's global tint this frame (undone in the composite)
float g_night = 0, g_night_gain = 1;
uint64_t g_lm_area = 0;            // area whose lightmap is in g_lm_tex
unsigned g_lm_tex = 0;
int g_lm_w = 0, g_lm_h = 0;
float g_lm_mean = 0;
bool g_lm_ok = false;
int g_lm_builds = 0;

// Counters and the round-trip check (probes).
uint64_t g_frames = 0;
int g_drawn = 0;
bool g_check_req = false, g_check_done = false;
long long g_check_diff = -1, g_check_total = 0;
std::vector<uint8_t> g_before, g_after;
// GPU vs CPU probe (falloff mode): light buffer read back and compared with DebugFalloffAt.
bool g_cmp_req = false, g_cmp_done = false;
int g_cmp_n = 0, g_cmp_bad = 0, g_cmp_lit = 0;
float g_cmp_max = 0;

const char* kLightVs = R"(#version 130
uniform vec2 u_target;
void main() { gl_Position = vec4(gl_Vertex.xy / u_target * 2.0 - 1.0, 0.0, 1.0); }
)";

// GemRB LightFS mode 0 (geometry path), in area pixels (GemRB's view origin is 0 here).
const char* kLightFs = R"(#version 130
uniform sampler2D u_scene;
uniform sampler2D u_height;
uniform sampler2D u_normalMap;
uniform vec4 u_map;       // area = phys * xy + zw
uniform float u_toPhys;   // framebuffer px per light buffer px
uniform vec4 u_lightPos;  // ground x, ground y, height, radius (area px)
uniform vec3 u_lightColor;
uniform int u_hasHeight;
uniform int u_hasNormals;
uniform int u_occlSteps;
uniform float u_occlBias;
uniform float u_occlThickness;
uniform float u_texel;
uniform float u_bump;
uniform float u_normalStrength;
uniform int u_debug;
uniform sampler2D u_info;  // sprite buffer (framebuffer px, viewport sized; G < 0 = none)
uniform sampler2D u_cov;   // creature coverage (window px)
uniform int u_sprites;
uniform int u_spriteOccl;
uniform vec2 u_vpOrigin;
uniform float u_spriteGain;
uniform float u_spriteShadow;  // how much a creature blocks the light (sprite_shadow_strength)
uniform vec3 u_owner;  // owned light: owner x, feet y, 1 (lighting_logic OwnerSprite); 2 = unblocked; 0 none
uniform sampler2D u_lshadow;  // this light's creature cut-out shadows (light-buffer px), when u_useLS = 1
uniform int u_useLS;
uniform sampler2D u_walls;   // engine WallMask (window px): a bit per wall polygon
uniform int u_wallOn;
uniform vec4 u_wallW[8];     // per bit: how much that polygon keeps this light off its front

// The light's creature stands behind this wall: the side we see gets none of it.
float wallShade(vec2 phys) {
  if (u_wallOn == 0) return 0.0;
  ivec4 t = ivec4(texelFetch(u_walls, ivec2(floor(phys + u_vpOrigin)), 0) * 255.0 + 0.5);
  if (t == ivec4(0)) return 0.0;
  float k = 0.0;
  for (int c = 0; c < 4; ++c)
    for (int b = 0; b < 8; ++b)
      if ((t[c] & (1 << b)) != 0) k = max(k, u_wallW[c * 2 + b / 4][b - b / 4 * 4]);
  return k;
}

bool spriteAt(ivec2 ip, out vec4 inf) {
  inf = vec4(0.0, -1.0, 0.0, 0.0);
  if (u_sprites == 0) return false;
  ivec2 sz = textureSize(u_info, 0);
  if (ip.x < 0 || ip.y < 0 || ip.x >= sz.x || ip.y >= sz.y) return false;
  inf = texelFetch(u_info, ip, 0);
  if (inf.g < 0.0) return false;
  ivec2 cp = ip + ivec2(u_vpOrigin);
  ivec2 cs = textureSize(u_cov, 0);
  if (cp.x >= cs.x || cp.y >= cs.y) return false;
  return texelFetch(u_cov, cp, 0).a > 0.5;
}

float luma(ivec2 p) {
  p = clamp(p, ivec2(0), textureSize(u_scene, 0) - 1);
  return dot(texelFetch(u_scene, p, 0).rgb, vec3(0.299, 0.587, 0.114));
}
float lambert(vec3 n, vec3 l) { return clamp((dot(n, l) + 0.4) / 1.4, 0.0, 1.0); }
float heightAt(vec2 area) {
  ivec2 sz = textureSize(u_height, 0);
  ivec2 t = clamp(ivec2(floor(area / max(u_texel, 1.0))), ivec2(0), sz - ivec2(1));
  return texelFetch(u_height, t, 0).r;
}
float occlusion(vec3 P, vec3 Lp, float selfFeet, bool creatures) {
  const float T = 1.285714;
  float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
  float hits = 0.0, shits = 0.0;
  float len = length(Lp - P);
  for (int i = 0; i < u_occlSteps; ++i) {
    float s = (float(i) + jitter) / float(u_occlSteps);
    if (s * len < 4.0) continue;
    vec3 Q = mix(P, Lp, s);
    vec2 scr = vec2(Q.x, Q.y - Q.z);
    if (u_hasHeight == 1) {
      float hs = heightAt(scr);
      float dQ = -Q.y - Q.z * T;
      float dS = -(scr.y + hs) - hs * T;
      float diff = dQ - dS;
      if (diff > u_occlBias && diff < u_occlThickness) hits += 1.0;
    }
    // Creatures block light: the screen point of Q is a sprite pixel whose feet are on Q's ground line,
    // so that pixel stands exactly Q.z above the floor there (not the creature the ray starts from).
    if (u_spriteOccl == 1 && creatures) {
      vec4 si;
      if (spriteAt(ivec2(floor((scr - u_map.zw) / u_map.xy)), si)) {
        float sf = scr.y + si.r;
        // the light's own creature never blocks it; a burning one (2, Ignus: flames all round) a little wider
        bool owner = u_owner.z > 1.5 ? (abs(sf - u_owner.y) < 16.0 && abs(Q.x - u_owner.x) < 60.0)
                                     : (u_owner.z > 0.5 && abs(sf - u_owner.y) < 8.0 && abs(Q.x - u_owner.x) < 40.0);
        if (abs(sf - Q.y) < 10.0 && abs(sf - selfFeet) > 4.0 && !owner) shits += 1.0;
      }
    }
  }
  return (1.0 - clamp(hits / 2.0, 0.0, 1.0)) * (1.0 - clamp(shits / 2.0, 0.0, 1.0) * u_spriteShadow);
}
void main() {
  vec2 phys = gl_FragCoord.xy * u_toPhys;
  vec2 m = phys * u_map.xy + u_map.zw;
  vec4 si;
  if (spriteAt(ivec2(floor(phys)), si)) {
    // Sprite pixel: stands si.r above its feet line, si.g's depth toward the camera, normal from the map.
    float lmq = floor(si.g / 64.0);
    float dep = si.g - lmq * 64.0;
    float feet = m.y + si.r;
    vec3 Ps = vec3(m.x, feet + dep, si.r);
    vec3 Ls = u_lightPos.xyz - Ps;
    float ds = length(vec3(Ls.x, Ls.y / 0.72, Ls.z)) / u_lightPos.w;
    if (ds >= 1.0) discard;
    float as = 1.0 - ds * ds;
    as *= as;
    if (u_occlSteps > 0) as *= occlusion(vec3(m.x, feet, si.r), u_lightPos.xyz, feet, true);
    vec3 ns = vec3(si.b, sqrt(max(0.0, 1.0 - si.b * si.b - si.a * si.a)), si.a);
    float lam = lambert(ns, normalize(Ls));
    if (u_debug == 1) {
      gl_FragColor = vec4(1.0, as * 0.5, (ns.x * 0.5 + 0.5) * as, 1.0);
      return;
    }
    gl_FragColor = vec4(u_lightColor * as * lam * u_spriteGain, 1.0);
    return;
  }
  float ground = m.y;
  if (u_hasHeight == 1) ground = m.y + heightAt(m);
  float h = max(ground - m.y, 0.0);
  bool vertical = h > 2.0;
  vec3 P = vec3(m.x, ground, h);
  vec3 L = u_lightPos.xyz - P;
  float dist = length(vec3(L.x, L.y / 0.72, L.z)) / u_lightPos.w;
  if (dist >= 1.0) discard;
  float att = 1.0 - dist * dist;
  att *= att;
  att *= 1.0 - wallShade(phys);
  if (att <= 0.0) discard;
  if (u_occlSteps > 0) att *= occlusion(P, u_lightPos.xyz, -1e9, u_useLS == 0);
  // creatures' cut-out shadows from this light (point_shadows): whole figures, not the march's grainy band
  if (u_useLS == 1) att *= 1.0 - texelFetch(u_lshadow, ivec2(floor(gl_FragCoord.xy)), 0).r * u_spriteShadow;
  vec3 n;
  if (u_hasNormals == 1) {
    vec2 uv = (m / max(u_texel, 1.0) + 0.5) / vec2(textureSize(u_normalMap, 0));
    vec3 nm = texture(u_normalMap, uv).xyz * 2.0 - 1.0;
    float nl = length(nm);
    n = nl > 1e-4 ? nm / nl : vec3(0.0, 0.0, 1.0);
  } else {
    ivec2 rp = ivec2(floor(phys));
    int k = max(1, int(1.0 / abs(u_map.x) + 0.5));
    float gx = (luma(rp + ivec2(k, 0)) - luma(rp - ivec2(k, 0))) * 0.5 * u_bump;
    float gy = (luma(rp - ivec2(0, k)) - luma(rp + ivec2(0, k))) * 0.5 * u_bump;  // area y is down
    n = vertical ? normalize(vec3(-gx, 1.0, gy)) : normalize(vec3(-gx, -gy, 1.0));
  }
  vec3 l = normalize(L);
  float ratio = clamp(lambert(n, l) / max(lambert(vec3(0.0, 0.0, 1.0), l), 0.25), 0.0, 2.5);
  if (u_debug == 1) {
    gl_FragColor = vec4(vertical ? 0.5 : 0.0, att * 0.5, (n.x * 0.5 + 0.5) * att, 1.0);
    return;
  }
  gl_FragColor = vec4(u_lightColor * att * mix(1.0, ratio, u_normalStrength), 1.0);
}
)";

const char* kCompVs = R"(#version 130
void main() { gl_Position = vec4(gl_Vertex.xy, 0.0, 1.0); }
)";

// Composite: lit = scene x light (soft shoulder, highlight keep); glow pixels keep their own brightness
// (emissive keep); atmosphere by height; bloom of the glow draws added screen-ish (GemRB PostFS).
const char* kCompFs = R"(#version 130
uniform sampler2D u_scene;
uniform sampler2D u_light;
uniform sampler2D u_emis;    // emissive capture: the emitting draws over black, window px
uniform sampler2D u_bloom;   // blurred bright pass of the glow draws
uniform sampler2D u_height;  // R32F, area px
uniform vec2 u_vpOrigin;
uniform vec2 u_vpSize;
uniform int u_mode;  // 0 lit, 1/3 light buffer, 2 round trip, 5 emissive + bloom
uniform float u_keep;
uniform float u_maxLight;
uniform vec4 u_map;      // area = phys * xy + zw
uniform float u_texel;
uniform int u_hasHeight;
uniform float u_emisKeep;
uniform int u_emisValid;  // 1 = the emissive buffer was cleared and drawn this frame (else it holds old pixels)
uniform float u_bloomStrength;
uniform vec4 u_atmo;     // haze, desat, contrast, strength (0 = off)
uniform vec3 u_hazeColour;
uniform vec2 u_air;      // ground fog, haze (0 = none)
uniform vec3 u_airTint;
uniform float u_airTime;  // seconds
uniform float u_airWind;  // area px a second
uniform sampler2D u_wallH;   // engine WallMask::RenderHeights (window px): px above the wall's line on the floor / 255, a = a wall
uniform int u_wallHOn;
uniform sampler2D u_airLight;  // AirLightPass: the light in the air without the creatures, a = how much there is to see
uniform sampler2D u_info;    // sprite buffer (viewport px)
uniform sampler2D u_cov;     // creature coverage (window px)
uniform sampler2D u_shadow;  // key-light shadows (light-buffer px)
uniform int u_sprites;
uniform vec3 u_ambient;
uniform float u_shadowStrength;
uniform int u_covValid;  // the coverage buffer was drawn this frame
uniform float u_fxBoost;   // additive boost of glowing pixels
uniform float u_fringe;    // bloom colour fringe, light-buffer px
uniform vec3 u_engineTint; // the engine's global (time-of-day) tint: divided back out (lighting_logic UndoTint)
uniform sampler2D u_lm;    // area lightmap, one texel per 16x12 area px
uniform float u_lmPool;    // night light of the lightmap's bright pools (0 = off; LightmapPool k)
uniform float u_lmMean;    // the lightmap's mean luma
uniform vec2 u_lmArea;     // area px the lightmap texture covers
uniform sampler2D u_ao;    // ao.bin (R8, 1 = open), area px / u_aoTexel
uniform float u_spriteAO;  // sprite_ao strength (0 = off)
uniform float u_aoTexel;
uniform sampler2D u_sprAo; // the creature's own AO, one value per creature (viewport px, as u_info)
uniform sampler2D u_fxm;   // effect mask: rgb what untinted draws added, a their alpha (window px)
uniform int u_fxmValid;
uniform sampler2D u_normalMap;  // normal.bin (layer view 10)
uniform int u_hasNormals;
uniform float u_heightMax;      // the area's highest height (layer view 9)
uniform float u_split;          // wipe: window x left of which u_splitMode is shown (< 0 = off)
uniform int u_splitMode;
// Key shadows on creatures (creature_shadows): the key frame (KeyShadowFrame L, W), darkness (0 = off),
// fill (shadow_fill: the shadows take only the ambient share, lights fill them), and the casters.
uniform vec2 u_keyL;
uniform vec2 u_keyW;
uniform float u_keyK;
uniform int u_fxEdge;        // 1 = the floor under faint glow is lit (0: PSTF_LightSet fx_edge, A/B)
uniform int u_shadowFill;
uniform int u_nCast;
uniform vec4 u_castA[32];  // ax, feet, height above the feet, frame left (area px)
uniform float u_castW[32]; // frame width
uniform float u_castH[32]; // frame height
uniform sampler2D u_sil;   // caster silhouettes (lighting_logic kSil*: slot i = caster i)
uniform int u_crowdCov;    // 1 = the old shared-coverage read (A/B probe)
float luma(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }
float covAtArea(vec2 s) {  // creature coverage under an area point (window px)
  ivec2 cp = ivec2(floor((s - u_map.zw) / u_map.xy + u_vpOrigin));
  ivec2 cs = textureSize(u_cov, 0);
  if (cp.x < 0 || cp.y < 0 || cp.x >= cs.x || cp.y >= cs.y) return 0.0;
  return texelFetch(u_cov, cp, 0).a;
}
// lighting_logic KeyShadowOn: how much of the key light another creature's cut-out takes from a creature
// pixel at (x, feet) h px up. The ray from it to the light lands on the floor at F = (x, feet) + h*L; a
// caster whose cut-out point over F stands higher than h (nearer the light) on that ray blocks it.
float keyShadowOn(float x, float feet, float h) {
  vec2 F = vec2(x, feet) + h * u_keyL;
  float det = u_keyW.x * u_keyL.y - u_keyW.y * u_keyL.x;
  float best = 0.0;
  for (int i = 0; i < 32; ++i) {
    if (i >= u_nCast) break;
    vec4 a = u_castA[i];
    if (abs(a.y - feet) < 1.5 && x >= a.w && x < a.w + u_castW[i]) continue;  // itself
    vec2 q = F - a.xy;
    float hh = (u_keyW.x * q.y - u_keyW.y * q.x) / det;
    if (hh <= h + 2.0 || hh > a.z) continue;
    float sx = a.x + (q.x * u_keyL.y - q.y * u_keyL.x) / det;
    if (sx < a.w || sx >= a.w + u_castW[i]) continue;
    if (u_crowdCov == 1) { best = max(best, covAtArea(vec2(sx, a.y - hh))); continue; }  // old read (A/B)
    // lighting_logic SilTexel: the caster's own mask in the atlas (frame px; its top = feet - height)
    vec2 f = vec2(sx - a.w, a.z - hh);
    vec2 wh = vec2(u_castW[i], u_castH[i]);
    if (f.x < 0.0 || f.y < 0.0 || f.x >= wh.x || f.y >= wh.y) continue;
    ivec2 o = ivec2((i - (i / 8) * 8) * 128, (i / 8) * 256);
    ivec2 t = o + min(ivec2(floor(f / wh * vec2(128.0, 256.0))), ivec2(127, 255));
    best = max(best, texelFetch(u_sil, t, 0).r);
  }
  return best;
}
// lighting_logic EmissiveWeight: brightness ramp raised by saturation.
float emisWeight(vec3 c) {
  float m = max(c.r, max(c.g, c.b)), n = min(c.r, min(c.g, c.b));
  float sat = m > 1e-4 ? (m - n) / m : 0.0;
  return smoothstep(0.08, 0.6, m) * (0.55 + 0.45 * sat);
}
float heightAt(vec2 area) {
  ivec2 sz = textureSize(u_height, 0);
  ivec2 t = clamp(ivec2(floor(area / max(u_texel, 1.0))), ivec2(0), sz - ivec2(1));
  return texelFetch(u_height, t, 0).r;
}
)"  // MSVC: at most 16380 characters in one literal
#include "modules/atmosphere/air_glsl.inc"
R"(vec4 shade(int mode) {
  vec2 p = gl_FragCoord.xy - u_vpOrigin;
  vec4 c = texelFetch(u_scene, ivec2(floor(p)), 0);
  if (mode == 2 || mode == 4) return c;  // round trip; 4 only gets here as the wipe's vanilla side
  vec2 uv = p / u_vpSize;
  vec3 l = texture(u_light, uv).rgb;
  if (mode == 1 || mode == 3) { return vec4(l, c.a); }
  // Not captured this frame = nothing emits: the buffer is not cleared then, and its alpha (the self-lit
  // cover) left from an older frame or a fresh allocation kept the whole view unlit, shadows and all.
  vec4 ecs = u_emisValid == 1 ? texelFetch(u_emis, ivec2(floor(gl_FragCoord.xy)), 0) : vec4(0.0);
  vec3 ec = ecs.rgb * step(0.0001, u_emisKeep);
  vec4 si = texelFetch(u_info, ivec2(floor(p)), 0);  // sprite buffer (viewport px): the last creature drawn here
  // a.k.a. EffectCover; the capture's alpha = a self-lit creature (Ignus) drawn there: all of it unlit. The
  // emissive capture happens in draw order and a creature in front of Ignus never erases his pixels from it,
  // so the cover is gated by the sprite buffer: it applies where the last creature drawn at the pixel is the
  // self-lit one (or no creature info is there), and off where a creature drawn in front covers him
  // (CoverGate in lighting_logic) -- otherwise his unlit silhouette and glow film showed over the foreground
  // creature ("ignus appears to have a very high z index").
  float gate = si.g < 0.0 || si.g >= 2047.5 ? 1.0 : 0.0;  // 2047.5 = kSelfLitG - 0.5
  // Issue #3 follow-up (blocking): a creature drawn in front blocks the self-lit creature's WHOLE capture,
  // not just its cover alpha: keep-bright, the boost and the untinted-cover ramp all read the capture colour,
  // and with the gate off they painted his flame and body through the front creature ("should not be see
  // through or overlayed on him"). The engine's own additive draws, the untinted/drawn terms and the bloom
  // halo are not the capture, so they stay; a front creature over another effect's capture loses only the
  // enhancement terms there, the effect itself still shows.
  vec3 ecg = ec * gate;
  float fxCover = max(smoothstep(0.01, 0.12, max(ecg.r, max(ecg.g, ecg.b))), ecs.a * gate);
  // albedo: the engine's night tint out, except where the engine drew without it (lighting_logic UntintedCover,
  // UndoTintFx): most spell BAMs are untinted; undone they turned blue and blew up to opaque blobs at night
  ivec2 fq = ivec2(floor(gl_FragCoord.xy));
  ivec2 fz = textureSize(u_fxm, 0);
  vec4 fm = (u_fxmValid == 1 && fq.x < fz.x && fq.y < fz.y) ? texelFetch(u_fxm, fq, 0) : vec4(0.0);
  float untinted = max(sqrt(clamp(fm.a, 0.0, 1.0)), smoothstep(0.01, 0.12, max(fm.r, max(fm.g, fm.b))));
  vec3 drawn = c.rgb;  // what the engine drew: an untinted effect's pixels are shown as that (unlit)
  c.rgb = min(c.rgb / max(u_engineTint, vec3(0.2)), vec3(1.0));  // the rest (and what shows through) is lit
  float e = emisWeight(ecg);
  // Colour fringe: red and blue of the halo sampled a little apart along the direction from the centre.
  vec2 fd = normalize(uv - 0.5 + 1e-5) * u_fringe / vec2(textureSize(u_bloom, 0));
  vec3 b = vec3(texture(u_bloom, uv + fd).r, texture(u_bloom, uv).g, texture(u_bloom, uv - fd).b);
  if (mode == 5) { return vec4(e, luma(b) * 4.0, luma(c.rgb) * 0.25, c.a); }
  if (mode == 7) { return vec4(max(ec, c.rgb * 0.25), c.a); }
  if (mode == 8) { return vec4(untinted, fxCover, luma(c.rgb) * 0.25, c.a); }
  bool spr = false;
  // A self-lit creature is in no coverage buffer: his pixels keep the floor's path (as before), and the
  // sprite path never decodes the LM out of his flagged G.
  if (u_sprites == 1 && si.g >= 0.0 && si.g < 2047.5) {
    ivec2 cp = ivec2(floor(gl_FragCoord.xy));
    ivec2 cs = textureSize(u_cov, 0);
    spr = cp.x < cs.x && cp.y < cs.y && texelFetch(u_cov, cp, 0).a > 0.5;
  }
  if (mode == 6) {  // creatures violet (brighter = normal facing right), engine shadow blobs and other
    // coverage-only pixels green, buffer-only red, key shadows yellow, the rest dimmed grey
    float cov = texelFetch(u_cov, ivec2(floor(gl_FragCoord.xy)), 0).a;
    float sh = texture(u_shadow, uv).r;
    vec3 g = vec3(luma(c.rgb) * 0.3);
    if (spr) g = vec3(0.45 + si.b * 0.3, 0.15, 0.6 + si.b * 0.3);
    else if (si.g >= 0.0) g = vec3(0.8, 0.0, 0.0);
    else if (cov > 0.5) g = vec3(0.0, 0.7, 0.0);
    else g += vec3(sh, sh, 0.0) * 0.8;
    return vec4(g, c.a);
  }
  if (mode >= 9 && mode <= 11) {  // layer views (lighting_logic DebugMode): what the lighting reads
    vec2 m = (p + 0.5) * u_map.xy + u_map.zw;
    vec3 g;
    // normals in area space (x right, y toward the camera, z up); creatures' x/z doubled for the view only
    vec3 an = vec3(0.0, 0.0, 1.0);
    if (u_hasNormals == 1)
      an = texture(u_normalMap, (m / max(u_texel, 1.0) + 0.5) / vec2(textureSize(u_normalMap, 0))).rgb * 2.0 - 1.0;
    vec3 sn = normalize(vec3(si.b * 2.0, sqrt(max(0.0, 1.0 - si.b * si.b - si.a * si.a)), si.a * 2.0));
    vec3 key = normalize(vec3(-0.5, 0.6, 0.8));  // sculpted look: a light from the upper left
    if (mode == 9) {  // height, shaded by the normals
      float hh = u_hasHeight == 1 ? heightAt(m) : 0.0;
      float v = 0.1 + 0.9 * pow(clamp(hh / max(u_heightMax, 1.0), 0.0, 1.0), 0.6);
      g = vec3(v) * (0.45 + 0.75 * max(dot(normalize(an), key), 0.0));
      if (spr) g = mix(vec3(0.3, 0.12, 0.03), vec3(1.0, 0.8, 0.45), clamp(si.r / 110.0, 0.0, 1.0)) * (0.35 + 0.85 * max(dot(sn, key), 0.0));
    } else if (mode == 10) {
      g = spr ? sn * 0.5 + 0.5 : an * 0.5 + 0.5;
    } else {
      ivec2 az = textureSize(u_ao, 0);
      float a = az.x > 1 ? texelFetch(u_ao, clamp(ivec2(floor(m / max(u_aoTexel, 1.0))), ivec2(0), az - ivec2(1)), 0).r : 1.0;
      g = vec3(a);
      if (spr) g = vec3(0.55, 0.5, 0.6) * texelFetch(u_sprAo, ivec2(floor(p)), 0).r;
    }
    return vec4(g, c.a);
  }
  if (spr) {
    // LM as the sprite's ambient: the scene's darkening, plus what the lights add above the area ambient,
    // relative to the creature's own LM (lighting_logic SpriteLight).
    float lm = floor(si.g / 64.0) / 15.0;
    float aof = 1.0;  // lighting_logic SpriteAoFactor(AoUnder(anchor, feet)): enclosed spots take ambient away
    if (u_spriteAO > 0.0) aof = 1.0 - (1.0 - texelFetch(u_sprAo, ivec2(floor(p)), 0).r) * u_spriteAO;
    // standing in another creature's key shadow takes the key's share of its ambient (lights still reach it)
    float ksh = 0.0;
    if (u_keyK > 0.0) {
      vec2 m = (p + 0.5) * u_map.xy + u_map.zw;
      ksh = keyShadowOn(m.x, m.y + si.r, si.r) * u_keyK;
    }
    l = u_ambient * aof * (1.0 - ksh) + max(l - u_ambient, vec3(0.0)) / max(lm, 0.3);
  } else {
    // never on a creature pixel (creatures without a depth file are not in the sprite buffer)
    ivec2 cq = ivec2(floor(gl_FragCoord.xy));
    ivec2 cz = textureSize(u_cov, 0);
    bool creature = u_covValid == 1 && cq.x < cz.x && cq.y < cz.y && texelFetch(u_cov, cq, 0).a > 0.5;
    if (!creature && u_lmPool > 0.0) {  // lighting_logic LightmapPool: the LM's painted light pools at night
      vec2 m = (p + 0.5) * u_map.xy + u_map.zw;
      vec3 lmc = texture(u_lm, m / u_lmArea).rgb;
      float over = luma(lmc) - u_lmMean;
      if (over > 0.0) l += lmc * (u_lmPool * over / max(luma(lmc), 1e-4));
    }
    if (!creature && u_shadowStrength > 0.0) {
      float sh = texture(u_shadow, uv).r * u_shadowStrength;
      // shadow_fill: a creature's shadow blocks the area's key light and ambient, not the torches and
      // spells around it (those cast their own shadows in the light pass): their light fills it in
      if (u_shadowFill == 1) l = u_ambient * (1.0 - sh) + max(l - u_ambient, vec3(0.0));
      else l *= 1.0 - sh;
    }
  }
  vec3 over = max(l - 1.0, vec3(0.0));
  l = min(l, vec3(1.0)) + over / (1.0 + over / max(u_maxLight - 1.0, 0.001));
  vec3 lit = c.rgb * l;
  float hi = smoothstep(0.72, 1.0, max(c.r, max(c.g, c.b)));
  lit = mix(lit, max(lit, c.rgb), hi * u_keep);
  lit = mix(lit, max(lit, c.rgb), e * u_emisKeep);  // emitting pixels keep their own brightness
  vec3 floorLit = lit;
  lit = mix(lit, c.rgb, fxCover);  // where a (tinted) effect is drawn it shows unlit, its tint taken out
  lit = mix(lit, drawn, untinted);  // an untinted one as the engine drew it (lighting_logic UndoTintFx)
  if (u_fxEdge == 1) {  // the dim end of a glow: lighting_logic FaintFx, SolidFx
    vec3 fu = min(fm.rgb, drawn), ft = min(max(ecg - fu, vec3(0.0)), drawn - fu), f = fu + ft;
    float solid = max(smoothstep(0.2, 0.7, max(f.r, max(f.g, f.b))), smoothstep(0.5, 0.9, sqrt(clamp(fm.a, 0.0, 1.0))));
    vec3 faint = floorLit * (drawn - f) / max(drawn, vec3(0.001)) + fu + ft / max(u_engineTint, vec3(0.2));
    lit = mix(faint, lit, max(solid, ecs.a * gate));
  }
  lit += ecg * e * u_fxBoost;                         // and shine a little past it
  if (u_atmo.w > 0.0 && u_hasHeight == 1) {
    vec2 m = (p + 0.5) * u_map.xy + u_map.zw;
    float t = smoothstep(200.0, 1024.0, heightAt(m)) * u_atmo.w;
    if (t > 0.0) {
      float surface = smoothstep(0.02, 0.15, luma(lit));  // the void stays black (ApplyAtmosphere)
      lit = mix(lit, vec3(luma(lit)), u_atmo.y * t);
      lit = (lit - 0.5) * (1.0 - u_atmo.z * t * surface) + 0.5;
      lit = mix(lit, u_hazeColour, u_atmo.x * t * surface);
    }
  }
  if (u_air.x > 0.0 || u_air.y > 0.0) {
    vec2 m = (p + 0.5) * u_map.xy + u_map.zw;
    // How high the pixel stands: a creature's own height map, else the area's. Creatures with no depth file: nearly none.
    bool body = spr;
    float low = spr ? bodyFogFall(si.r) : 1.0;
    if (!spr && u_covValid == 1) {
      ivec2 aq = ivec2(floor(gl_FragCoord.xy));
      ivec2 az = textureSize(u_cov, 0);
      if (aq.x < az.x && aq.y < az.y && texelFetch(u_cov, aq, 0).a > 0.5) { low = bodyFogFall(30.0); body = true; }
    }
    // The area's height map and the outlines the engine hides creatures behind (what covers a creature covers the fog on the floor
    // behind it too) both have steps of a few px. So the fog that is left is averaged over a small disc, never the height: next
    // to a wall one high read in ten would raise the mean over the fog and draw a dark, stepped rim round it.
    if (!body && u_air.x > 0.0) {
      low = 0.0;
      for (int i = 0; i < 20; ++i) {  // golden angle disc, 5 area px
        float a = float(i) * 2.399963;
        vec2 o = vec2(cos(a), sin(a)) * 5.0 * sqrt((float(i) + 0.5) / 20.0);
        float h = u_hasHeight == 1 ? heightAt(m + o) : 0.0;
        if (u_wallHOn == 1) {
          vec4 w = texelFetch(u_wallH, ivec2(floor(clamp(gl_FragCoord.xy + o / u_map.xy, u_vpOrigin, u_vpOrigin + u_vpSize - 1.0))), 0);
          h = max(h, w.r * 255.0 * step(0.5, w.a));
        }
        low += fogFall(h) / 20.0;
      }
    }
    vec4 al = texture(u_airLight, uv);
    vec3 around = al.rgb;
    float seen = smoothstep(0.10, 0.75, al.a);
    float extra = max(luma(around) - luma(u_ambient), 0.0);
    float far = smoothstep(0.35, 1.0, uv.y);
    vec3 a3 = airAt(m, low, seen, smoothstep(0.05, 0.9, extra), far);
    vec2 air = a3.xy;
    if (mode == 12) return vec4(air, spr ? 1.0 : min(0.32 * luma(around), 0.48), c.a);  // blue: a creature, or the light in the air
    air *= 1.0 - 0.75 * max(fxCover, untinted);  // spells and flames shine through
    float k = 1.0 - (1.0 - air.x) * (1.0 - air.y);
    // Fog scatters: at night it stands out pale against the dark ground (the lift), by day it is no brighter than the light. Light
    // of a flame colours it more than it colours the floor. The far haze is a little cooler than the near.
    vec3 glowing = min(around, vec3(1.6)) + max(around - u_ambient, vec3(0.0)) * 0.12;
    vec3 fogCol = u_airTint * (glowing + 0.16 * (1.0 - smoothstep(0.3, 0.8, luma(around)))) * 0.50 * a3.z;
    vec3 hazeCol = u_airTint * glowing * 0.50 * mix(vec3(1.0), vec3(0.88, 1.02, 1.10), far);
    vec3 col = mix(hazeCol, fogCol, air.x / max(air.x + air.y * (1.0 - air.x), 0.001));
    lit = mix(lit, col, k);
    // half a step of noise: thin haze over dark ground would show bands
    lit += (airHash(ivec2(gl_FragCoord.xy)) - 0.5) / 255.0 * step(0.001, k);
  } else if (mode == 12) {
    return vec4(0.0, 0.0, spr ? 1.0 : 0.0, c.a);
  }
  lit = clamp(lit, 0.0, 1.0);
  if (u_bloomStrength > 0.0) {
    vec3 bb = b * u_bloomStrength;
    lit = lit + bb * (1.0 - lit * 0.5);
  }
  return vec4(min(lit, vec3(1.0)), c.a);
}
void main() {
  bool left = u_split >= 0.0 && gl_FragCoord.x < u_split;
  vec4 o = shade(left ? u_splitMode : u_mode);
  float d = abs(gl_FragCoord.x - u_split);
  if (u_split >= 0.0 && d < 2.5) o.rgb = mix(o.rgb, vec3(0.93, 0.86, 0.68), 1.0 - smoothstep(1.0, 2.5, d));  // bone line
  gl_FragColor = o;
}
)";

// UI marks, after each mark draw: what it changed (lighting_logic MarkWeight), the colour it left (window px, kLightVs).
const char* kMarkFs = R"(#version 130
uniform sampler2D u_before;  // the view before the mark draw (window px)
uniform sampler2D u_after;   // and after it
void main() {
  ivec2 w = ivec2(floor(gl_FragCoord.xy));
  vec3 b = texelFetch(u_before, w, 0).rgb;
  vec3 a = texelFetch(u_after, w, 0).rgb;
  vec3 d3 = abs(a - b);
  float k = smoothstep(2.0 / 255.0, 24.0 / 255.0, max(d3.r, max(d3.g, d3.b)));
  if (k <= 0.0) discard;
  gl_FragColor = vec4(a, k);
}
)";

// UI marks, right after the composite: where the scene still shows what a mark draw left (nothing drawn over it since,
// lighting_logic MarkShows), the engine's own pixel goes back over the lit one, unlit (blend: src alpha = the mark's share).
const char* kMarkShowFs = R"(#version 130
uniform sampler2D u_scene;  // the scene copy (viewport px)
uniform sampler2D u_mark;   // the mark buffer (window px)
uniform vec2 u_vpOrigin;
void main() {
  ivec2 w = ivec2(floor(gl_FragCoord.xy));
  ivec2 ms = textureSize(u_mark, 0);
  if (w.x >= ms.x || w.y >= ms.y) discard;
  vec4 k = texelFetch(u_mark, w, 0);
  if (k.a <= 0.0) discard;
  vec4 c = texelFetch(u_scene, w - ivec2(u_vpOrigin), 0);
  if (any(greaterThan(abs(c.rgb - k.rgb), vec3(1.5 / 255.0)))) discard;
  gl_FragColor = vec4(c.rgb, k.a);
}
)";

// Solid fill (the glow mask): quads in light-buffer pixels.
const char* kFillFs = R"(#version 130
void main() { gl_FragColor = vec4(1.0); }
)";

// Painted emitter glow (lighting_logic PaintedGlowWeight): the scene's bright pixels around a baked light's
// painted flame, into the emissive buffer (window px; blend MAX with the effect captures).
const char* kPaintFs = R"(#version 130
uniform sampler2D u_scene;  // the scene copy (viewport px)
uniform vec2 u_vpOrigin;
uniform vec4 u_map;         // area = phys * xy + zw
uniform vec3 u_emitter;     // area x, y, core radius
uniform float u_gain;
uniform vec3 u_engineTint;
void main() {
  vec2 p = gl_FragCoord.xy - u_vpOrigin;
  ivec2 ip = ivec2(floor(p));
  ivec2 sz = textureSize(u_scene, 0);
  if (ip.x < 0 || ip.y < 0 || ip.x >= sz.x || ip.y >= sz.y) discard;
  vec3 c = min(texelFetch(u_scene, ip, 0).rgb / max(u_engineTint, vec3(0.2)), vec3(1.0));
  vec2 m = (p + 0.5) * u_map.xy + u_map.zw;
  float d = length(m - u_emitter.xy);
  float v = max(c.r, max(c.g, c.b));
  float w = smoothstep(0.70, 0.92, v) * (1.0 - smoothstep(0.5 * u_emitter.z, u_emitter.z, d));
  if (w <= 0.0) discard;
  gl_FragColor = vec4(min(c * w * u_gain, vec3(1.0)), 1.0);
}
)";

// Doorways and windows that shine at night (glow.bin, tools/night_glow.py): screened over the lit picture, never over a
// creature that stands in front of them.
const char* kNightGlowFs = R"(#version 130
uniform sampler2D u_glow;   // rgb, area px / u_texel
uniform sampler2D u_info;   // sprite buffer (viewport px)
uniform sampler2D u_cov;    // creature coverage (window px)
uniform int u_sprites;
uniform int u_covValid;
uniform vec2 u_vpOrigin;
uniform vec4 u_map;         // area = phys * xy + zw
uniform float u_texel;
uniform float u_k;
void main() {
  vec2 p = gl_FragCoord.xy - u_vpOrigin;
  vec2 uv = ((p + 0.5) * u_map.xy + u_map.zw) / (u_texel * vec2(textureSize(u_glow, 0)));
  if (uv.x < 0.0 || uv.y < 0.0 || uv.x > 1.0 || uv.y > 1.0) discard;
  if (u_sprites == 1 && texelFetch(u_info, ivec2(floor(p)), 0).g >= 0.0) discard;
  float open = u_covValid == 1 ? 1.0 - texelFetch(u_cov, ivec2(floor(gl_FragCoord.xy)), 0).a : 1.0;
  gl_FragColor = vec4(texture(u_glow, uv).rgb * u_k * open, 1.0);
}
)";

// Torches and fires of the night (nightlamps.tsv; pictures nightlamps.bin, colour premultiplied by alpha).
const char* kLampFs = R"(#version 130
uniform sampler2D u_atlas;
uniform sampler2D u_info;   // sprite buffer (viewport px)
uniform sampler2D u_cov;    // creature coverage (window px)
uniform int u_sprites;
uniform int u_covValid;
uniform vec2 u_vpOrigin;
uniform vec4 u_map;         // area = phys * xy + zw
uniform vec4 u_rect;        // area px: left, top, right, bottom
uniform vec4 u_cell;        // atlas px: left, top, width, height
uniform float u_k;
uniform int u_original;     // 1 = as a picture of the original game: one pixel per area px, few colours
uniform int u_hardEdge;     // ... with a see-through colour instead of soft edges (the torch, not its flames)
vec4 cell(vec2 q) {
  if (q.x < 0.0 || q.y < 0.0 || q.x > 1.0 || q.y > 1.0) return vec4(0.0);
  return texture(u_atlas, (u_cell.xy + clamp(q * u_cell.zw, vec2(0.5), u_cell.zw - 0.5)) / vec2(textureSize(u_atlas, 0)));
}
// The pixel at whole area px a: the mean of what it covers, then the colours of a 256 colour picture.
vec4 px(vec2 a) {
  vec4 c = vec4(0.0);
  for (int j = 0; j < 3; ++j)
    for (int i = 0; i < 3; ++i) c += cell((a + (vec2(i, j) + 0.5) / 3.0 - u_rect.xy) / (u_rect.zw - u_rect.xy));
  c /= 9.0;
  if (u_hardEdge == 1) c = c.a < 0.5 ? vec4(0.0) : vec4(c.rgb / c.a, 1.0);
  c.rgb = floor(c.rgb * 18.0 + 0.5) / 18.0;
  return c;
}
void main() {
  vec2 p = gl_FragCoord.xy - u_vpOrigin;
  vec2 q = ((p + 0.5) * u_map.xy + u_map.zw - u_rect.xy) / (u_rect.zw - u_rect.xy);
  if (q.x < 0.0 || q.y < 0.0 || q.x > 1.0 || q.y > 1.0) discard;
  if (u_sprites == 1 && texelFetch(u_info, ivec2(floor(p)), 0).g >= 0.0) discard;
  float open = u_covValid == 1 ? 1.0 - texelFetch(u_cov, ivec2(floor(gl_FragCoord.xy)), 0).a : 1.0;
  vec4 c;
  if (u_original == 1) {  // enlarged the way the engine enlarges its own pictures: between the four nearest pixels
    vec2 a = (p + 0.5) * u_map.xy + u_map.zw - 0.5;
    vec2 f = fract(a), b = floor(a);
    c = mix(mix(px(b), px(b + vec2(1.0, 0.0)), f.x), mix(px(b + vec2(0.0, 1.0)), px(b + vec2(1.0, 1.0)), f.x), f.y);
  } else {
    c = cell(q);
  }
  gl_FragColor = c * u_k * open;
}
)";

// Bloom (GemRB PostFS modes 0/1): bright pass of the scene under the glow mask, separable 9-tap blur.
const char* kPostFs = R"(#version 130
uniform int u_mode;
uniform sampler2D u_src;   // mode 0: the scene copy (framebuffer px); mode 1: the previous bloom buffer
uniform sampler2D u_emis;
uniform sampler2D u_info;  // mode 0: the sprite info buffer (viewport px), for the self-lit gate
uniform vec2 u_srcSize;    // light-buffer size
uniform vec2 u_dir;
uniform float u_threshold;
uniform float u_toPhys;
uniform vec2 u_vpOrigin;
void main() {
  vec2 uv = gl_FragCoord.xy / u_srcSize;
  if (u_mode == 0) {
    vec4 ecs = texelFetch(u_emis, ivec2(floor(gl_FragCoord.xy * u_toPhys + u_vpOrigin)), 0);
    vec3 c = ecs.rgb;
    // A self-lit creature's capture (alpha > 0) where another creature is the last one drawn: hidden behind
    // her, so no bloom from it (lighting_logic BloomSourceGate; 2047.5 = kSelfLitG - 0.5). Effects (no
    // alpha) keep theirs.
    ivec2 ip = ivec2(floor(gl_FragCoord.xy * u_toPhys));
    ivec2 is = textureSize(u_info, 0);
    float sg = ip.x < is.x && ip.y < is.y ? texelFetch(u_info, ip, 0).g : -1.0;
    float e = ecs.a > 0.002 && sg >= 0.0 && sg < 2047.5 ? 0.0 : 1.0;
    float l = max(c.r, max(c.g, c.b));
    float knee = 0.18;
    float soft = clamp(l - u_threshold + knee, 0.0, 2.0 * knee);
    soft = soft * soft / (4.0 * knee + 0.0001);
    float w = max(soft, l - u_threshold) / max(l, 0.0001);
    gl_FragColor = vec4(c * w * e, 1.0);
    return;
  }
  vec2 d = u_dir / u_srcSize;
  vec3 c = texture(u_src, uv).rgb * 0.2270270;
  c += (texture(u_src, uv + d * 1.3846154).rgb + texture(u_src, uv - d * 1.3846154).rgb) * 0.3162162;
  c += (texture(u_src, uv + d * 3.2307692).rgb + texture(u_src, uv - d * 3.2307692).rgb) * 0.0702703;
  gl_FragColor = vec4(c, 1.0);
}
)";

// The light in the air (haze, ground fog), an eighth of the view: soft, and without the creatures. A body and its shadow in it would
// show as ghosts in the fog all round them. a = how much of the floor is to be seen there (the black void round a room has no air).
const char* kAirFs = R"(#version 130
uniform int u_mode;        // 0 the light, 1 what is seen, 2 blur, 3 both together
uniform sampler2D u_a;     // 0, 1: light buffer, scene copy; 2, 3: a buffer of ours
uniform sampler2D u_b;     // 3: the other one
uniform sampler2D u_info;  // sprite buffer (viewport px; G < 0 = no creature)
uniform sampler2D u_cov;   // creature coverage (window px)
uniform int u_covValid;
uniform int u_sprites;
uniform vec2 u_vpOrigin;
uniform vec2 u_vpSize;
uniform vec2 u_dir;        // blur: one texel along x or y
uniform float u_sigma;     // blur: texels
uniform vec3 u_engineTint;
void main() {
  if (u_mode == 2) {
    ivec2 t = ivec2(floor(gl_FragCoord.xy)), last = textureSize(u_a, 0) - ivec2(1);
    int n = int(ceil(u_sigma * 2.5));
    vec4 s = vec4(0.0);
    float k = 0.0;
    for (int i = -n; i <= n; ++i) {
      float w = exp(-float(i * i) / (2.0 * u_sigma * u_sigma));
      s += texelFetch(u_a, clamp(t + ivec2(u_dir) * i, ivec2(0), last), 0) * w;
      k += w;
    }
    gl_FragColor = s / k;
    return;
  }
  if (u_mode == 3) {
    ivec2 t = ivec2(floor(gl_FragCoord.xy));
    vec4 a = texelFetch(u_a, t, 0), b = texelFetch(u_b, t, 0);
    gl_FragColor = vec4(a.rgb / max(a.a, 0.0001), b.r / max(b.a, 0.0001));
    return;
  }
  vec4 s = vec4(0.0);
  for (int j = 0; j < 4; ++j)
    for (int i = 0; i < 4; ++i) {
      vec2 p = min((floor(gl_FragCoord.xy) + (vec2(i, j) + 0.5) / 4.0) * 8.0, u_vpSize - 1.0);
      float w = 1.0;
      if (u_sprites == 1 && texelFetch(u_info, ivec2(p), 0).g >= 0.0) w = 0.0;
      ivec2 q = ivec2(p + u_vpOrigin), z = textureSize(u_cov, 0);
      if (u_covValid == 1 && q.x < z.x && q.y < z.y && texelFetch(u_cov, q, 0).a > 0.1) w = 0.0;
      w += 0.0001;  // the middle of a crowd: its own light is better than none
      vec3 c;
      if (u_mode == 0) c = texture(u_a, p / u_vpSize).rgb;
      else c = vec3(smoothstep(0.008, 0.06, dot(texelFetch(u_a, ivec2(p), 0).rgb / max(u_engineTint, vec3(0.2)), vec3(0.299, 0.587, 0.114))));
      s += vec4(c * w, w);
    }
  gl_FragColor = s / 16.0;
}
)";

// Sprite info pass: one quad per creature frame, writes the sprite buffer (lighting_logic PackSpriteG).
const char* kInfoFs = R"(#version 130
uniform sampler2D u_depth;  // R32F heights of the frame (px)
uniform vec4 u_map;         // area = phys * xy + zw
uniform vec4 u_rect;        // frame left, top (area px), w, h
uniform float u_feet;       // area y of the feet
uniform int u_mirror;
uniform float u_lm;
uniform float u_strength;
uniform int u_hd;           // an HD sprite: smooth heights, reaching 2 px past the x1 silhouette
uniform float u_self;       // a self-lit creature (Ignus): the flag the composite gates its cover by
uniform float u_ao;         // the creature's AO (lighting_logic AoUnder), the same for all of its pixels
float hAt(ivec2 t) {
  ivec2 s = textureSize(u_depth, 0);
  if (t.x < 0 || t.y < 0 || t.x >= s.x || t.y >= s.y) return 0.0;
  return texelFetch(u_depth, t, 0).r;
}
float hSoft(vec2 p) {  // mean of the body's heights around a point (frame px), 0 when there is none
  ivec2 c = ivec2(floor(p));
  float s = 0.0, w = 0.0;
  for (int j = -2; j <= 2; ++j)
    for (int i = -2; i <= 2; ++i) {
      float h = hAt(c + ivec2(i, j));
      if (h <= 0.0) continue;
      vec2 d = vec2(c + ivec2(i, j)) + 0.5 - p;
      float k = exp(-dot(d, d) / 1.6);
      s += k * h;
      w += k;
    }
  return w > 0.0 ? s / w : 0.0;
}
void main() {
  vec2 m = gl_FragCoord.xy * u_map.xy + u_map.zw;
  vec2 f = m - u_rect.xy;
  float pad = u_hd == 1 ? 2.0 : 0.0;
  if (f.x < -pad || f.y < -pad || f.x >= u_rect.z + pad || f.y >= u_rect.w + pad) discard;
  float h, gx, gu;
  if (u_hd == 1) {
    if (u_mirror == 1) f.x = u_rect.z - f.x;
    h = hSoft(f);
    if (h <= 0.0) discard;
    float l = hSoft(f - vec2(1, 0)), r = hSoft(f + vec2(1, 0)), u = hSoft(f - vec2(0, 1)), d = hSoft(f + vec2(0, 1));
    gx = ((r > 0.0 ? r : h) - (l > 0.0 ? l : h)) * 0.5;
    gu = ((u > 0.0 ? u : h) - (d > 0.0 ? d : h)) * 0.5;
  } else {
    ivec2 t = ivec2(floor(f));
    if (u_mirror == 1) t.x = int(u_rect.z) - 1 - t.x;
    h = hAt(t);
    if (h <= 0.0) discard;
    gx = (hAt(t + ivec2(1, 0)) - hAt(t - ivec2(1, 0))) * 0.5;
    gu = (hAt(t - ivec2(0, 1)) - hAt(t + ivec2(0, 1))) * 0.5;
  }
  if (u_mirror == 1) gx = -gx;
  vec3 n = normalize(vec3(-gx * u_strength, 1.0, -gu * u_strength));  // sprite_depth SpriteNormal
  if (n.y < 0.5) {  // never more than 60 degrees off the camera direction
    vec2 xz = normalize(n.xz) * 0.8660254;
    n = vec3(xz.x, 0.5, xz.y);
  }
  float g = floor(clamp(u_lm, 0.0, 1.0) * 15.0 + 0.5) * 64.0 + min(h, 63.0);
  gl_FragData[0] = vec4(max(u_feet - m.y, 0.0), g + u_self * 2048.0, n.x, n.z);  // 2048 = kSelfLitG
  gl_FragData[1] = vec4(u_ao);
}
)";

// Caster silhouette atlas: one quad per slot, each texel = whether the frame pixel it samples (lighting_logic
// SilSource) is the creature (depth > 0), mirrored as drawn.
const char* kSilFs = R"(#version 130
uniform sampler2D u_depth;
uniform vec4 u_slot;    // slot origin x, y, size w, h (atlas px)
uniform vec2 u_frame;   // frame w, h
uniform int u_mirror;
void main() {
  ivec2 t = ivec2(floor((floor(gl_FragCoord.xy) - u_slot.xy + 0.5) / u_slot.zw * u_frame));
  if (u_mirror == 1) t.x = int(u_frame.x) - 1 - t.x;
  ivec2 s = textureSize(u_depth, 0);
  float h = (t.x < 0 || t.y < 0 || t.x >= s.x || t.y >= s.y) ? 0.0 : texelFetch(u_depth, t, 0).r;
  gl_FragColor = vec4(h > 0.0 ? 1.0 : 0.0);
}
)";

// The shadow mesh hands each floor point its sprite point (area px) as the texture coordinate.
const char* kShadowVs = R"(#version 130
uniform vec2 u_target;
out vec2 v_src;
void main() {
  v_src = gl_MultiTexCoord0.xy;
  gl_Position = vec4(gl_Vertex.xy / u_target * 2.0 - 1.0, 0.0, 1.0);
}
)";

// Key-light shadow of one creature (lighting_logic KeyShadowSource; u_mode 2 = the mesh of ShadowPoint): for each floor point, the sprite pixel
// whose projection lands there; its coverage darkens (blend MAX into the shadow buffer).
const char* kShadowFs = R"(#version 130
in vec2 v_src;
uniform sampler2D u_cov;
uniform sampler2D u_height;
uniform vec4 u_map;
uniform vec2 u_vpOrigin;
uniform float u_toPhys;
uniform vec4 u_src;   // frame left, top, w, h (area px)
uniform float u_feet;
uniform vec2 u_dir;   // KeyShadowFrame L (along the light)
uniform vec2 u_wid;   // KeyShadowFrame W (across it)
uniform float u_ax;   // the sprite's anchor x (area px)
uniform float u_k;     // strength (the value written; the composite multiplies the light by 1 - value)
uniform int u_mode;    // 0 silhouette hinged at the anchor, 1 contact shadow: ellipse at (u_src.x, u_feet), radii
                       // u_dir, 2 silhouette standing on its feet (DrawCutoutFeet's mesh, v_src = the sprite point)
uniform float u_blur;  // key_shadow_blur / 100 (0 = one tap)
uniform float u_texel;
uniform int u_hasHeight;
uniform sampler2D u_depth;  // the caster's own depth frame (R32F, frame px; > 0 = its silhouette)
uniform int u_mirror;
uniform float u_lie;        // 1 = the body lies on the floor: no head far from its shadow (soft edge, fade)
uniform int u_crowdCov;     // 1 = read the shared coverage instead (PSTF_LightSet crowd_coverage, A/B)
bool wallAt(vec2 m) {
  if (u_hasHeight == 0) return false;
  ivec2 sz = textureSize(u_height, 0);
  ivec2 t = clamp(ivec2(floor(m / max(u_texel, 1.0))), ivec2(0), sz - ivec2(1));
  return texelFetch(u_height, t, 0).r > 6.0;  // a wall rises here: no shadow pasted on it
}
void main() {
  vec2 phys = gl_FragCoord.xy * u_toPhys;
  vec2 m = phys * u_map.xy + u_map.zw;
  vec2 jx = dFdx(v_src), jy = dFdy(v_src);  // sprite px per light-buffer px (mode 2)
  if (u_mode == 1) {  // lighting_logic ContactShadow
    float r = length((m - vec2(u_src.x, u_feet)) / u_dir);
    if (r >= 1.0 || wallAt(m)) discard;
    gl_FragColor = vec4(u_k * (1.0 - smoothstep(0.3, 1.0, r)));
    return;
  }
  // lighting_logic KeyShadowSource: floor point = anchor + u*W (u_wid) + h*L (u_dir), solved for u and h
  float top = u_feet - u_src.y;
  float det = u_wid.x * u_dir.y - u_wid.y * u_dir.x;
  vec2 q0 = m - vec2(u_ax, u_feet);
  float zc = clamp(u_mode == 2 ? u_feet - v_src.y : (u_wid.x * q0.y - u_wid.y * q0.x) / det, 0.0, top) * (1.0 - u_lie);
  // lighting_logic KeyShadowBlur: a small disc of taps in floor space, a little wider toward the head
  float rad = u_blur * (0.5 + 0.03 * zc);
  float sum = 0.0, w = 0.0;
  for (int i = 0; i < 13; ++i) {
    vec2 o = vec2(0.0);
    if (i > 0) {
      float ang = float(i) * 0.9666 + (i > 6 ? 0.4833 : 0.0);  // 2*pi/6.5: two rings, offset
      o = vec2(cos(ang), sin(ang)) * rad * (i > 6 ? 1.0 : 0.5);
    }
    w += 1.0;
    vec2 s;
    if (u_mode == 2) {
      vec2 b = o / (u_map.xy * u_toPhys);
      vec2 d = jx * b.x + jy * b.y;
      s = v_src + d * min(1.0, 24.0 / max(length(d), 0.001));  // a folded leg: the step stays near it
    } else {
      vec2 q = m + o - vec2(u_ax, u_feet);
      float z = (u_wid.x * q.y - u_wid.y * q.x) / det;
      if (z <= 0.0 || z > top) continue;
      s = vec2(u_ax + (q.x * u_dir.y - q.y * u_dir.x) / det, u_feet - z);
    }
    if (s.x < u_src.x || s.x >= u_src.x + u_src.z) continue;
    if (u_crowdCov == 1) {  // the old read (A/B probe only): everyone's coverage inside this frame rect
      ivec2 cp = ivec2(floor((s - u_map.zw) / u_map.xy + u_vpOrigin));
      ivec2 cs = textureSize(u_cov, 0);
      if (cp.x < 0 || cp.y < 0 || cp.x >= cs.x || cp.y >= cs.y) continue;
      sum += texelFetch(u_cov, cp, 0).a;
    } else {  // the caster's own silhouette (lighting_logic SilTexel: never a neighbour's pixels)
      ivec2 t = ivec2(floor(s - u_src.xy));
      if (u_mirror == 1) t.x = int(u_src.z) - 1 - t.x;
      ivec2 ds = textureSize(u_depth, 0);
      if (t.x < 0 || t.y < 0 || t.x >= ds.x || t.y >= ds.y) continue;
      sum += texelFetch(u_depth, t, 0).r > 0.0 ? 1.0 : 0.0;
    }
    if (u_blur <= 0.0) break;  // key_shadow_blur=0: one tap, the hard edge
  }
  float a = min(1.0, 1.25 * sum / max(w, 1.0));  // a little fuller so thin bodies stay solid
  if (u_blur <= 0.0) a = sum;
  if (a <= 0.004 || wallAt(m)) discard;
  gl_FragColor = vec4(u_k * a * (1.0 - 0.25 * zc / max(top, 1.0)));  // lighting_logic KeyShadowFade
}
)";

unsigned Compile(unsigned type, const char* src, const char* what) {
  const auto& gl = g_gl;
  const unsigned s = gl.CreateShader(type);
  gl.ShaderSource(s, 1, &src, nullptr);
  gl.CompileShader(s);
  int ok = 0;
  gl.GetShaderiv(s, kCompileStatus, &ok);
  if (!ok) {
    char buf[1024] = {};
    gl.GetShaderInfoLog(s, sizeof buf - 1, nullptr, buf);
    Log("lighting: %s shader failed: %s", what, buf);
    gl.DeleteShader(s);
    return 0;
  }
  return s;
}

unsigned Link(const char* vs, const char* fs, const char* what) {
  const auto& gl = g_gl;
  const unsigned v = Compile(kVertexShader, vs, what), f = Compile(kFragmentShader, fs, what);
  if (!v || !f) return 0;
  const unsigned p = gl.CreateProgram();
  gl.AttachShader(p, v);
  gl.AttachShader(p, f);
  gl.LinkProgram(p);
  gl.DeleteShader(v);
  gl.DeleteShader(f);
  int ok = 0;
  gl.GetProgramiv(p, kLinkStatus, &ok);
  if (!ok) {
    char buf[1024] = {};
    gl.GetProgramInfoLog(p, sizeof buf - 1, nullptr, buf);
    Log("lighting: %s program failed: %s", what, buf);
    return 0;
  }
  return p;
}

unsigned NewTexture(int filter) {
  const auto& gl = g_gl;
  unsigned t = 0;
  gl.GenTextures(1, &t);
  gl.BindTexture(kTex2D, t);
  gl.TexParameteri(kTex2D, kMinFilter, filter);
  gl.TexParameteri(kTex2D, kMagFilter, filter);
  gl.TexParameteri(kTex2D, kWrapS, kClampEdge);
  gl.TexParameteri(kTex2D, kWrapT, kClampEdge);
  return t;
}

// One-time GL setup (inside the composite: the engine's context is current, state is saved).
bool SetUp() {
  if (g_ready) return true;
  if (g_off) return false;
  perf::Scope timed("lighting GL set-up (shaders)");
  g_off = true;  // until everything below succeeded
  if (!engine::EngineProgram(0)) {
    Log("lighting: off, the engine runs without shaders (Baldur.lua Shaders=0)");
    return false;
  }
  const char* ver = reinterpret_cast<const char*>(g_gl.GetString(kVersion));
  g_light_prog = Link(kLightVs, kLightFs, "light");
  g_comp_prog = Link(kCompVs, kCompFs, "composite");
  g_fill_prog = Link(kLightVs, kFillFs, "fill");
  g_post_prog = Link(kLightVs, kPostFs, "bloom");
  g_air_prog = Link(kLightVs, kAirFs, "air light");
  g_info_prog = Link(kLightVs, kInfoFs, "sprite info");
  g_shadow_prog = Link(kShadowVs, kShadowFs, "key shadow");
  g_paint_prog = Link(kLightVs, kPaintFs, "painted glow");
  g_glow_prog = Link(kLightVs, kNightGlowFs, "night glow");
  g_lamp_prog = Link(kLightVs, kLampFs, "night lamps");
  g_sil_prog = Link(kLightVs, kSilFs, "silhouette atlas");
  if (!g_light_prog || !g_comp_prog || !g_fill_prog || !g_post_prog || !g_info_prog || !g_shadow_prog ||
      !g_paint_prog || !g_glow_prog || !g_lamp_prog || !g_sil_prog || !g_air_prog) {
    Log("lighting: off, shaders did not build (GL %s)", ver ? ver : "?");
    return false;
  }
  auto& gl = g_gl;
  const unsigned lp = g_light_prog, cp = g_comp_prog;
  g_lu = {gl.GetUniformLocation(lp, "u_target"),       gl.GetUniformLocation(lp, "u_scene"),
          gl.GetUniformLocation(lp, "u_height"),       gl.GetUniformLocation(lp, "u_normalMap"),
          gl.GetUniformLocation(lp, "u_map"),          gl.GetUniformLocation(lp, "u_toPhys"),
          gl.GetUniformLocation(lp, "u_lightPos"),     gl.GetUniformLocation(lp, "u_lightColor"),
          gl.GetUniformLocation(lp, "u_hasHeight"),    gl.GetUniformLocation(lp, "u_hasNormals"),
          gl.GetUniformLocation(lp, "u_occlSteps"),    gl.GetUniformLocation(lp, "u_occlBias"),
          gl.GetUniformLocation(lp, "u_occlThickness"), gl.GetUniformLocation(lp, "u_texel"),
          gl.GetUniformLocation(lp, "u_bump"),         gl.GetUniformLocation(lp, "u_normalStrength"),
          gl.GetUniformLocation(lp, "u_debug"),        gl.GetUniformLocation(lp, "u_info"),
          gl.GetUniformLocation(lp, "u_cov"),          gl.GetUniformLocation(lp, "u_sprites"),
          gl.GetUniformLocation(lp, "u_spriteOccl"),   gl.GetUniformLocation(lp, "u_vpOrigin"),
          gl.GetUniformLocation(lp, "u_spriteGain"),   gl.GetUniformLocation(lp, "u_owner"),
          gl.GetUniformLocation(lp, "u_spriteShadow"), gl.GetUniformLocation(lp, "u_lshadow"),
          gl.GetUniformLocation(lp, "u_useLS"),        gl.GetUniformLocation(lp, "u_walls"),
          gl.GetUniformLocation(lp, "u_wallOn"),       {}};
  for (int i = 0; i < 8; ++i) g_lu.wall_w[i] = gl.GetUniformLocation(lp, ("u_wallW[" + std::to_string(i) + "]").c_str());
  g_cu = {gl.GetUniformLocation(cp, "u_scene"),  gl.GetUniformLocation(cp, "u_light"),
          gl.GetUniformLocation(cp, "u_vpOrigin"), gl.GetUniformLocation(cp, "u_vpSize"),
          gl.GetUniformLocation(cp, "u_mode"),   gl.GetUniformLocation(cp, "u_keep"),
          gl.GetUniformLocation(cp, "u_maxLight"), gl.GetUniformLocation(cp, "u_emis"),
          gl.GetUniformLocation(cp, "u_bloom"),  gl.GetUniformLocation(cp, "u_height"),
          gl.GetUniformLocation(cp, "u_map"),    gl.GetUniformLocation(cp, "u_texel"),
          gl.GetUniformLocation(cp, "u_hasHeight"), gl.GetUniformLocation(cp, "u_emisKeep"),
          gl.GetUniformLocation(cp, "u_bloomStrength"), gl.GetUniformLocation(cp, "u_atmo"),
          gl.GetUniformLocation(cp, "u_hazeColour"), gl.GetUniformLocation(cp, "u_fxBoost"),
          gl.GetUniformLocation(cp, "u_fringe"), gl.GetUniformLocation(cp, "u_info"),
          gl.GetUniformLocation(cp, "u_cov"), gl.GetUniformLocation(cp, "u_shadow"),
          gl.GetUniformLocation(cp, "u_sprites"), gl.GetUniformLocation(cp, "u_ambient"),
          gl.GetUniformLocation(cp, "u_shadowStrength"), gl.GetUniformLocation(cp, "u_covValid"),
          gl.GetUniformLocation(cp, "u_engineTint"), gl.GetUniformLocation(cp, "u_lm"),
          gl.GetUniformLocation(cp, "u_lmPool"), gl.GetUniformLocation(cp, "u_lmMean"),
          gl.GetUniformLocation(cp, "u_lmArea"), gl.GetUniformLocation(cp, "u_ao"),
          gl.GetUniformLocation(cp, "u_spriteAO"), gl.GetUniformLocation(cp, "u_aoTexel"),
          gl.GetUniformLocation(cp, "u_fxm"), gl.GetUniformLocation(cp, "u_fxmValid"),
          gl.GetUniformLocation(cp, "u_normalMap"), gl.GetUniformLocation(cp, "u_hasNormals"),
          gl.GetUniformLocation(cp, "u_heightMax"), gl.GetUniformLocation(cp, "u_split"),
          gl.GetUniformLocation(cp, "u_splitMode"), gl.GetUniformLocation(cp, "u_keyL"),
          gl.GetUniformLocation(cp, "u_keyW"), gl.GetUniformLocation(cp, "u_keyK"),
          gl.GetUniformLocation(cp, "u_shadowFill"), gl.GetUniformLocation(cp, "u_nCast")};
  for (int i = 0; i < 32; ++i) {
    char name[32];
    snprintf(name, sizeof name, "u_castA[%d]", i);
    g_cu.cast_a[i] = gl.GetUniformLocation(cp, name);
    snprintf(name, sizeof name, "u_castW[%d]", i);
    g_cu.cast_w[i] = gl.GetUniformLocation(cp, name);
    snprintf(name, sizeof name, "u_castH[%d]", i);
    g_cu.cast_h[i] = gl.GetUniformLocation(cp, name);
  }
  g_cu.sil = gl.GetUniformLocation(cp, "u_sil");
  g_cu.crowd_cov = gl.GetUniformLocation(cp, "u_crowdCov");
  g_cu.emis_valid = gl.GetUniformLocation(cp, "u_emisValid");
  g_cu.spr_ao = gl.GetUniformLocation(cp, "u_sprAo");
  g_cu.air = gl.GetUniformLocation(cp, "u_air");
  g_cu.air_tint = gl.GetUniformLocation(cp, "u_airTint");
  g_cu.air_time = gl.GetUniformLocation(cp, "u_airTime");
  g_cu.air_light = gl.GetUniformLocation(cp, "u_airLight");
  g_cu.air_wind = gl.GetUniformLocation(cp, "u_airWind");
  g_cu.wall_h = gl.GetUniformLocation(cp, "u_wallH");
  g_cu.wall_h_on = gl.GetUniformLocation(cp, "u_wallHOn");
  g_slu = {gl.GetUniformLocation(g_sil_prog, "u_target"), gl.GetUniformLocation(g_sil_prog, "u_depth"),
           gl.GetUniformLocation(g_sil_prog, "u_slot"), gl.GetUniformLocation(g_sil_prog, "u_frame"),
           gl.GetUniformLocation(g_sil_prog, "u_mirror")};
  const unsigned np = g_paint_prog;
  g_pnu = {gl.GetUniformLocation(np, "u_target"),  gl.GetUniformLocation(np, "u_scene"),
           gl.GetUniformLocation(np, "u_vpOrigin"), gl.GetUniformLocation(np, "u_map"),
           gl.GetUniformLocation(np, "u_emitter"), gl.GetUniformLocation(np, "u_gain"),
           gl.GetUniformLocation(np, "u_engineTint")};
  const unsigned lamp_p = g_lamp_prog;
  g_pu_lamp = {gl.GetUniformLocation(lamp_p, "u_target"),   gl.GetUniformLocation(lamp_p, "u_atlas"),
               gl.GetUniformLocation(lamp_p, "u_info"),     gl.GetUniformLocation(lamp_p, "u_cov"),
               gl.GetUniformLocation(lamp_p, "u_sprites"),  gl.GetUniformLocation(lamp_p, "u_covValid"),
               gl.GetUniformLocation(lamp_p, "u_vpOrigin"), gl.GetUniformLocation(lamp_p, "u_map"),
               gl.GetUniformLocation(lamp_p, "u_rect"),     gl.GetUniformLocation(lamp_p, "u_cell"),
               gl.GetUniformLocation(lamp_p, "u_k"),        gl.GetUniformLocation(lamp_p, "u_original"),
               gl.GetUniformLocation(lamp_p, "u_hardEdge")};
  const unsigned gp = g_glow_prog;
  g_gu = {gl.GetUniformLocation(gp, "u_target"),  gl.GetUniformLocation(gp, "u_glow"),
          gl.GetUniformLocation(gp, "u_info"),    gl.GetUniformLocation(gp, "u_cov"),
          gl.GetUniformLocation(gp, "u_sprites"), gl.GetUniformLocation(gp, "u_covValid"),
          gl.GetUniformLocation(gp, "u_vpOrigin"), gl.GetUniformLocation(gp, "u_map"),
          gl.GetUniformLocation(gp, "u_texel"),   gl.GetUniformLocation(gp, "u_k")};
  g_fu = {gl.GetUniformLocation(g_fill_prog, "u_target")};
  const unsigned ap = g_air_prog;
  g_au = {gl.GetUniformLocation(ap, "u_target"),   gl.GetUniformLocation(ap, "u_mode"),
          gl.GetUniformLocation(ap, "u_a"),        gl.GetUniformLocation(ap, "u_b"),
          gl.GetUniformLocation(ap, "u_info"),     gl.GetUniformLocation(ap, "u_cov"),
          gl.GetUniformLocation(ap, "u_covValid"), gl.GetUniformLocation(ap, "u_sprites"),
          gl.GetUniformLocation(ap, "u_vpOrigin"), gl.GetUniformLocation(ap, "u_vpSize"),
          gl.GetUniformLocation(ap, "u_dir"),      gl.GetUniformLocation(ap, "u_sigma"),
          gl.GetUniformLocation(ap, "u_engineTint")};
  const unsigned pp = g_post_prog;
  g_pu = {gl.GetUniformLocation(pp, "u_mode"),    gl.GetUniformLocation(pp, "u_src"),
          gl.GetUniformLocation(pp, "u_emis"),    gl.GetUniformLocation(pp, "u_srcSize"),
          gl.GetUniformLocation(pp, "u_dir"),     gl.GetUniformLocation(pp, "u_threshold"),
          gl.GetUniformLocation(pp, "u_toPhys"),  gl.GetUniformLocation(pp, "u_target"),
          gl.GetUniformLocation(pp, "u_vpOrigin"), gl.GetUniformLocation(pp, "u_info")};
  const unsigned ip = g_info_prog, sp = g_shadow_prog;
  g_iu = {gl.GetUniformLocation(ip, "u_target"), gl.GetUniformLocation(ip, "u_depth"),
          gl.GetUniformLocation(ip, "u_map"),    gl.GetUniformLocation(ip, "u_rect"),
          gl.GetUniformLocation(ip, "u_feet"),   gl.GetUniformLocation(ip, "u_mirror"),
          gl.GetUniformLocation(ip, "u_lm"),     gl.GetUniformLocation(ip, "u_strength"),
          gl.GetUniformLocation(ip, "u_hd"),     gl.GetUniformLocation(ip, "u_self"),
          gl.GetUniformLocation(ip, "u_ao")};
  g_su = {gl.GetUniformLocation(sp, "u_target"), gl.GetUniformLocation(sp, "u_cov"),
          gl.GetUniformLocation(sp, "u_map"),    gl.GetUniformLocation(sp, "u_vpOrigin"),
          gl.GetUniformLocation(sp, "u_toPhys"), gl.GetUniformLocation(sp, "u_src"),
          gl.GetUniformLocation(sp, "u_feet"),   gl.GetUniformLocation(sp, "u_dir"),
          gl.GetUniformLocation(sp, "u_k"),      gl.GetUniformLocation(sp, "u_height"),
          gl.GetUniformLocation(sp, "u_texel"),  gl.GetUniformLocation(sp, "u_hasHeight"),
          gl.GetUniformLocation(sp, "u_mode"),   gl.GetUniformLocation(sp, "u_blur"),
          gl.GetUniformLocation(sp, "u_wid"),    gl.GetUniformLocation(sp, "u_ax"),
          gl.GetUniformLocation(sp, "u_depth"),  gl.GetUniformLocation(sp, "u_mirror"),
          gl.GetUniformLocation(sp, "u_crowdCov"), gl.GetUniformLocation(sp, "u_lie")};
  gl.ActiveTexture(kTexture0);
  g_scene_tex = NewTexture(kNearest);
  g_light_tex = NewTexture(kLinear);
  g_emis_tex = NewTexture(kNearest);  // emissive capture, sized to the world viewport (Capture*)
  g_bloom_tex[0] = NewTexture(kLinear);
  g_bloom_tex[1] = NewTexture(kLinear);
  for (unsigned& t : g_air_tex) t = NewTexture(kLinear);
  gl.GenFramebuffers(3, g_air_fbo);
  gl.GenFramebuffers(1, &g_light_fbo);
  gl.GenFramebuffers(1, &g_emis_fbo);
  gl.GenFramebuffers(2, g_bloom_fbo);
  g_info_tex = NewTexture(kNearest);
  g_sprao_tex = NewTexture(kNearest);
  g_cov_tex = NewTexture(kNearest);
  g_shadow_tex = NewTexture(kLinear);
  gl.GenFramebuffers(1, &g_info_fbo);
  gl.GenFramebuffers(1, &g_cov_fbo);
  gl.GenFramebuffers(1, &g_shadow_fbo);
  g_lshadow_tex = NewTexture(kNearest);
  gl.GenFramebuffers(1, &g_lshadow_fbo);
  g_fxm_tex = NewTexture(kNearest);
  gl.GenFramebuffers(1, &g_fxm_fbo);
  g_sil_tex = NewTexture(kNearest);
  gl.TexImage2D(kTex2D, 0, kRgba8, kSilCols * kSilSlotW, kSilRows * kSilSlotH, 0, kRgba, kUByte, nullptr);
  gl.GenFramebuffers(1, &g_sil_fbo);
  gl.BindFramebuffer(kFramebuffer, g_sil_fbo);
  gl.FramebufferTexture2D(kFramebuffer, kColorAttach0, kTex2D, g_sil_tex, 0);
  if (gl.CheckFramebufferStatus(kFramebuffer) != kFbComplete) Log("lighting: silhouette atlas incomplete");
  gl.BindFramebuffer(kFramebuffer, 0);
  g_mk_prog = Link(kLightVs, kMarkFs, "ui marks");
  g_mk_show_prog = Link(kLightVs, kMarkShowFs, "ui marks shown");
  g_mk_before = NewTexture(kNearest);
  g_mk_after = NewTexture(kNearest);
  g_mk_tex = NewTexture(kNearest);
  gl.GenFramebuffers(1, &g_mk_fbo);
  if (!g_mk_prog || !g_mk_show_prog) Log("lighting: the UI mark shaders did not build; selection circles stay lit with the floor");
  g_off = false;
  g_ready = true;
  Log("lighting: GL ready (%s), programs %u/%u, engine draw program %u", ver ? ver : "?", g_light_prog, g_comp_prog,
      engine::EngineProgram(0));
  return true;
}

// The whole file in one read (any thread).
bool ReadFile(const std::string& path, std::vector<uint8_t>* out) {
  std::ifstream f(plat::Local(path), std::ios::binary | std::ios::ate);
  if (!f) return false;
  const std::streamoff n = f.tellg();
  if (n < 0) return false;
  out->resize(size_t(n));
  f.seekg(0);
  return n == 0 || bool(f.read(reinterpret_cast<char*>(out->data()), n));
}

// The area's maps are read and unpacked on a thread from the moment the engine loads its TIS (the area starts loading,
// 100-300 ms before its first frame): they took 23-29 ms of that frame on the game thread (2026-12-10).
struct AreaMaps {
  std::string wed;
  SceneMap height, normal, ao, glow;
  std::vector<std::string> rejected;
};
std::future<AreaMaps> g_maps_ahead;
std::string g_maps_ahead_wed;

AreaMaps ReadAreaMaps(const std::string& wed) {  // any thread: files and pure parsers only
  AreaMaps m;
  m.wed = wed;
  const std::string dir = std::string(DataDir()) + "\\assets\\lighting\\" + wed + "\\";
  std::vector<uint8_t> buf;
  auto load_map = [&](const char* file, const char* magic, int bytes, SceneMap& map) {
    if (!ReadFile(dir + file, &buf)) return;
    if (!UnpackFile(&buf) || !ReadMap(buf.data(), buf.size(), magic, bytes, map)) m.rejected.push_back(file);
  };
  load_map("height.bin", "GLH1", 2, m.height);
  load_map("normal.bin", "GLN1", 3, m.normal);
  load_map("ao.bin", "GLA1", 1, m.ao);
  load_map("glow.bin", "GLW1", 3, m.glow);
  return m;
}

// engine::AddFileLoadListener: a TIS load = an area starts loading (its WED and TIS share the name).
void OnLightingFileLoad(const char* name, int type) {
  if (type != 0x3EB || !g_run) return;
  std::string wed;
  for (int i = 0; i < 8 && name[i]; ++i) wed += char(toupper(static_cast<unsigned char>(name[i])));
  if (wed == g_wed || wed == g_maps_ahead_wed) return;
  g_maps_ahead_wed = wed;
  g_maps_ahead = std::async(std::launch::async, &ReadAreaMaps, wed);
}

void LoadArea(const std::string& wed, uint16_t type) {
  perf::Scope timed("lighting area maps read+unpack");
  g_wed = wed;
  g_area_type = type;
  g_scene = AreaScene();
  g_uploaded = false;
  const std::string dir = std::string(DataDir()) + "\\assets\\lighting\\" + wed + "\\";
  std::vector<uint8_t> buf;
  bool lights_ok = false;
  if (ReadFile(dir + "lights.txt", &buf)) {
    lights_ok = ParseLights(std::string(buf.begin(), buf.end()), g_scene);
    if (!lights_ok) Log("lighting: %s: lights.txt rejected", wed.c_str());
  }
  g_area_added = g_set.area_lights ? AddAreaLights(g_area_lights, wed, &g_scene.lights) : 0;
  g_lamps.clear();
  if (g_set.night_lamps) g_lamps = AddLampProps(g_lamp_table, wed, &g_scene.lights);
  else g_scene.lights.erase(std::remove_if(g_scene.lights.begin(), g_scene.lights.end(), [](const BakedLight& l) { return l.night; }), g_scene.lights.end());
  if (!g_lamps.empty()) Log("lighting: %s: %zu torches and fires at night", wed.c_str(), g_lamps.size());
  g_base_lights = g_scene.lights;
  g_anim_area = 0;  // the animations' lights are added by the frame (UpdateAnimLights), which knows the area
  AreaMaps maps;
  const bool ahead = g_maps_ahead.valid() && g_maps_ahead_wed == wed;
  if (ahead) {
    maps = g_maps_ahead.get();  // done, or nearly: it started when the area began to load
  } else {
    maps = ReadAreaMaps(wed);
  }
  g_maps_ahead_wed.clear();
  for (const std::string& f : maps.rejected) Log("lighting: %s: %s rejected", wed.c_str(), f.c_str());
  g_scene.height = std::move(maps.height);
  g_scene.normal = std::move(maps.normal);
  g_scene.ao = std::move(maps.ao);
  g_scene.glow = std::move(maps.glow);
  Log("lighting: %s: maps %s", wed.c_str(), ahead ? "read ahead (from the area's load on)" : "read now (on the game thread)");
  g_scene.known = lights_ok || g_area_added > 0 || !g_scene.height.empty() || !g_scene.normal.empty();
  if (!g_scene.known) Log("lighting: %s: no lights and no maps for this area, it stays as bright as it is painted", wed.c_str());
  g_ambient = Ambient(type, g_set.ambient, &g_scene, g_set.key_light);
  Log("lighting: %s: %zu baked lights (%zu by hand), key %d, height %dx%d, normals %d, ao %d, type 0x%04X, "
      "ambient %.3f %.3f %.3f",
      wed.c_str(), g_scene.lights.size(), g_area_added, g_scene.has_key ? 1 : 0, g_scene.height.w, g_scene.height.h,
      g_scene.normal.empty() ? 0 : 1, g_scene.ao.empty() ? 0 : 1, type, g_ambient.r, g_ambient.g, g_ambient.b);
  atmosphere::EnterArea(wed);
  atmosphere::EnterParticles(wed, type);
}

// The area animations' lights (animlights.tsv): rebuilt from the engine's CGameStatic objects when the area (or the number of
// them) changes, and each one switched with the engine's own draw test (StaticShown) every 15 frames, so a torch a script puts
// out, or one shown only at night, lights only while it burns. With anim_lights off the area keeps its loaded lights.
std::vector<bool> g_anim_on;
std::vector<std::string> g_anim_bams;
constexpr float kAnimFront = 12.0f;  // px an animation's light hangs in front of the surface its flame is painted on

void UpdateAnimLights(uint64_t area) {
  static uint32_t frames = 0;
  const bool rebuild = area != g_anim_area;
  if (!rebuild && (++frames % 15) != 0) return;
  std::vector<engine::StaticInfo> statics;
  if (g_set.anim_lights && !g_anim_table.empty()) statics = engine::AllStatics(area);
  if (rebuild || statics.size() != g_anim_statics) {
    g_anim_area = area;
    g_anim_statics = statics.size();
    g_scene.lights = g_base_lights;
    g_anim_slots.clear();
    g_anim_on.clear();
    g_anim_bams.clear();
    std::vector<BakedLight> add;
    std::map<std::string, int> lit, unknown;
    size_t& seated = g_anim_seated;
    seated = 0;
    for (const engine::StaticInfo& s : statics) {
      const AnimLightRow* row = FindAnimLight(g_anim_table, s.bam);
      if (!row) ++unknown[s.bam];
      if (!row || !row->lit) continue;
      BakedLight l = AnimLightAt(*row, float(s.x), float(s.y));
      if (!g_scene.height.empty() && SeatOnSurface(&l, HeightAt(g_scene.height, l.x, l.y - l.z), kAnimFront) > 0)
        ++seated;
      add.push_back(l);
      g_anim_slots.push_back({s.id, row->light.strength});
      g_anim_on.push_back(true);
      g_anim_bams.push_back(s.bam);
      ++lit[s.bam];
    }
    g_anim_pools = add.empty() ? 0 : DropPoolsNear(&g_scene.lights, add, 80.0f);
    g_anim_first = g_scene.lights.size();
    g_scene.lights.insert(g_scene.lights.end(), add.begin(), add.end());
    g_anim_names.clear();
    for (const auto& [bam, n] : lit) g_anim_names += (g_anim_names.empty() ? "" : ", ") + bam + " x" + std::to_string(n);
    if (!statics.empty() || g_set.anim_lights)
      Log("lighting: %s: %zu animation lights (%s), %zu pool lights they replace, %zu raised in front of the wall they hang on; "
          "%zu area animations", g_wed.c_str(), add.size(), g_anim_names.empty() ? "none" : g_anim_names.c_str(), g_anim_pools,
          seated, statics.size());
    for (const auto& [bam, n] : unknown)
      Log("lighting: %s: area animation %s (x%d) is not in animlights.tsv: no light (tools/anim_lights.py check)", g_wed.c_str(),
          bam.c_str(), n);
  }
  if (g_anim_slots.empty()) {
    g_anim_shown = 0;
    return;
  }
  uint32_t t = 0;
  engine::WorldTime(&t, nullptr);
  const bool slow = engine::SlowMachine();
  g_anim_shown = 0;
  for (size_t i = 0; i < g_anim_slots.size(); ++i) {
    bool shown = false;
    uint32_t flags = 0;
    for (const engine::StaticInfo& s : statics)
      if (s.id == g_anim_slots[i].id) {
        shown = StaticShown(s.flags, s.schedule, s.ready, slow, t);
        flags = s.flags;
      }
    g_scene.lights[g_anim_first + i].strength = shown ? g_anim_slots[i].strength : 0.0f;
    g_anim_shown += shown ? 1 : 0;
    if (shown != g_anim_on[i]) {
      g_anim_on[i] = shown;
      const BakedLight& l = g_scene.lights[g_anim_first + i];
      Log("lighting: animation light %s at %.0f,%.0f %s (flags %X, world time %u%s)", g_anim_bams[i].c_str(), l.x, l.y,
          shown ? "on" : "off: the engine does not draw it", flags, t, slow ? ", slow machine" : "");
    }
  }
}

// The flames that burn now, for the embers over them: area animations the engine draws and the torches of the night. Not the baked "fire"
// lights: those are a guess from bright orange spots of the map, nearly all of them floorboards and rock (looked at 2026-12-31).
std::vector<atmosphere::Fire> BurningFires() {
  std::vector<atmosphere::Fire> out;
  auto add = [&](const BakedLight& l, float share) {
    if (l.kind != Kind::Fire || share <= 0.02f) return;
    out.push_back({l.x, l.y - l.z, l.y + 4.0f, std::max(5.0f, l.radius * 0.045f), share * std::max(0.4f, std::min(1.2f, l.radius / 220.0f))});
  };
  for (size_t i = 0; i < g_anim_slots.size() && g_anim_first + i < g_scene.lights.size(); ++i)
    add(g_scene.lights[g_anim_first + i], g_scene.lights[g_anim_first + i].strength > 0 ? 1.0f : 0.0f);
  if (g_set.night_lamps && g_night > 0)
    for (const BakedLight& l : g_base_lights)
      if (l.night) add(l, g_night);
  return out;
}

void Upload() {
  if (g_uploaded) return;
  g_uploaded = true;
  perf::Scope timed("lighting area maps upload");
  auto& gl = g_gl;
  gl.ActiveTexture(kTexture0);
  gl.PixelStorei(kUnpackAlign, 1);
  gl.PixelStorei(kUnpackRow, 0);
  auto put = [&](unsigned* tex, const SceneMap& m, int internal, unsigned fmt, unsigned type, const void* data,
                 int filter) {
    if (m.empty()) return;
    if (!*tex) *tex = NewTexture(filter);
    gl.BindTexture(kTex2D, *tex);
    gl.TexImage2D(kTex2D, 0, internal, m.w, m.h, 0, fmt, type, data);
  };
  const std::vector<float> h = HeightFloats(g_scene.height);
  g_height_max = 0;
  for (float v : h) g_height_max = std::max(g_height_max, v);
  put(&g_height_tex, g_scene.height, kR32F, kRed, kFloat, h.data(), kNearest);
  put(&g_normal_tex, g_scene.normal, kRgb8, kRgb, kUByte, g_scene.normal.data.data(), kLinear);
  put(&g_ao_tex, g_scene.ao, kR8, kRed, kUByte, g_scene.ao.data.data(), kNearest);  // sprite AO (AoAt)
  put(&g_glow_tex, g_scene.glow, kRgb8, kRgb, kUByte, g_scene.glow.data.data(), kLinear);
  if (!g_lamp_tex && !g_lamp_atlas.empty()) put(&g_lamp_tex, g_lamp_atlas, kRgba8, kRgba, kUByte, g_lamp_atlas.data.data(), kLinear);
}

void EnsureTargets(int w, int h) {
  auto& gl = g_gl;
  gl.ActiveTexture(kTexture0);
  if (w != g_scene_w || h != g_scene_h) {
    gl.BindTexture(kTex2D, g_scene_tex);
    gl.TexImage2D(kTex2D, 0, kRgba8, w, h, 0, kRgba, kUByte, nullptr);
    g_scene_w = w;
    g_scene_h = h;
    gl.BindTexture(kTex2D, g_info_tex);
    gl.TexImage2D(kTex2D, 0, kRgba16F, w, h, 0, kRgba, kFloat, nullptr);
    gl.BindTexture(kTex2D, g_sprao_tex);
    gl.TexImage2D(kTex2D, 0, kR8, w, h, 0, kRed, kUByte, nullptr);
    gl.BindFramebuffer(kFramebuffer, g_info_fbo);
    gl.FramebufferTexture2D(kFramebuffer, kColorAttach0, kTex2D, g_info_tex, 0);
    gl.FramebufferTexture2D(kFramebuffer, kColorAttach0 + 1, kTex2D, g_sprao_tex, 0);
    const unsigned both[2] = {kColorAttach0, kColorAttach0 + 1};
    gl.DrawBuffers(2, both);  // kept by this framebuffer object
    if (gl.CheckFramebufferStatus(kFramebuffer) != kFbComplete) Log("lighting: sprite buffer %dx%d incomplete", w, h);
    g_info_w = w;
    g_info_h = h;
  }
  const int lw = std::max(1, (w + 1) / 2), lh = std::max(1, (h + 1) / 2);
  if (lw != g_light_w || lh != g_light_h) {
    gl.BindTexture(kTex2D, g_light_tex);
    gl.TexImage2D(kTex2D, 0, kRgba16F, lw, lh, 0, kRgba, kFloat, nullptr);
    gl.BindFramebuffer(kFramebuffer, g_light_fbo);
    gl.FramebufferTexture2D(kFramebuffer, kColorAttach0, kTex2D, g_light_tex, 0);
    const unsigned st = gl.CheckFramebufferStatus(kFramebuffer);
    if (st != kFbComplete) Log("lighting: light buffer %dx%d incomplete (%X)", lw, lh, st);
    auto attach = [&](unsigned tex, unsigned fbo, int internal, unsigned type, const char* what) {
      gl.BindTexture(kTex2D, tex);
      gl.TexImage2D(kTex2D, 0, internal, lw, lh, 0, kRgba, type, nullptr);
      gl.BindFramebuffer(kFramebuffer, fbo);
      gl.FramebufferTexture2D(kFramebuffer, kColorAttach0, kTex2D, tex, 0);
      const unsigned s2 = gl.CheckFramebufferStatus(kFramebuffer);
      if (s2 != kFbComplete) Log("lighting: %s buffer %dx%d incomplete (%X)", what, lw, lh, s2);
    };
    attach(g_bloom_tex[0], g_bloom_fbo[0], kRgba16F, kFloat, "bloom 0");
    attach(g_bloom_tex[1], g_bloom_fbo[1], kRgba16F, kFloat, "bloom 1");
    attach(g_shadow_tex, g_shadow_fbo, kRgba8, kUByte, "shadow");
    attach(g_lshadow_tex, g_lshadow_fbo, kRgba8, kUByte, "light shadow");
    g_light_w = lw;
    g_light_h = lh;
    g_air_w = std::max(1, (w + 7) / 8);
    g_air_h = std::max(1, (h + 7) / 8);
    for (int i = 0; i < 3; ++i) {
      gl.BindTexture(kTex2D, g_air_tex[i]);
      gl.TexImage2D(kTex2D, 0, kRgba16F, g_air_w, g_air_h, 0, kRgba, kFloat, nullptr);
      gl.BindFramebuffer(kFramebuffer, g_air_fbo[i]);
      gl.FramebufferTexture2D(kFramebuffer, kColorAttach0, kTex2D, g_air_tex[i], 0);
      const unsigned s3 = gl.CheckFramebufferStatus(kFramebuffer);
      if (s3 != kFbComplete) Log("lighting: air light buffer %d %dx%d incomplete (%X)", i, g_air_w, g_air_h, s3);
    }
  }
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

void Ground(BakedLight* l, float x, float y) {
  l->grounded = true;
  l->feet_x = x;
  l->feet_y = y;
}
// An effect drawn at a creature's feet point is on that creature (its walls count); a missile in the air is not.
void GroundEffect(const engine::EngineGlowDraw& d, float ox, float oy, BakedLight* l) {
  if (!d.from_fx) return;
  int n = 0;
  const engine::EngineSpriteDraw* s = engine::SpriteDraws(&n);
  for (int i = 0; s && i < n; ++i)
    if (std::abs(s[i].anchor_x - d.anchor_x) <= 6 && std::abs(s[i].anchor_y - d.anchor_y) <= 6)
      return Ground(l, float(s[i].anchor_x) + ox, float(s[i].anchor_y) + oy);
}

// This frame's glow draws (engine adapter, draw space) -> area rects with their table rows, and the
// effect lights they make.
// Buff colour lights: creatures in view with a colour glow effect (8/9/52/61) carry a light of that colour.
// Creature lights (vfxlight.tsv "anim:N", e.g. Ignus burns): fixed at the creature's feet, owned.
// How much of its light the burning creature `id` gives now: its nearest glowing-kind draw (feet at x, y, draw space) says
// how much fire its picture has. *burns = false: the fire is out, it is an ordinary creature to shadows.
float FireNow(int32_t id, const HandLight& h, const engine::EngineSpriteDraw* d, int n, float x, float y, bool alive, double t,
              bool* burns) {
  auto b = std::find_if(g_burning.begin(), g_burning.end(), [&](const Burning& o) { return o.id == id; });
  const bool fresh = b == g_burning.end();
  if (fresh) {
    g_burning.push_back({});
    b = g_burning.end() - 1;
    b->id = id;
    b->t = t;
  }
  b->seen = true;
  const engine::EngineSpriteDraw* mine = nullptr;
  float best = 48.0f * 48.0f;
  for (int i = 0; d && i < n; ++i) {
    const float dx = float(d[i].anchor_x) - x, dy = float(d[i].anchor_y) - y;
    if (d[i].layer || dx * dx + dy * dy >= best || !MatchPattern(h.glow, d[i].resref)) continue;
    best = dx * dx + dy * dy;
    mine = &d[i];
  }
  const float want = mine ? FireOf(mine->resref, mine->cycle, mine->frame) : alive ? b->fire : 0.0f;
  const float was = b->fire;
  b->fire = fresh ? want : FireStep(b->fire, want, t - b->t);
  b->t = t;
  if (mine) b->self_lit = mine->self_lit;
  if ((was > 0.0f) != (b->fire > 0.0f))
    Log("lighting: the fire of creature %d %s (%s cycle %d frame %d, %s)", id, b->fire > 0.0f ? "is back" : "is out",
        mine ? mine->resref : "not drawn", mine ? mine->cycle : -1, mine ? mine->frame : -1, alive ? "alive" : "dead");
  *burns = mine ? want >= kFireOut : b->fire >= kFireOut;
  return b->fire;
}

void GatherBuffLights(const ViewMap& vm, float ox, float oy, int vw, int vh, double t, std::vector<BakedLight>* out) {
  g_buff_lights = 0;
  g_noshadow.clear();
  const bool creature_lights = g_set.hand_lights && g_has_creature_lights;
  int nd = 0;
  const engine::EngineSpriteDraw* draws = creature_lights ? engine::SpriteDraws(&nd) : nullptr;
  if (!g_set.buff_lights && !creature_lights) return;
  float x0, y0, x1, y1;
  ToArea(vm, 0, float(vh), &x0, &y0);
  ToArea(vm, float(vw), 0, &x1, &y1);
  const float margin = 200;
  std::vector<std::pair<uint64_t, double>> seen;
  for (Burning& b : g_burning) b.seen = false;
  for (const engine::SpriteInfo& sp : engine::AllSprites()) {
    // A burning creature that dies keeps its light until the flames in its picture are out.
    const auto burning = std::find_if(g_burning.begin(), g_burning.end(), [&](const Burning& b) { return b.id == sp.id; });
    const bool dying = !sp.alive && g_fire_out && burning != g_burning.end();
    if ((!sp.alive && !dying) || sp.area == 0 || sp.x < x0 - margin || sp.x > x1 + margin || sp.y < y0 - margin ||
        sp.y > y1 + margin + 100 || engine::HiddenSprite(sp, "creature lights"))
      continue;
    if (creature_lights)
      if (const HandLight* h = FindCreatureLight(g_hand, engine::SpriteAnimId(sp.id))) {
        // Where the creature is SHOWN this frame ([smooth] interpolation slides it between ticks; the engine
        // position steps every other tick, which made the light stutter), else its position.
        float fx = float(sp.x), fy = float(sp.y);
        int shown_x = 0, shown_y = 0;
        if (engine::InterpDrawPos(sp.id, &shown_x, &shown_y)) {
          fx = float(shown_x);
          fy = float(shown_y);
        }
        float fire = 1.0f;
        bool burns = true;
        if (h->glow[0]) fire = FireNow(sp.id, *h, draws, nd, fx - ox, fy - oy, sp.alive, t, &burns);
        if (fire <= 0.0f) continue;
        out->push_back(CreatureLightAt(*h, fx, fy, t, g_set.hand_light_gain * fire));
        Ground(&out->back(), fx, fy);
        if (h->noshadow && burns) g_noshadow.emplace_back(fx, fy);
        if (g_cl_trace_left > 0) {  // PSTF_LightCreatureTrace: one sample per drawn frame
          --g_cl_trace_left;
          g_cl_trace.emplace_back(fx, fy);
          float ax = fx, ay = fy;  // the sprite draw's anchor nearest the creature (what the sprite pass uses)
          NearestFeet(draws, nd, ox, oy, &ax, &ay);
          g_cl_trace_anchor.emplace_back(ax, ay);
        }
        g_cl_x = out->back().x;
        g_cl_y = out->back().y;
        g_cl_r = out->back().r;
        ++g_hand_lights;
      }
    if (!g_set.buff_lights || !sp.alive) continue;
    for (const engine::ColorEffectView& e : net::ColorsOf(sp.id)) {
      const BuffLightShape shape = BuffLightFor(e.timing, g_set.weapon_glow_radius, g_set.weapon_glow_gain);
      if (shape.gain <= 0.0f) continue;
      double first = t;
      for (const auto& p : g_color_seen)
        if (p.first == e.key) first = p.second;
      seen.emplace_back(e.key, first);
      Rgb c;
      if (!ColorEffectLight(e.opcode, e.param1, e.param2, t - first, t, g_set.buff_light_gain * shape.gain, &c))
        continue;
      BakedLight l;
      l.x = float(sp.x);
      l.y = float(sp.y);
      l.z = shape.z;
      l.radius = shape.radius;
      l.r = c.r;
      l.g = c.g;
      l.b = c.b;
      l.owned = true;
      Ground(&l, l.x, l.y);
      out->push_back(l);
      ++g_buff_lights;
    }
  }
  g_color_seen.swap(seen);
  g_burning.erase(std::remove_if(g_burning.begin(), g_burning.end(), [](const Burning& b) { return !b.seen; }), g_burning.end());
}

std::vector<BakedLight> GatherFx(float ox, float oy, const ViewMap& vm, int vw, int vh) {
  int n = 0;
  const engine::EngineGlowDraw* d = engine::GlowDraws(&n);
  g_glows.clear();
  g_fx_hits = 0;
  g_hand_lights = 0;
  const double t = double(plat::TickMs());
  std::vector<BakedLight> lights, fixed;
  for (int i = 0; i < n; ++i) {
    GlowDraw g;
    g.x = float(d[i].x) + ox;
    g.y = float(d[i].y) + oy;
    g.w = float(d[i].w);
    g.h = float(d[i].h);
    if (const HandLight* h = g_set.hand_lights ? FindHandLight(g_hand, d[i].resref) : nullptr) {
      fixed.push_back(HandLightAt(*h, g, size_t(i), t, g_set.hand_light_gain));
      GroundEffect(d[i], ox, oy, &fixed.back());
      ++g_hand_lights;
      continue;
    }
    if (d[i].resref[0]) {
      g.vfx = g_vfx.Find(d[i].resref, d[i].cycle, d[i].frame);
      if (!g.vfx) g.vfx = g_vfx_mod.Find(d[i].resref, d[i].cycle, d[i].frame);
    }
    if (g.vfx) ++g_fx_hits;
    static int misses_logged = 0;
    if (!g.vfx && misses_logged < 40) {
      ++misses_logged;
      Log("lighting: glow draw not in the vfx table: '%s' cycle %u frame %u, %dx%d, flags %08X", d[i].resref,
          d[i].cycle, d[i].frame, d[i].w, d[i].h, d[i].flags);
    }
    g_glows.push_back(g);
    BakedLight l;
    if (g_set.fx_lights && FxLight(g, 2.6f, &l)) {
      l.r *= float(d[i].tint & 0xFF) / 255.0f;
      l.g *= float(d[i].tint >> 8 & 0xFF) / 255.0f;
      l.b *= float(d[i].tint >> 16 & 0xFF) / 255.0f;
      GroundEffect(d[i], ox, oy, &l);
      lights.push_back(l);
    }
  }
  g_fx_glows = int(g_glows.size());
  lights = MergeFxLights(std::move(lights), 48.0f, size_t(g_set.fx_budget));
  for (BakedLight& l : lights) {
    const Rgb sc = Saturate({l.r, l.g, l.b}, g_set.fx_light_saturation);
    l.r = sc.r;
    l.g = sc.g;
    l.b = sc.b;
    l.r *= g_set.fx_light_gain;
    l.g *= g_set.fx_light_gain;
    l.b *= g_set.fx_light_gain;
  }
  g_fx_lights = int(lights.size());
  if (!lights.empty()) ++g_fx_frames_with_light;
  g_last_fx = lights;
  GatherBuffLights(vm, ox, oy, vw, vh, t, &fixed);
  // damage hit flashes (statusfx, core/flash_lights.h): carried by the creature hit, gone in under a second
  if (PruneFlashes(t / 1000.0)) {
    for (const FlashLight& f : g_flash_lights) {
      const float k = FlashGain(f, t / 1000.0 - f.t0);
      if (k <= 0.0f) continue;
      BakedLight l;
      l.x = f.x;
      l.y = f.y;
      l.z = f.z;
      l.radius = f.radius;
      l.r = f.r * k;
      l.g = f.g * k;
      l.b = f.b * k;
      l.owned = true;
      Ground(&l, l.x, l.y);
      fixed.push_back(l);
    }
    ++g_flash_lit_frames;
  }
  lights.insert(lights.end(), fixed.begin(), fixed.end());
  return lights;
}

// Painted emitters of the baked lights in view: their bright pixels go into the emissive buffer (after the
// effect captures of this frame, blend MAX), so painted flames keep their brightness and bloom.
bool EnsureEmisBuffer(int w, int h, int prev_draw);
void PaintPass(const ViewMap& vm, int vx, int vy, int vw, int vh) {
  g_painted = 0;
  if (!g_set.painted_glow || !g_set.baked_lights || !(g_set.emissive || g_set.bloom) || g_scene.lights.empty() ||
      g_set.painted_glow_gain <= 0)
    return;
  float ax0, ay0, ax1, ay1;  // the view in area px
  ToArea(vm, 0, float(vh), &ax0, &ay0);
  ToArea(vm, float(vw), 0, &ax1, &ay1);
  struct Em {
    float x, y, core;
    size_t i;
  };
  std::vector<Em> em;
  for (size_t i = 0; i < g_scene.lights.size(); ++i) {
    Em e{0, 0, 0, i};
    if (g_scene.lights[i].strength <= 0) continue;  // an area animation the engine does not draw now
    if (NightLamp(g_scene.lights[i], g_night) <= 0) continue;
    if (!PaintedEmitter(g_scene.lights[i], g_set.painted_core, &e.x, &e.y, &e.core)) continue;
    if (e.x + e.core < std::min(ax0, ax1) || e.x - e.core > std::max(ax0, ax1) ||
        e.y + e.core < std::min(ay0, ay1) || e.y - e.core > std::max(ay0, ay1))
      continue;
    em.push_back(e);
  }
  if (em.empty()) return;
  auto& gl = g_gl;
  const int w = vx + vw, h = vy + vh;
  int draw = 0;
  gl.GetIntegerv(0x8CA6 /*draw fbo*/, &draw);
  if (!EnsureEmisBuffer(w, h, draw)) return;
  gl.BindFramebuffer(kFramebuffer, g_emis_fbo);
  gl.Viewport(0, 0, w, h);
  if (!g_cap_used) {  // no effect capture this frame: the buffer still holds an older frame
    gl.ColorMask(1, 1, 1, 1);
    gl.ClearColor(0, 0, 0, 0);
    gl.Clear(kColorBit);
    g_cap_used = true;
  }
  gl.ColorMask(1, 1, 1, 0);  // painted glow is colour only: alpha is the self-lit creature cover
  gl.UseProgram(g_paint_prog);
  gl.Uniform2f(g_pnu.target, float(w), float(h));
  gl.Uniform1i(g_pnu.scene, 0);
  gl.Uniform2f(g_pnu.vp_origin, float(vx), float(vy));
  gl.Uniform4f(g_pnu.map, vm.ax, vm.ay, vm.bx, vm.by);
  gl.Uniform3f(g_pnu.engine_tint, g_engine_tint.r, g_engine_tint.g, g_engine_tint.b);
  gl.ActiveTexture(kTexture0);
  gl.BindTexture(kTex2D, g_scene_tex);
  gl.Enable(kBlend);
  gl.BlendEquationSeparate(0x8008 /*MAX*/, 0x8008);
  gl.BlendFuncSeparate(kOne, kOne, kOne, kOne);
  const double t = double(plat::TickMs());
  for (const Em& e : em) {
    const BakedLight& l = g_scene.lights[e.i];
    gl.Uniform3f(g_pnu.emitter, e.x, e.y, e.core);
    gl.Uniform1f(g_pnu.gain, g_set.painted_glow_gain * Flicker(l.kind, e.i, t) * NightLamp(l, g_night));
    float x0, y0, x1, y1;
    ToPhys(vm, e.x - e.core, e.y - e.core, &x0, &y0);
    ToPhys(vm, e.x + e.core, e.y + e.core, &x1, &y1);
    Quad(std::min(x0, x1) + float(vx) - 1, std::min(y0, y1) + float(vy) - 1, std::max(x0, x1) + float(vx) + 1,
         std::max(y0, y1) + float(vy) + 1);
    ++g_painted;
  }
  gl.BlendEquationSeparate(kFuncAdd, kFuncAdd);
  gl.Disable(kBlend);
}

// The area's glow map over the lit picture (blend: screen). Off with [lighting] night_lamps.
void NightGlowPass(const ViewMap& vm, int vx, int vy, int vw, int vh) {
  if (!g_set.night_lamps || !g_set.baked_lights || g_night <= 0 || g_scene.glow.empty() || !g_glow_tex) return;
  auto& gl = g_gl;
  gl.UseProgram(g_glow_prog);
  gl.Uniform2f(g_gu.target, float(vx + vw), float(vy + vh));
  gl.Viewport(0, 0, vx + vw, vy + vh);
  gl.Uniform1i(g_gu.glow, 0);
  gl.Uniform1i(g_gu.info, 1);
  gl.Uniform1i(g_gu.cov, 2);
  gl.Uniform1i(g_gu.sprites, g_sprites_valid ? 1 : 0);
  gl.Uniform1i(g_gu.cov_valid, g_cov_used ? 1 : 0);
  gl.Uniform2f(g_gu.vp_origin, float(vx), float(vy));
  gl.Uniform4f(g_gu.map, vm.ax, vm.ay, vm.bx, vm.by);
  gl.Uniform1f(g_gu.texel, float(g_scene.glow.texel > 0 ? g_scene.glow.texel : 2));
  gl.Uniform1f(g_gu.k, g_night);
  gl.ActiveTexture(kTexture0 + 2);
  gl.BindTexture(kTex2D, g_cov_tex);
  gl.ActiveTexture(kTexture0 + 1);
  gl.BindTexture(kTex2D, g_info_tex);
  gl.ActiveTexture(kTexture0);
  gl.BindTexture(kTex2D, g_glow_tex);
  gl.Enable(kBlend);
  gl.BlendEquationSeparate(kFuncAdd, kFuncAdd);
  gl.BlendFuncSeparate(kOne, 0x0301 /*1 - src colour*/, kZero, kOne);
  Quad(float(vx), float(vy), float(vx + vw), float(vy + vh));
  gl.Disable(kBlend);
  gl.Viewport(vx, vy, vw, vh);
}

// The night's torches and fires over the lit picture: post, flames, a soft halo, then the horns in front of the fire. Atlas cells: tools/night_lamps.py.
void NightLampPass(const ViewMap& vm, int vx, int vy, int vw, int vh) {
  g_lamps_drawn = 0;
  const uint64_t hd_tiles = engine::HiresTileState().hd;
  const bool hd_area = hd_tiles != g_hd_tiles;
  g_hd_tiles = hd_tiles;
  if (hd_area != g_hd_area && !g_lamps.empty()) Log("lighting: %s: %s floor, torches %s", g_wed.c_str(), hd_area ? "HD" : "original", LampsOriginal(g_torch_art, hd_area) ? "in original pixels" : "in HD");
  g_hd_area = hd_area;
  const bool original = LampsOriginal(g_torch_art, hd_area);
  if (!g_set.night_lamps || !g_set.baked_lights || g_night <= 0 || g_lamps.empty() || !g_lamp_tex) return;
  auto& gl = g_gl;
  gl.UseProgram(g_lamp_prog);
  gl.Uniform2f(g_pu_lamp.target, float(vx + vw), float(vy + vh));
  gl.Viewport(0, 0, vx + vw, vy + vh);
  gl.Uniform1i(g_pu_lamp.atlas, 0);
  gl.Uniform1i(g_pu_lamp.info, 1);
  gl.Uniform1i(g_pu_lamp.cov, 2);
  gl.Uniform1i(g_pu_lamp.sprites, g_sprites_valid ? 1 : 0);
  gl.Uniform1i(g_pu_lamp.cov_valid, g_cov_used ? 1 : 0);
  gl.Uniform2f(g_pu_lamp.vp_origin, float(vx), float(vy));
  gl.Uniform4f(g_pu_lamp.map, vm.ax, vm.ay, vm.bx, vm.by);
  gl.ActiveTexture(kTexture0 + 2);
  gl.BindTexture(kTex2D, g_cov_tex);
  gl.ActiveTexture(kTexture0 + 1);
  gl.BindTexture(kTex2D, g_info_tex);
  gl.ActiveTexture(kTexture0);
  gl.BindTexture(kTex2D, g_lamp_tex);
  gl.Enable(kBlend);
  gl.BlendEquationSeparate(kFuncAdd, kFuncAdd);
  gl.BlendFuncSeparate(kOne, 0x0303 /*1 - src alpha*/, kZero, kOne);
  const double t = double(plat::TickMs());
  bool shown = false;
  gl.Uniform1i(g_pu_lamp.original, 0);
  gl.Uniform1i(g_pu_lamp.hard_edge, 0);
  const auto draw = [&](float x0, float y0, float x1, float y1, float cx, float cy, float cw, float ch, float k) {
    float ax, ay, bx, by;
    ToPhys(vm, x0, y0, &ax, &ay);
    ToPhys(vm, x1, y1, &bx, &by);
    const float l = std::max(std::min(ax, bx) - 1, 0.0f), r = std::min(std::max(ax, bx) + 1, float(vw));
    const float b = std::max(std::min(ay, by) - 1, 0.0f), u = std::min(std::max(ay, by) + 1, float(vh));
    if (l >= r || b >= u) return;
    shown = true;
    gl.Uniform4f(g_pu_lamp.rect, x0, y0, x1, y1);
    gl.Uniform4f(g_pu_lamp.cell, cx, cy, cw, ch);
    gl.Uniform1f(g_pu_lamp.k, k);
    Quad(l + float(vx), b + float(vy), r + float(vx), u + float(vy));
  };
  for (size_t i = 0; i < g_lamps.size(); ++i) {
    const LampProp& p = g_lamps[i];
    const float s = p.scale, fy = p.y - p.z;  // where the flames sit
    const float fl = Flicker(Kind::Fire, i, t);
    shown = false;
    draw(p.x - 60 * s, fy - 76 * s, p.x + 60 * s, fy + 44 * s, 264, 256, 128, 128, 0.30f * g_night * fl);
    gl.Uniform1i(g_pu_lamp.original, original ? 1 : 0);
    gl.Uniform1i(g_pu_lamp.hard_edge, 1);
    const float h = p.z / 62;  // the torch is modelled 62 px high, in a cell of 44 x 106 px with its foot at 22,96
    if (p.post) draw(p.x - 22 * h, p.y - 96 * h, p.x + 22 * h, p.y + 10 * h, 0, 256, 132, 318, g_night);
    gl.Uniform1i(g_pu_lamp.hard_edge, 0);
    const int f = LampFrame(i, t, 32);
    draw(p.x - 17 * s, fy - 64 * s, p.x + 17 * s, fy + 4 * s, float(f % 16) * 64, float(f / 16) * 128, 64, 128, g_night);
    gl.Uniform1i(g_pu_lamp.hard_edge, 1);
    if (p.post) draw(p.x - 22 * h, p.y - 96 * h, p.x + 22 * h, p.y + 10 * h, 132, 256, 132, 318, g_night);
    gl.Uniform1i(g_pu_lamp.original, 0);
    gl.Uniform1i(g_pu_lamp.hard_edge, 0);
    if (shown) ++g_lamps_drawn;
  }
  gl.Disable(kBlend);
  gl.Viewport(vx, vy, vw, vh);
}

// Bright pass of the emissive capture into bloom 0, blur H into 1, blur V back into 0.
void BloomPass(float to_phys, int vx, int vy) {
  auto& gl = g_gl;
  gl.BindFramebuffer(kFramebuffer, g_bloom_fbo[0]);
  gl.Viewport(0, 0, g_light_w, g_light_h);
  gl.ClearColor(0, 0, 0, 0);
  gl.Clear(kColorBit);
  if (!g_set.bloom || !g_cap_used) return;
  gl.UseProgram(g_post_prog);
  gl.Uniform2f(g_pu.vp_origin, float(vx), float(vy));
  gl.Uniform2f(g_pu.target, float(g_light_w), float(g_light_h));
  gl.Uniform2f(g_pu.src_size, float(g_light_w), float(g_light_h));
  gl.Uniform1f(g_pu.threshold, g_set.bloom_threshold);
  gl.Uniform1f(g_pu.to_phys, to_phys);
  gl.Uniform1i(g_pu.src, 0);
  gl.Uniform1i(g_pu.emis, 4);
  gl.Uniform1i(g_pu.info, 6);  // this frame's sprite info (SpritePass ran first): the self-lit bloom gate
  gl.ActiveTexture(kTexture0 + 4);
  gl.BindTexture(kTex2D, g_emis_tex);
  gl.ActiveTexture(kTexture0 + 6);
  gl.BindTexture(kTex2D, g_info_tex);
  gl.ActiveTexture(kTexture0);
  gl.BindTexture(kTex2D, g_scene_tex);
  gl.Uniform1i(g_pu.mode, 0);
  Quad(0, 0, float(g_light_w), float(g_light_h));
  gl.Uniform1i(g_pu.mode, 1);
  // Each iteration blurs H then V with a wider step, so 2+ iterations give a soft halo around the core.
  for (int it = 0; it < std::max(1, g_set.bloom_passes); ++it)
    for (int pass = 0; pass < 2; ++pass) {
      const float step = 1.0f + 0.5f * float(it);
      gl.BindFramebuffer(kFramebuffer, g_bloom_fbo[1 - pass]);
      gl.BindTexture(kTex2D, g_bloom_tex[pass]);
      gl.Uniform2f(g_pu.dir, pass == 0 ? step : 0.0f, pass == 0 ? 0.0f : step);
      Quad(0, 0, float(g_light_w), float(g_light_h));
    }
  if (g_bloom_req) {  // bloom fbo 0 is bound: the final blur
    std::vector<float> px(size_t(g_light_w) * g_light_h * 4);
    gl.PixelStorei(kPackAlign, 4);
    gl.ReadPixels(0, 0, g_light_w, g_light_h, kRgba, kFloat, px.data());
    float m = 0;
    for (size_t i = 0; i < px.size(); i += 4) m = std::max(m, std::max(px[i], std::max(px[i + 1], px[i + 2])));
    g_bloom_max = m;
    g_bloom_req = false;
    Log("lighting: bloom max %.3f over %zu glow draws", m, g_glows.size());
  }
}

// Reads the falloff light buffer back (it is bound) and checks every 3rd pixel of each drawn light's
// quad against the CPU model. Overlapping lights add up, so only pixels inside exactly one light count.
void Compare(const ViewMap& vm, float to_phys, bool has_h) {
  std::vector<float> px(size_t(g_light_w) * g_light_h * 4);
  g_gl.PixelStorei(kPackAlign, 4);
  g_gl.ReadPixels(0, 0, g_light_w, g_light_h, kRgba, kFloat, px.data());
  const SceneMap* hm = has_h ? &g_scene.height : nullptr;
  const int steps = has_h && g_set.occlusion ? g_set.occlusion_steps : 0;
  g_cmp_n = g_cmp_bad = g_cmp_lit = 0;
  g_cmp_max = 0;
  for (int y = 0; y < g_light_h; y += 3)
    for (int x = 0; x < g_light_w; x += 3) {
      FalloffPixel want{}, f{};
      int inside = 0;
      for (size_t i = 0; i < g_scene.lights.size() && inside < 2; ++i) {
        if (NightLamp(g_scene.lights[i], g_night) <= 0) continue;  // not drawn by day
        Rect r;
        if (!FootprintInBuffer(vm, g_scene.lights[i], to_phys, g_light_w, g_light_h, &r)) continue;
        if (x + 0.5f < r.x0 || x + 0.5f > r.x1 || y + 0.5f < r.y0 || y + 0.5f > r.y1) continue;
        if (DebugFalloffAt(vm, to_phys, x, y, g_scene.lights[i], hm, steps, &f)) {
          want = f;
          ++inside;
        }
      }
      if (inside != 1) continue;
      const float* p = &px[(size_t(y) * g_light_w + x) * 4];
      const float err = std::max(std::fabs(p[0] - want.red), std::fabs(p[1] - want.green));
      ++g_cmp_n;
      if (want.green > 0.01f) ++g_cmp_lit;
      if (err > 0.02f) ++g_cmp_bad;
      g_cmp_max = std::max(g_cmp_max, err);
    }
  g_cmp_req = false;
  g_cmp_done = true;
  Log("lighting: gpu/cpu falloff compare: %d px, %d lit, %d differ > 0.02, max error %.4f", g_cmp_n, g_cmp_lit,
      g_cmp_bad, g_cmp_max);
}

// --- Phase 2: sprite buffer ---------------------------------------------------------------------------
bool HasDepth(const char* res) {
  if (!res || !res[0]) return false;
  return std::binary_search(g_dep_names.begin(), g_dep_names.end(), PackResRef(res));
}

bool HasBody(const char* res) {
  return res && res[0] && std::binary_search(g_body_names.begin(), g_body_names.end(), PackResRef(res));
}

uint64_t DepKey(const char* res, bool body) { return PackResRef(res) | (body ? kBodyKey : 0); }

std::string DepPath(const std::string& res, bool body) {
  return std::string(DataDir()) + "\\assets\\sprites\\" + (body ? "body\\" : "depth\\") + res + ".DEP";
}
std::string Unpacked(uint64_t packed) {
  std::string r;
  for (int i = 0; i < 8 && char(packed >> (8 * i)); ++i) r += char(packed >> (8 * i));
  return r;
}

// Depth files of a creature's other animations, read on a thread when its first one is drawn (same reason as the HD
// tables: the party turns to a new animation together when a fight starts or ends).
BackgroundLoads& DepLoads() {
  static BackgroundLoads* b = new BackgroundLoads(size_t(128) << 20);  // never destroyed: its thread lives as long as the game
  return *b;
}
std::vector<uint64_t> g_dep_families;  // creature codes (high 32 bits of the packed name) already asked for

// The flameless body files of a burning creature go with its depth files: each was read on the game thread (3 to 5 ms) the
// first time he turned to another animation.
std::string BodyLoadKey(const std::string& res) { return res + "/body"; }
void AskBodies(bool (*wanted)(uint64_t name, uint64_t with), uint64_t with) {
  for (uint64_t other : g_body_names) {
    if (!wanted(other, with) || g_deps.count(other | kBodyKey)) continue;
    const std::string r = Unpacked(other), path = DepPath(r, true);
    DepLoads().Ask(BodyLoadKey(r), [path](std::vector<uint8_t>* b, uint64_t*) { return ReadFile(path, b); });
  }
}

void AskDepFamily(uint64_t name) {
  if (!(name >> 56)) return;  // not 8 letters: no creature code
  const uint64_t code = name >> 32;
  if (std::find(g_dep_families.begin(), g_dep_families.end(), code) != g_dep_families.end()) return;
  g_dep_families.push_back(code);
  for (uint64_t other : g_dep_names) {
    if (other >> 32 != code || other == name) continue;
    if (g_deps.count(other)) continue;
    const std::string r = Unpacked(other), path = DepPath(r, false);
    DepLoads().Ask(r, [path](std::vector<uint8_t>* b, uint64_t*) { return ReadFile(path, b); });
  }
  AskBodies([](uint64_t other, uint64_t with) { return other >> 32 == with; }, code);
}

void DropOldestDeps(size_t more) {
  while (!g_deps.empty() && (g_deps.size() >= g_max_deps || g_dep_bytes + more > g_max_dep_bytes)) {  // least recently used
    auto old = g_deps.begin();
    for (auto it = g_deps.begin(); it != g_deps.end(); ++it)
      if (it->second.used < old->second.used) old = it;
    g_dep_bytes -= old->second.file.bytes.size();
    g_deps.erase(old);
  }
}

// body: the flameless body file instead of the depth file.
const DepFile* LoadDep(const char* res, bool body = false) {
  const uint64_t name = DepKey(res, body);
  const auto found = g_deps.find(name);
  if (found != g_deps.end()) {
    found->second.used = g_frames;
    return found->second.ok ? &found->second.file : nullptr;
  }
  DropOldestDeps(0);
  DepEntry e;
  e.name = name;
  e.used = g_frames;
  std::vector<uint8_t> buf;
  const std::string r = Unpacked(PackResRef(res));
  bool read = DepLoads().Take(body ? BodyLoadKey(r) : r, &buf);
  if (read) {
    ++g_deps_ahead;
  } else {
    perf::Scope timed(body ? "lighting body file read" : "lighting depth file read");
    ++g_deps_sync;
    read = ReadFile(DepPath(r, body), &buf);
  }
  e.ok = read && ParseDep(std::move(buf), &e.file);
  if (!e.ok) Log("lighting: depth file %s unreadable", DepPath(r, body).c_str());
  g_dep_bytes += e.file.bytes.size();
  DepEntry& in = g_deps[name] = std::move(e);
  if (!body) AskDepFamily(name);
  else AskBodies([](uint64_t other, uint64_t with) { return other >> 32 == with; }, (name & ~kBodyKey) >> 32);
  return in.ok ? &in.file : nullptr;
}

// Depth files the preload threads have read go into the cache, a few per frame (parsing is the tables only).
void PumpDepthPreload() {
  if (g_dep_pending.empty()) return;
  perf::Scope timed("lighting depth preload");
  size_t moved = 0;
  for (auto it = g_dep_pending.begin(); it != g_dep_pending.end() && moved < 8;) {
    std::vector<uint8_t> buf;
    const uint64_t name = PackResRef(it->c_str());
    if (g_deps.count(name)) {
      it = g_dep_pending.erase(it);
      continue;
    }
    if (!DepLoads().Take(*it, &buf)) {
      it = DepLoads().Pending(*it) ? it + 1 : g_dep_pending.erase(it);  // still reading / dropped or unreadable
      continue;
    }
    DropOldestDeps(buf.size());
    DepEntry e;
    e.name = name;
    e.used = g_frames;
    e.ok = ParseDep(std::move(buf), &e.file);
    g_dep_bytes += e.file.bytes.size();
    g_deps[name] = std::move(e);
    ++g_deps_preloaded;
    ++moved;
    it = g_dep_pending.erase(it);
  }
}

// The depth texture of a creature draw's frame (R32F, frame px) and the frame's size and centre; 0 when
// there is none.
unsigned DepthTexture(const char* res, int cycle, int frame, int* w, int* h, int* cx, int* cy,
                      std::shared_ptr<const GroundLine>* ground, bool body = false) {
  const DepFile* dep = LoadDep(res, body);
  if (!dep) return 0;
  const int index = dep->FrameIndex(cycle, frame);
  if (index < 0) return 0;
  const uint64_t name = DepKey(res, body);
  for (DepTex& t : g_dep_tex)
    if (t.name == name && t.index == index) {
      t.used = g_frames;
      *w = t.w;
      *h = t.h;
      *cx = dep->frames[size_t(index)].cx;
      *cy = dep->frames[size_t(index)].cy;
      *ground = t.ground;
      return t.tex;
    }
  std::vector<float> heights;
  if (!dep->Heights(index, &heights)) return 0;
  const DepFrame& f = dep->frames[size_t(index)];
  if (!f.w || !f.h) return 0;
  DepTex* slot = nullptr;
  if (g_dep_tex.size() >= 384) {
    slot = &g_dep_tex[0];
    for (DepTex& t : g_dep_tex)
      if (t.used < slot->used) slot = &t;
  } else {
    g_dep_tex.push_back(DepTex());
    slot = &g_dep_tex.back();
    slot->tex = NewTexture(kNearest);
  }
  slot->name = name;
  slot->index = index;
  slot->w = f.w;
  slot->h = f.h;
  slot->used = g_frames;
  auto line = std::make_shared<GroundLine>();
  slot->ground = FindGroundLine(heights, f.w, f.h, f.cy, line.get()) ? line : nullptr;
  *ground = slot->ground;
  auto& gl = g_gl;
  gl.ActiveTexture(kTexture0);
  gl.BindTexture(kTex2D, slot->tex);
  gl.PixelStorei(kUnpackAlign, 4);
  gl.PixelStorei(kUnpackRow, 0);
  gl.TexImage2D(kTex2D, 0, kR32F, f.w, f.h, 0, kRed, kFloat, heights.data());
  *w = f.w;
  *h = f.h;
  *cx = f.cx;
  *cy = f.cy;
  return slot->tex;
}

// The silhouettes of one cycle. False when the depth file has no such cycle or a frame cannot be read.
bool ReadCycle(const DepFile& dep, int cycle, std::vector<PoseFrame>* poses) {
  if (cycle < 0 || size_t(cycle) >= dep.cycle_count.size()) return false;
  poses->assign(dep.cycle_count[size_t(cycle)], PoseFrame());
  for (size_t i = 0; i < poses->size(); ++i) {
    const int index = dep.FrameIndex(cycle, int(i));
    PoseFrame& p = (*poses)[i];
    if (index < 0 || !dep.Heights(index, &p.heights)) return false;
    const DepFrame& f = dep.frames[size_t(index)];
    p.w = f.w, p.h = f.h, p.cx = f.cx, p.cy = f.cy;
  }
  return true;
}

// How many px the feet are off the floor in this frame (0 unless the animation leaps). The first frame of an
// animation reads its side view once.
float LiftAt(const char* res, int cycle, int frame) {
  if (!g_set.shadow_jump || frame < 0 || !CanLeap(res)) return 0.0f;
  const uint64_t name = PackResRef(res);
  auto at = [&](const Leap& l) { return size_t(frame) < l.lift.size() ? l.lift[size_t(frame)] : 0.0f; };
  for (const Leap& l : g_leaps)
    if (l.name == name) return at(l);
  const DepFile* dep = LoadDep(res);
  if (!dep) return 0.0f;
  Leap leap;
  leap.name = name;
  const size_t cycles = dep->cycle_count.size();
  bool same = cycles >= 5;  // a direction each, and the same frames in each
  for (size_t c = 1; same && c < cycles; ++c) same = dep->cycle_count[c] == dep->cycle_count[0];
  std::vector<PoseFrame> side;
  if (same && ReadCycle(*dep, int(cycles / 2), &side)) leap.lift = LeapCurve(side);
  if (std::any_of(leap.lift.begin(), leap.lift.end(), [](float v) { return v > 0; })) {
    std::string row;
    for (float v : leap.lift) row += " " + std::to_string(int(v + 0.5f));
    Log("lighting: leap: %s, px off the floor per frame:%s", res, row.c_str());
  } else {
    leap.lift.clear();
  }
  g_leaps.push_back(std::move(leap));
  return at(g_leaps.back());
}

// How far down the body is in this frame of a death or get-up (0 for every other animation). The first frame of a
// cycle reads the whole cycle's silhouettes once.
float LieAt(const char* res, int cycle, int frame, bool* floats, bool body) {
  *floats = false;
  const FallKind kind = FallOf(res);
  if (!g_set.shadow_fall || kind == FallKind::None || frame < 0) return 0.0f;
  const uint64_t name = DepKey(res, body);
  for (const Fall& f : g_falls)
    if (f.name == name && f.cycle == cycle) {
      *floats = f.floats;
      return size_t(frame) < f.lie.size() ? f.lie[size_t(frame)] : 0.0f;
    }
  const DepFile* dep = LoadDep(res, body);
  if (!dep) return 0.0f;
  const double t0 = plat::NowMs();
  perf::Scope timed("lighting fall curve");
  std::vector<PoseFrame> poses;
  const bool ok = ReadCycle(*dep, cycle, &poses);
  Fall fall;
  fall.name = name;
  fall.cycle = cycle;
  if (ok) fall.lie = LieCurve(poses, kind);
  *floats = fall.floats = ok && FloatsUp(poses, kind);
  const double t1 = plat::NowMs();
  std::string row;
  for (float v : fall.lie) row += " " + std::to_string(int(100.0f * v + 0.5f));
  Log("lighting: fall: %s cycle %d (%s%s), %% down per frame:%s (%.1f ms)", res, cycle,
      kind == FallKind::Die ? "dies" : "gets up", fall.floats ? ", floats" : "", ok ? row.c_str() : " depth file unreadable",
      t1 - t0);
  g_falls.push_back(std::move(fall));
  return size_t(frame) < g_falls.back().lie.size() ? g_falls.back().lie[size_t(frame)] : 0.0f;
}

// The shadow program with this frame's view, coverage and height map (mode 0, cut-out silhouettes).
void SetUpShadowProg(const ViewMap& vm, float vx, float vy, float to_phys, bool has_h) {
  auto& gl = g_gl;
  gl.UseProgram(g_shadow_prog);
  gl.Uniform1i(g_su.mode, 0);
  gl.Uniform2f(g_su.target, float(g_light_w), float(g_light_h));
  gl.Uniform4f(g_su.map, vm.ax, vm.ay, vm.bx, vm.by);
  gl.Uniform2f(g_su.vp_origin, vx, vy);
  gl.Uniform1f(g_su.to_phys, to_phys);
  gl.Uniform1f(g_su.blur, g_set.key_shadow_blur);
  gl.Uniform1f(g_su.texel, float(g_scene.height.texel > 0 ? g_scene.height.texel : 2));
  gl.Uniform1i(g_su.has_height, has_h ? 1 : 0);
  gl.Uniform1i(g_su.cov, 7);
  gl.Uniform1i(g_su.height, 2);
  gl.Uniform1i(g_su.depth, 0);  // DrawCutout binds each caster's own depth frame there
  gl.Uniform1i(g_su.crowd_cov, g_crowd_cov ? 1 : 0);
  gl.ActiveTexture(kTexture0 + 7);
  gl.BindTexture(kTex2D, g_cov_tex);
  gl.ActiveTexture(kTexture0 + 2);
  gl.BindTexture(kTex2D, has_h ? g_height_tex : 0);
  gl.ActiveTexture(kTexture0);
}

// One creature's cut-out standing on its feet (lighting_logic ShadowPoint, shadow_feet): a mesh over its frame,
// fine from the ground line to where the plain cut-out takes over, one row above that. Leaves u_mode at 0.
void DrawCutoutFeet(const Caster& r, const ShadowFrame& f, const ViewMap& vm, float to_phys) {
  auto& gl = g_gl;
  const GroundLine& g = *r.ground;
  const float reach = KeyShadowBlur(r.feet - r.top, g_set.key_shadow_blur) + 1.0f;
  const float pad = std::min(16.0f, reach / std::max(0.1f, std::sqrt(f.lx * f.lx + f.ly * f.ly)));  // sprite px
  constexpr int kRows = 10;  // below the line, 8 steps up to the fade height, the rest
  const int cols = std::max(4, std::min(20, int((r.w + 2 * pad) / 4.0f)));
  struct V {
    float x, y, s, t;
  };
  std::vector<V> v(size_t(cols + 1) * (kRows + 1));
  for (int i = 0; i <= cols; ++i) {
    const float sx = -pad + (r.w + 2 * pad) * float(i) / float(cols);      // screen x in the frame
    const float gy = g.At(r.mirror ? r.w - sx : sx);                       // frame y of the ground there
    const float zg = r.feet - (r.top + gy), u = r.left + sx - r.ax;
    for (int j = 0; j <= kRows; ++j) {
      float fy = j == 0 ? gy + pad : j == kRows ? -pad : gy - g.fade * float(j - 1) / float(kRows - 2);
      fy = std::max(fy, -pad);
      const float z = r.feet - (r.top + fy);
      float px = 0, py = 0;
      ShadowPoint(f, u, z, zg, g.fade, r.stand, &px, &py, r.lie, r.lift);
      V& o = v[size_t(j) * (cols + 1) + i];
      ToPhys(vm, r.ax + px, r.feet + py, &o.x, &o.y);
      o.x /= to_phys, o.y /= to_phys;
      o.s = r.left + sx, o.t = r.top + fy;
    }
  }
  gl.Uniform1i(g_su.mode, 2);
  gl.Begin(kQuads);
  for (int j = 0; j < kRows; ++j)
    for (int i = 0; i < cols; ++i) {
      const size_t a = size_t(j) * (cols + 1) + i, b = a + cols + 1;
      for (size_t k : {a, a + 1, b + 1, b}) {
        gl.TexCoord2f(v[k].s, v[k].t);
        gl.Vertex2f(v[k].x, v[k].y);
      }
    }
  gl.End();
  const float near_floor = (1.0f - r.lie) * std::max(0.0f, 1.0f - r.lift / 16.0f);
  if (r.stand >= 0.5f && near_floor > 0.1f) {  // a patch under each foot on the ground, as dark as the shadow (blend MAX joins them)
    gl.Uniform1i(g_su.mode, 1);
    for (const GroundLine::Foot& foot : g.feet) {
      const float fx = r.left + (r.mirror ? r.w - foot.x : foot.x) + r.lift * f.lx;
      const float fy = r.top + foot.y - 1.0f + r.lift * (1.0f + f.ly);
      gl.Uniform4f(g_su.src, fx, fy, 0, 0);
      gl.Uniform1f(g_su.feet, fy);
      const float rx = foot.rx * near_floor, ry = foot.ry * near_floor;  // gone once it lies or is in the air
      gl.Uniform2f(g_su.dir, rx, ry);
      float x0, y0, x1, y1;
      ToPhys(vm, fx - rx, fy - ry, &x0, &y0);
      ToPhys(vm, fx + rx, fy + ry, &x1, &y1);
      Quad(std::min(x0, x1) / to_phys - 1, std::min(y0, y1) / to_phys - 1, std::max(x0, x1) / to_phys + 1,
           std::max(y0, y1) / to_phys + 1);
    }
  }
  gl.Uniform1i(g_su.mode, 0);
}

// One creature's cut-out shadow (lighting_logic KeyShadowFrame / KeyShadowSource) for frame f: a quad over
// the projection of its frame rect's corners, padded by the soft edge (light-buffer px).
void DrawCutout(const Caster& r, const ShadowFrame& f, const ViewMap& vm, float to_phys) {
  auto& gl = g_gl;
  const float top_h = r.feet - r.top;  // tallest pixel above the feet
  gl.Uniform2f(g_su.dir, f.lx, f.ly);
  gl.Uniform2f(g_su.wid, f.wx, f.wy);
  gl.Uniform4f(g_su.src, r.left, r.top, r.w, r.h);
  gl.Uniform1f(g_su.feet, r.feet);
  gl.Uniform1f(g_su.ax, r.ax);
  gl.Uniform1i(g_su.mirror, r.mirror);
  gl.Uniform1f(g_su.lie, g_set.shadow_feet && r.ground ? r.lie : 0.0f);
  gl.ActiveTexture(kTexture0);
  gl.BindTexture(kTex2D, r.tex);
  if (g_set.shadow_feet && r.ground) return DrawCutoutFeet(r, f, vm, to_phys);
  const float pad = KeyShadowBlur(top_h, g_set.key_shadow_blur) + 1.0f;  // the soft edge reaches past it
  float xa = 1e30f, xb = -1e30f, ya = 1e30f, yb = -1e30f;
  for (int c = 0; c < 4; ++c) {
    float px = 0, py = 0;
    KeyShadowFloor(r.ax, r.feet, f, (c & 1 ? r.left + r.w : r.left) - r.ax, c & 2 ? top_h : 0.0f, &px, &py);
    xa = std::min(xa, px), xb = std::max(xb, px), ya = std::min(ya, py), yb = std::max(yb, py);
  }
  xa -= pad, xb += pad, ya -= pad, yb += pad;
  float x0, y0, x1, y1;
  ToPhys(vm, xa, ya, &x0, &y0);
  ToPhys(vm, xb, yb, &x1, &y1);
  Quad(std::min(x0, x1) / to_phys - 1, std::min(y0, y1) / to_phys - 1, std::max(x0, x1) / to_phys + 1,
       std::max(y0, y1) / to_phys + 1);
}

// The caster silhouette atlas: each of the first kSilMax casters' own mask in its slot (the composite's
// creature_shadows reads it; one caster's frame rect is never its neighbours' pixels).
void BuildSilhouettes() {
  auto& gl = g_gl;
  g_sil_slots = 0;
  if (g_casters.empty() || !g_sil_fbo) return;
  gl.BindFramebuffer(kFramebuffer, g_sil_fbo);
  gl.Viewport(0, 0, kSilCols * kSilSlotW, kSilRows * kSilSlotH);
  gl.ClearColor(0, 0, 0, 0);
  gl.Clear(kColorBit);
  gl.UseProgram(g_sil_prog);
  gl.Uniform2f(g_slu.target, float(kSilCols * kSilSlotW), float(kSilRows * kSilSlotH));
  gl.Uniform1i(g_slu.depth, 0);
  gl.ActiveTexture(kTexture0);
  for (Caster& c : g_casters) {
    if (g_sil_slots >= kSilMax || !c.casts) continue;  // the composite skips the same ones
    c.slot = g_sil_slots++;
    int x = 0, y = 0;
    SilSlotOrigin(c.slot, &x, &y);
    gl.BindTexture(kTex2D, c.tex);
    gl.Uniform4f(g_slu.slot, float(x), float(y), float(kSilSlotW), float(kSilSlotH));
    gl.Uniform2f(g_slu.frame, c.w, c.h);
    gl.Uniform1i(g_slu.mirror, c.mirror);
    Quad(float(x), float(y), float(x + kSilSlotW), float(y + kSilSlotH));
  }
}

// shadow_burning: self-lit creatures (Ignus) cast the shadow of the solid body inside the flames. They are in no
// sprite buffer: casters only. Returns how many.
int AddBurningBodies(const engine::EngineSpriteDraw* d, int n, float ox, float oy) {
  int added = 0;
  for (int i = 0; i < n; ++i) {
    if (!d[i].self_lit || !HasBody(d[i].resref)) continue;
    int w = 0, h = 0, cx = 0, cy = 0;
    std::shared_ptr<const GroundLine> ground;
    const unsigned tex = DepthTexture(d[i].resref, d[i].cycle, d[i].frame, &w, &h, &cx, &cy, &ground, true);
    if (!tex || !ground) continue;
    Caster c{float(d[i].mirror ? d[i].anchor_x - (w - cx) : d[i].anchor_x - cx) + ox, float(d[i].anchor_y - cy) + oy,
             float(w), float(h), float(d[i].anchor_y) + oy, float(d[i].anchor_x) + ox};
    c.tex = tex;
    c.mirror = d[i].mirror ? 1 : 0;
    c.ground = ground;
    bool floats = false;
    c.lie = LieAt(d[i].resref, d[i].cycle, d[i].frame, &floats, true);
    c.burning = true;
    // Ignus hovers in every pose (feet up to 38 px off the floor): the plain cut-out, until he falls. "stands" = on its feet.
    const HandLight* light = FindGlowLight(g_hand, d[i].resref);
    c.stand = light && light->stands ? ground->stand : 0.0f;
    c.layer = d[i].layer != 0;
    g_casters.push_back(c);
    ++added;
  }
  return added;
}

// Builds the sprite buffer (one quad per creature frame drawn this frame) and the key-light shadows.
void SpritePass(const ViewMap& vm, float ox, float oy, float to_phys, int vx, int vy, int vw, int vh, bool has_h) {
  auto& gl = g_gl;
  g_sprites_valid = false;
  g_spr_drawn = g_spr_depth = 0;
  g_spr_lm_sum = 0;
  int n = 0;
  const engine::EngineSpriteDraw* d = engine::SpriteDraws(&n);
  g_spr_seen = 0;
  bool bodies = false;  // a burning creature can cast with no other creature in view
  for (int i = 0; i < n; ++i) {
    g_spr_seen += !d[i].self_lit;
    bodies = bodies || (d[i].self_lit && g_set.shadow_burning);
  }
  g_shadow_drawn = false;
  g_contact_drawn = 0;
  g_key_drawn = 0;
  g_body_casts = 0;
  g_airy = 0;
  g_casters.clear();
  gl.BindFramebuffer(kFramebuffer, g_info_fbo);
  gl.Viewport(0, 0, vw, vh);
  gl.ClearColor(0, -1, 0, 0);
  gl.Clear(kColorBit);
  gl.BindFramebuffer(kFramebuffer, g_shadow_fbo);
  gl.Viewport(0, 0, g_light_w, g_light_h);
  gl.ClearColor(0, 0, 0, 0);
  gl.Clear(kColorBit);
  if (!g_set.sprite_lighting || n == 0 || (!g_cov_used && !bodies)) return;
  const uint64_t area = engine::WorldPassArea();
  gl.BindFramebuffer(kFramebuffer, g_info_fbo);
  gl.Viewport(0, 0, vw, vh);
  gl.UseProgram(g_info_prog);
  gl.Uniform2f(g_iu.target, float(vw), float(vh));
  gl.Uniform4f(g_iu.map, vm.ax, vm.ay, vm.bx, vm.by);
  gl.Uniform1f(g_iu.strength, g_set.sprite_normal_strength);
  gl.Uniform1i(g_iu.depth, 0);
  using Drawn = Caster;
  std::vector<Drawn>& drawn = g_casters;
  std::vector<char> in_buffer(size_t(n), 0);  // this draw is in the sprite buffer: it can cast a key shadow
  // One quad per creature frame into the sprite info buffer. `self` marks a self-lit creature (Ignus):
  // he casts no light of his own from the buffer (AddBurningBodies does), but his frame is here in draw
  // order so the composite can tell his pixels a creature drawn in front covers (CoverGate).
  auto infoQuad = [&](const Drawn& r, float lm, int hd, float self) {
    gl.UseProgram(g_info_prog);
    gl.ActiveTexture(kTexture0);
    gl.BindTexture(kTex2D, r.tex);
    gl.Uniform4f(g_iu.rect, r.left, r.top, r.w, r.h);
    gl.Uniform1f(g_iu.feet, r.feet);
    gl.Uniform1i(g_iu.mirror, r.mirror);
    gl.Uniform1f(g_iu.lm, lm);
    gl.Uniform1i(g_iu.hd, hd);
    gl.Uniform1f(g_iu.self, self);
    gl.Uniform1f(g_iu.ao, AoUnder(g_scene.ao, g_scene.height, r.ax, r.feet));
    const float pad = hd ? 2.0f : 0.0f;
    float x0, y0, x1, y1;
    ToPhys(vm, r.left - pad, r.top - pad, &x0, &y0);
    ToPhys(vm, r.left + r.w + pad, r.top + r.h + pad, &x1, &y1);
    Quad(std::min(x0, x1) - 1, std::min(y0, y1) - 1, std::max(x0, x1) + 1, std::max(y0, y1) + 1);
  };
  int self_occluded = 0;
  for (int i = 0; i < n; ++i) {
    const bool self = d[i].self_lit != 0;
    int tw = 0, th = 0, tcx = 0, tcy = 0;
    std::shared_ptr<const GroundLine> ground;
    const unsigned tex = DepthTexture(d[i].resref, d[i].cycle, d[i].frame, &tw, &th, &tcx, &tcy, &ground);
    if (!tex) continue;
    if (!self) in_buffer[size_t(i)] = 1;
    // frame rect from the depth file (FxCellRect with the BAM frame's own size and centre)
    const float left = float(d[i].mirror ? d[i].anchor_x - (tw - tcx) : d[i].anchor_x - tcx);
    const float top = float(d[i].anchor_y - tcy);
    if (!self) ++g_spr_depth;
    float lm = engine::AreaTintLuma(area, int(float(d[i].anchor_x) + ox), int(float(d[i].anchor_y) + oy));
    if (lm < 0) lm = 1.0f;
    if (!self) g_spr_lm_sum += lm;
    Drawn r{left + ox, top + oy, float(tw), float(th), float(d[i].anchor_y) + oy, float(d[i].anchor_x) + ox};
    r.tex = tex;
    r.mirror = d[i].mirror ? 1 : 0;
    r.ground = ground;
    if (self) {  // the flag, and who is in front of him: AddBurningBodies casts his shadow, not this buffer
      infoQuad(r, 0.0f, d[i].hd ? 1 : 0, 1.0f);
      for (int j = i + 1; j < n; ++j) {
        const auto& o = d[j];
        if (o.x < left + tw && o.x + o.w > left && o.y < top + th && o.y + o.h > top) ++self_occluded;
      }
      continue;
    }
    const bool airy = Shadowless(g_shadowless, d[i].resref);
    g_airy += airy;
    r.casts = !airy && !NoShadowAt(r.ax, r.feet);
    bool floats = false;
    r.lie = LieAt(d[i].resref, d[i].cycle, d[i].frame, &floats, false);
    r.stand = r.ground && !floats ? r.ground->stand : 0.0f;
    r.lift = LiftAt(d[i].resref, d[i].cycle, d[i].frame);
    r.layer = d[i].layer != 0;
    infoQuad(r, lm, d[i].hd ? 1 : 0, 0.0f);
    drawn.push_back(r);
    ++g_spr_drawn;
  }
  g_self_occluded = self_occluded;
  if (self_occluded) {
    static int logged_at = -1000;
    if (g_frames - logged_at > 120) {
      logged_at = g_frames;
      Log("lighting: self-lit creature: %d creature draw(s) in front this frame: the composite gates his "
          "emissive cover off where they are",
          self_occluded);
    }
  }
  g_sprites_valid = g_spr_drawn > 0;
  if (g_set.shadow_burning) g_body_casts = AddBurningBodies(d, n, ox, oy);
  if (g_sprites_valid) ++g_spr_frames;
  // bodies first: the silhouette atlas and the composite take the first 32 casters
  std::stable_partition(g_casters.begin(), g_casters.end(), [](const Caster& c) { return !c.layer; });
  BuildSilhouettes();
  const bool key = !g_casters.empty() && g_set.key_shadows && g_scene.has_key && g_set.key_shadow_strength > 0;
  const bool contact = g_set.contact_shadows && g_set.contact_shadow_strength > 0 && g_set.contact_shadow_size > 0;
  if (!key && !contact) return;
  const ShadowFrame sf = KeyShadowFrame(g_scene.key_dir[0], g_scene.key_dir[1], g_set.key_shadow_length);
  gl.BindFramebuffer(kFramebuffer, g_shadow_fbo);
  gl.Viewport(0, 0, g_light_w, g_light_h);
  SetUpShadowProg(vm, float(vx), float(vy), to_phys, has_h);
  gl.Uniform1f(g_su.k, KeyShadowK(g_set.key_shadow_strength, g_scene.key_strength));
  gl.Enable(kBlend);
  gl.BlendEquationSeparate(0x8008 /*MAX*/, 0x8008);
  gl.BlendFuncSeparate(kOne, kOne, kOne, kOne);
  // Contact shadows: a soft ellipse at the feet of every creature that casts no key shadow (no key line
  // here, or no depth file), so it stands on the floor without the BAM blob (bam_shadows=0). A creature
  // with a key shadow gets none: the blob next to the cast shadow read as a dark splotch.
  if (contact) {
    const float rx = g_set.contact_shadow_size, ry = g_set.contact_shadow_size * g_set.contact_shadow_flat;
    gl.Uniform1i(g_su.mode, 1);
    gl.Uniform1f(g_su.k, g_set.contact_shadow_strength);
    gl.Uniform2f(g_su.dir, rx, ry);
    for (int i = 0; i < n; ++i) {
      const float fx = float(d[i].anchor_x) + ox, fy = float(d[i].anchor_y) + oy;
      if (d[i].self_lit || d[i].layer || NoShadowAt(fx, fy)) continue;  // a burning creature is the light
      if (Shadowless(g_shadowless, d[i].resref)) continue;              // nor does air
      if (key && in_buffer[size_t(i)]) continue;
      gl.Uniform4f(g_su.src, fx, fy, 0, 0);
      gl.Uniform1f(g_su.feet, fy);
      float x0, y0, x1, y1;
      ToPhys(vm, fx - rx, fy - ry, &x0, &y0);
      ToPhys(vm, fx + rx, fy + ry, &x1, &y1);
      Quad(std::min(x0, x1) / to_phys - 1, std::min(y0, y1) / to_phys - 1, std::max(x0, x1) / to_phys + 1,
           std::max(y0, y1) / to_phys + 1);
      ++g_contact_drawn;
    }
    g_shadow_drawn = g_contact_drawn > 0;
    gl.Uniform1i(g_su.mode, 0);
    gl.Uniform1f(g_su.k, KeyShadowK(g_set.key_shadow_strength, g_scene.key_strength));
    gl.Uniform2f(g_su.dir, sf.lx, sf.ly);
  }
  if (key) g_shadow_drawn = g_shadow_drawn || !drawn.empty();
  for (size_t i = 0; key && i < drawn.size(); ++i) {
    const Drawn& r = drawn[i];
    if (!r.casts) continue;
    DrawCutout(r, sf, vm, to_phys);
    ++g_key_drawn;
  }
  gl.BlendEquationSeparate(kFuncAdd, kFuncAdd);
  gl.Disable(kBlend);
}

// Creature shadows of one point light (lighting_logic PointShadowFrame) into g_lshadow_fbo: the light pass
// multiplies that light's floor contribution by 1 - the mask. False (nothing drawn, mask not to be used)
// when no creature stands in its reach. Leaves the shadow program bound and the light buffer unbound.
bool PointLightShadows(const BakedLight& l, const ViewMap& vm, float to_phys, bool has_h) {
  // A burning creature's light (unblocked: Ignus) is not blocked by his own flames, but the creatures
  // round him still throw shadows away from him.
  if (g_casters.empty()) return false;
  auto& gl = g_gl;
  bool any = false;
  for (const Caster& c : g_casters) {
    if (!c.casts) continue;
    const bool own = l.owned && std::fabs(c.feet - l.y) < 8.0f && std::fabs(c.ax - l.x) < 40.0f;
    // Ignus' own glow would fill his key shadow completely: his body takes a share of it along that same shadow.
    const bool dent = own && c.burning && l.unblocked && g_set.key_shadows && g_scene.has_key && g_set.shadow_burning_strength > 0;
    if (own && !dent) continue;
    ShadowFrame f;
    if (dent) f = KeyShadowFrame(g_scene.key_dir[0], g_scene.key_dir[1], g_set.key_shadow_length);
    else if (!PointShadowFrame(l.x, l.y, l.z, l.radius, c.ax, c.feet, c.feet - c.top, &f)) continue;
    if (!any) {
      gl.BindFramebuffer(kFramebuffer, g_lshadow_fbo);
      gl.Viewport(0, 0, g_light_w, g_light_h);
      gl.ClearColor(0, 0, 0, 0);
      gl.Clear(kColorBit);
      SetUpShadowProg(vm, float(g_last_vx), float(g_last_vy), to_phys, has_h);
      gl.Uniform1f(g_su.k, 1.0f);  // the light shader scales it by sprite_shadow_strength
      gl.Enable(kBlend);
      gl.BlendEquationSeparate(0x8008 /*MAX*/, 0x8008);
      gl.BlendFuncSeparate(kOne, kOne, kOne, kOne);
      any = true;
      ++g_lshadow_lights;
    }
    if (dent) gl.Uniform1f(g_su.k, g_set.shadow_burning_strength);
    DrawCutout(c, f, vm, to_phys);
    if (dent) gl.Uniform1f(g_su.k, 1.0f);
    else ++g_lshadow_casts;
  }
  if (any) gl.BlendEquationSeparate(kFuncAdd, kFuncAdd);
  return any;
}

// Probe: how many places where a creature's feet touch the floor have its key shadow within 1.5 area px
// (sh = the floor shadow buffer, RGBA rows from the bottom). Hovering and burning creatures are left out.
int g_feet_seen = -1, g_feet_shadowed = -1;
void FeetCheck(const std::vector<uint8_t>& sh, const ViewMap& vm, float to_phys) {
  g_feet_seen = g_feet_shadowed = 0;
  for (const Caster& c : g_casters) {
    if (!c.casts || !c.ground || c.stand < 1.0f || c.lie > 0.0f || c.lift > 0.0f || NoShadowAt(c.ax, c.feet)) continue;
    const int w = int(c.ground->y.size());
    int seen = 0, hit = 0, wall = 0;
    for (int x = 0; x < w; ++x) {
      if (!c.ground->touch[size_t(x)]) continue;
      const float ax = c.left + (c.mirror ? float(w - x) - 0.5f : float(x) + 0.5f);
      const float ay = c.top + c.ground->y[size_t(x)];
      int best = -1;
      for (int oy = -1; oy <= 1; ++oy)
        for (int ox = -1; ox <= 1; ++ox) {
          float px = 0, py = 0;
          ToPhys(vm, ax + 1.5f * float(ox), ay + 1.5f * float(oy), &px, &py);
          const int bx = int(std::floor(px / to_phys)), by = int(std::floor(py / to_phys));
          if (bx < 0 || by < 0 || bx >= g_light_w || by >= g_light_h) continue;
          best = std::max(best, int(sh[(size_t(by) * g_light_w + bx) * 4]));
        }
      if (best < 0) continue;  // out of view
      if (!g_scene.height.empty() && HeightAt(g_scene.height, ax, ay) > 6.0f) {
        ++wall;  // the shader pastes no shadow where the height map rises (wallAt): not counted
        continue;
      }
      ++seen;
      hit += best > 20;
    }
    g_feet_seen += seen;
    g_feet_shadowed += hit;
    if (hit < seen || wall)
      Log("lighting: feet: creature at %.0f,%.0f (frame %.0fx%.0f): shadow at %d of %d foot points, %d more on raised "
          "ground (none drawn there)", c.ax, c.feet, c.w, c.h, hit, seen, wall);
  }
}

// Probe: pixels of the sprite buffer with a sprite (G >= 0), of the coverage buffer (alpha > 0.5), and both.
void SpriteCheck(int vx, int vy, int vw, int vh, const ViewMap& vm, float to_phys) {
  auto& gl = g_gl;
  std::vector<float> info(size_t(vw) * vh * 4);
  gl.BindFramebuffer(0x8CA8 /*read*/, g_info_fbo);
  gl.PixelStorei(kPackAlign, 4);
  gl.ReadPixels(0, 0, vw, vh, kRgba, kFloat, info.data());
  std::vector<uint8_t> cov(size_t(g_cov_w) * g_cov_h * 4);
  gl.BindFramebuffer(0x8CA8 /*read*/, g_cov_fbo);
  gl.PixelStorei(kPackAlign, 1);
  gl.ReadPixels(0, 0, g_cov_w, g_cov_h, kRgba, kUByte, cov.data());
  long long ni = 0, nc = 0, nb = 0;
  for (int y = 0; y < vh; ++y)
    for (int x = 0; x < vw; ++x) {
      // a self-lit creature's flagged pixels are in the buffer (for the cover gate) but take the floor's
      // lighting path: not "sprite buffer" pixels for this probe
      const float g = info[(size_t(y) * vw + x) * 4 + 1];
      const bool i = g >= 0.0f && !SpriteGSelfLit(g);
      const int cx = x + vx, cy = y + vy;
      const bool c = cx < g_cov_w && cy < g_cov_h && cov[(size_t(cy) * g_cov_w + cx) * 4 + 3] > 127;
      ni += i;
      nc += c;
      nb += i && c;
    }
  g_spr_info_px = ni;
  g_spr_cov_px = nc;
  g_spr_both_px = nb;
  g_spr_check_req = false;
  // the floor shadows (key cut-outs + contact) this frame: darkness summed over the light buffer
  std::vector<uint8_t> sh(size_t(g_light_w) * g_light_h * 4);
  gl.BindFramebuffer(0x8CA8 /*read*/, g_shadow_fbo);
  gl.ReadPixels(0, 0, g_light_w, g_light_h, kRgba, kUByte, sh.data());
  double sum = 0;
  for (size_t i = 0; i < sh.size(); i += 4) sum += sh[i] / 255.0;
  g_shadow_sum = g_shadow_drawn ? sum : 0;
  FeetCheck(sh, vm, to_phys);
  Log("lighting: sprite check: %lld px in the sprite buffer, %lld covered, %lld both (%d creatures); floor shadow "
      "sum %.0f (%d key cut-outs, %d silhouettes in the atlas, %s), shadow at %d of %d foot points", ni, nc, nb, g_spr_drawn, g_shadow_sum,
      g_key_drawn, g_sil_slots, g_crowd_cov ? "shared coverage (A/B)" : "own silhouettes", g_feet_shadowed,
      g_feet_seen);
}

// Which walls each light of the frame is behind, and their mask. Before LightPass: it changes the framebuffer.
engine::WallMask g_wall;
engine::WallMask g_air_wall;  // the walls in front of the ground fog
struct WallLit {
  uint32_t bits = 0;
  float w[32] = {};
};
std::vector<WallLit> g_wall_lit;  // per effect light
int g_wall_blocked = 0;           // probe: lights a wall blocks this frame, and the strongest share
float g_wall_most = 0;
void WallLightPass(const engine::GlState& saved, uint64_t area, const ViewMap& vm, int vw, int vh,
                   const std::vector<BakedLight>& fx) {
  g_wall_lit.assign(fx.size(), WallLit{});
  g_wall_blocked = 0;
  g_wall_most = 0;
  if (!g_set.wall_block || std::none_of(fx.begin(), fx.end(), [](const BakedLight& l) { return l.grounded; })) return;
  if (!g_wall.Begin(area, vm, vw, vh)) return;
  for (size_t i = 0; i < fx.size(); ++i) {
    const BakedLight& l = fx[i];
    if (!l.grounded) continue;
    WallLit& s = g_wall_lit[i];
    s.bits = g_wall.LightBits(l.feet_x, l.feet_y, l.x - l.radius, l.y - l.z - l.radius, l.x + l.radius,
                              l.y - l.z + l.radius, s.w);
    if (s.bits) ++g_wall_blocked;
    for (float k : s.w) g_wall_most = std::max(g_wall_most, k);
  }
  if (g_wall_blocked) {
    g_gl.Viewport(saved.viewport[0], saved.viewport[1], saved.viewport[2], saved.viewport[3]);  // SpritePass left its own
    g_wall.Render(saved, vm);
  }
  static int logged = -1;
  if (g_wall_blocked != logged)
    Log("lighting: walls: %d creature light(s) behind a wall, kept off its front", g_wall_blocked);
  logged = g_wall_blocked;
}

void LightPass(const ViewMap& vm, float to_phys, const std::vector<BakedLight>& fx) {
  auto& gl = g_gl;
  gl.BindFramebuffer(kFramebuffer, g_light_fbo);
  gl.Viewport(0, 0, g_light_w, g_light_h);
  const bool dbg = g_mode == DebugMode::Falloff;
  if (dbg) gl.ClearColor(0, 0, 0, 1);
  else gl.ClearColor(g_amb.r, g_amb.g, g_amb.b, 1);
  gl.Clear(kColorBit);
  g_drawn = 0;
  g_volume_lights.clear();
  const bool baked = g_set.baked_lights && !g_scene.lights.empty();
  const bool with_fx = !fx.empty() && !g_cmp_req;  // the GPU/CPU compare covers baked lights only
  if (!baked && !with_fx) return;

  const bool has_h = g_set.height_map && g_height_tex && !g_scene.height.empty();
  const bool sprites = g_sprites_valid && !g_cmp_req;  // the GPU/CPU compare covers the floor model only
  const bool spr_occl = sprites && g_set.sprite_occlusion;
  const bool has_n = g_set.area_normals && g_normal_tex && !g_scene.normal.empty();
  gl.UseProgram(g_light_prog);
  gl.Uniform2f(g_lu.target, float(g_light_w), float(g_light_h));
  gl.Uniform1i(g_lu.scene, 0);
  gl.Uniform1i(g_lu.height, 2);
  gl.Uniform1i(g_lu.normal, 3);
  gl.Uniform4f(g_lu.map, vm.ax, vm.ay, vm.bx, vm.by);
  gl.Uniform1f(g_lu.to_phys, to_phys);
  gl.Uniform1i(g_lu.has_height, has_h ? 1 : 0);
  gl.Uniform1i(g_lu.has_normals, has_n ? 1 : 0);
  gl.Uniform1i(g_lu.occl_steps, (has_h && g_set.occlusion) || spr_occl ? g_set.occlusion_steps : 0);
  gl.Uniform1i(g_lu.sprites, sprites ? 1 : 0);
  gl.Uniform1i(g_lu.sprite_occl, spr_occl ? 1 : 0);
  gl.Uniform1f(g_lu.sprite_gain, g_set.sprite_light_gain);
  gl.Uniform1f(g_lu.sprite_shadow, g_set.sprite_shadow_strength);
  gl.Uniform1i(g_lu.info, 6);
  gl.Uniform1i(g_lu.cov, 7);
  gl.Uniform2f(g_lu.vp_origin, float(g_last_vx), float(g_last_vy));
  gl.Uniform1f(g_lu.occl_bias, 2.0f);
  gl.Uniform1f(g_lu.occl_thick, 48.0f);
  gl.Uniform1f(g_lu.texel, float(g_scene.height.texel > 0 ? g_scene.height.texel : 2));
  gl.Uniform1f(g_lu.bump, 6.0f);
  gl.Uniform1f(g_lu.normal_strength, g_set.normal_strength);
  gl.Uniform1i(g_lu.debug, dbg ? 1 : 0);
  gl.ActiveTexture(kTexture0 + 0);
  gl.BindTexture(kTex2D, g_scene_tex);
  gl.ActiveTexture(kTexture0 + 2);
  gl.BindTexture(kTex2D, has_h ? g_height_tex : 0);
  gl.ActiveTexture(kTexture0 + 3);
  gl.BindTexture(kTex2D, has_n ? g_normal_tex : 0);
  gl.ActiveTexture(kTexture0 + 6);
  gl.BindTexture(kTex2D, g_info_tex);
  gl.ActiveTexture(kTexture0 + 7);
  gl.BindTexture(kTex2D, g_cov_tex);
  gl.ActiveTexture(kTexture0);
  gl.Enable(kBlend);
  gl.BlendEquationSeparate(kFuncAdd, kFuncAdd);
  gl.BlendFuncSeparate(kOne, kOne, kOne, kOne);

  const float amb_luma = Luma(g_amb);
  const float ng = g_night_gain;  // lights matter more at night (DayNight night_light)
  const double t = double(plat::TickMs());
  // Creatures' cut-out shadows from this light (point_shadows): drawn into the light-shadow mask, then the
  // light's floor contribution is multiplied by 1 - mask (its sprite-occlusion march then skips creatures).
  const bool point_sh = spr_occl && g_set.point_shadows && !dbg;
  g_lshadow_lights = g_lshadow_casts = 0;
  gl.Uniform1i(g_lu.lshadow, 4);
  gl.Uniform1i(g_lu.use_ls, 0);
  const unsigned wall_tex = g_wall_blocked ? engine::WallMask::Texture() : 0;
  gl.Uniform1i(g_lu.walls, 5);
  gl.Uniform1i(g_lu.wall_on, 0);
  auto light_shadows = [&](const BakedLight& l) {
    if (!point_sh) return;
    const bool on = PointLightShadows(l, vm, to_phys, has_h);
    if (on) {
      gl.BindFramebuffer(kFramebuffer, g_light_fbo);
      gl.Viewport(0, 0, g_light_w, g_light_h);
      gl.UseProgram(g_light_prog);
      gl.Enable(kBlend);
      gl.BlendEquationSeparate(kFuncAdd, kFuncAdd);
      gl.BlendFuncSeparate(kOne, kOne, kOne, kOne);
      gl.ActiveTexture(kTexture0 + 4);
      gl.BindTexture(kTex2D, g_lshadow_tex);
      gl.ActiveTexture(kTexture0);
    }
    gl.Uniform1i(g_lu.use_ls, on ? 1 : 0);
  };
  for (size_t i = 0; baked && i < g_scene.lights.size() && g_drawn < g_set.budget; ++i) {
    const BakedLight& l = g_scene.lights[i];
    const float lamp = NightLamp(l, g_night);
    if (l.strength <= 0 || lamp <= 0) continue;  // an area animation the engine does not draw now, a night lamp by day
    Rect r;
    if (!FootprintInBuffer(vm, l, to_phys, g_light_w, g_light_h, &r)) continue;
    light_shadows(l);
    const float k = LightScale(l, g_set.light_gain, Flicker(l.kind, i, t), amb_luma) * ng * lamp;
    gl.Uniform4f(g_lu.light_pos, l.x, l.y, l.z, l.radius);
    gl.Uniform3f(g_lu.owner, 0, 0, 0);
    gl.Uniform3f(g_lu.light_color, l.r * k, l.g * k, l.b * k);
    Quad(r.x0, r.y0, r.x1, r.y1);
    g_volume_lights.push_back({l, {l.r * k, l.g * k, l.b * k}});
    ++g_drawn;
  }
  // Effect lights: colour already scaled (FxLight, fx_light_gain). Same model, occlusion included.
  for (size_t i = 0; with_fx && i < fx.size(); ++i) {
    const BakedLight& l = fx[i];
    Rect r;
    if (!FootprintInBuffer(vm, l, to_phys, g_light_w, g_light_h, &r)) continue;
    light_shadows(l);
    gl.Uniform4f(g_lu.light_pos, l.x, l.y, l.z, l.radius);
    gl.Uniform3f(g_lu.owner, l.x, l.y, l.unblocked ? 2.0f : l.owned ? 1.0f : 0.0f);
    gl.Uniform3f(g_lu.light_color, l.r * ng, l.g * ng, l.b * ng);
    const bool walled = wall_tex && i < g_wall_lit.size() && g_wall_lit[i].bits;
    gl.Uniform1i(g_lu.wall_on, walled ? 1 : 0);
    g_volume_lights.push_back({l, {l.r * ng, l.g * ng, l.b * ng}});
    if (walled) {
      g_volume_lights.back().wall_bits = g_wall_lit[i].bits;
      std::copy(std::begin(g_wall_lit[i].w), std::end(g_wall_lit[i].w), g_volume_lights.back().wall);
    }
    if (walled) {
      const float* w = g_wall_lit[i].w;
      for (int k = 0; k < 8; ++k) gl.Uniform4f(g_lu.wall_w[k], w[k * 4], w[k * 4 + 1], w[k * 4 + 2], w[k * 4 + 3]);
      gl.ActiveTexture(kTexture0 + 5);  // light_shadows may have used the unit
      gl.BindTexture(kTex2D, wall_tex);
      gl.ActiveTexture(kTexture0);
    }
    Quad(r.x0, r.y0, r.x1, r.y1);
  }
  gl.Disable(kBlend);
  if (g_cmp_req && dbg) Compare(vm, to_phys, has_h);
}

// The area lightmap (LM: what the engine tints creatures with) as a texture, one texel per LM cell (16x12
// area px, CGameArea::GetTintColor's grid), and its mean luma: at night its bright pools light the floor.
void BuildLightmap(uint64_t area) {
  perf::Scope timed("lighting lightmap build");
  g_lm_area = area;
  g_lm_ok = false;
  int aw = g_scene.size_w, ah = g_scene.size_h;
  if ((aw <= 0 || ah <= 0) && !g_scene.height.empty()) {
    aw = g_scene.height.w * g_scene.height.texel;
    ah = g_scene.height.h * g_scene.height.texel;
  }
  if (aw <= 0 || ah <= 0) engine::AreaSizePx(area, &aw, &ah);  // an area we have no maps for (another mod's)
  if (aw <= 0 || ah <= 0 || aw > 32768 || ah > 32768) return;
  const int w = (aw + 15) / 16, h = (ah + 11) / 12;
  std::vector<uint8_t> px(size_t(w) * h * 4);
  double sum = 0;
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const uint32_t c = engine::AreaTintColor(area, x * 16 + 8, y * 12 + 6);
      if (c == 0xFFFFFFFFu) return;
      uint8_t* p = &px[(size_t(y) * w + x) * 4];
      p[0] = uint8_t(c & 0xFF);
      p[1] = uint8_t((c >> 8) & 0xFF);
      p[2] = uint8_t((c >> 16) & 0xFF);
      p[3] = 255;
      sum += Luma(TintRgb(c));
    }
  g_lm_mean = float(sum / (double(w) * h));
  g_lm_w = w;
  g_lm_h = h;
  auto& gl = g_gl;
  if (!g_lm_tex) g_lm_tex = NewTexture(kLinear);
  gl.ActiveTexture(kTexture0);
  gl.BindTexture(kTex2D, g_lm_tex);
  gl.PixelStorei(kUnpackAlign, 1);
  gl.TexImage2D(kTex2D, 0, kRgba8, w, h, 0, kRgba, kUByte, px.data());
  g_lm_ok = true;
  ++g_lm_builds;
  Log("lighting: %s: lightmap %dx%d cells, mean luma %.3f", g_wed.c_str(), w, h, g_lm_mean);
}

// Day / night of this frame: the engine's time-of-day tint (undone in the composite), our ambient for the
// time of day, the night light gain. Areas without the cycle (or [lighting] day_night=0) stay as by day.
void DayNightFrame(uint64_t area) {
  engine::GlobalLight g;
  const bool have = engine::AreaGlobalLight(area, &g);
  g_engine_tint = have ? TintRgb(g.applied) : Rgb{1, 1, 1};
  g_has_day = have && g.day_night;
  g_air_hour = have && !g_set.day_night ? g_engine_tint : Rgb{1, 1, 1};
  g_night = (have && g_set.day_night) ? Nightness(g.tod, g_set.dn.night_luma) : 0.0f;
  if (!g_set.day_night) g_engine_tint = {1, 1, 1};
  g_amb = TimeOfDayAmbient(g_ambient, g_night, g_set.dn);
  g_night_gain = NightLightGain(g_night, g_set.dn);
  if (g_lm_area != area && g_set.day_night && g_set.dn.lightmap > 0) BuildLightmap(area);
  static float logged = -1;
  if (std::fabs(g_night - logged) > 0.05f) {
    logged = g_night;
    Log("lighting: time of day: tod %06X applied %06X night %.2f ambient %.3f %.3f %.3f light x%.2f", g.tod, g.applied,
        g_night, g_amb.r, g_amb.g, g_amb.b, g_night_gain);
  }
}

void ReadBack(int x, int y, int w, int h, std::vector<uint8_t>* out) {
  out->resize(size_t(w) * h * 4);
  g_gl.PixelStorei(kPackAlign, 1);
  g_gl.ReadPixels(x, y, w, h, kRgba, kUByte, out->data());
}

// Probe: mean luma (0..255) of the composited creature pixels (sprite buffer and coverage), read back from
// the engine's target right after our composite.
void SpriteMean(int draw_fbo, int vx, int vy, int vw, int vh) {
  auto& gl = g_gl;
  std::vector<float> info(size_t(vw) * vh * 4);
  gl.BindFramebuffer(0x8CA8 /*read*/, g_info_fbo);
  gl.PixelStorei(kPackAlign, 4);
  gl.ReadPixels(0, 0, vw, vh, kRgba, kFloat, info.data());
  std::vector<uint8_t> cov(size_t(g_cov_w) * g_cov_h * 4), px;
  gl.BindFramebuffer(0x8CA8 /*read*/, g_cov_fbo);
  gl.PixelStorei(kPackAlign, 1);
  gl.ReadPixels(0, 0, g_cov_w, g_cov_h, kRgba, kUByte, cov.data());
  gl.BindFramebuffer(0x8CA8 /*read*/, unsigned(draw_fbo));
  ReadBack(vx, vy, vw, vh, &px);
  double sum = 0;
  long long n = 0;
  for (int y = 0; y < vh; ++y)
    for (int x = 0; x < vw; ++x) {
      const size_t i = size_t(y) * vw + x;
      const int cx = x + vx, cy = y + vy;
      if (info[i * 4 + 1] < 0.0f || cx >= g_cov_w || cy >= g_cov_h || cov[(size_t(cy) * g_cov_w + cx) * 4 + 3] <= 127)
        continue;
      sum += 0.299 * px[i * 4] + 0.587 * px[i * 4 + 1] + 0.114 * px[i * 4 + 2];
      ++n;
    }
  g_sprmean = n ? sum / double(n) : -1;
  g_sprmean_px = n;
  g_sprmean_req = false;
  Log("lighting: creature pixels %lld, mean luma %.2f (sprite_ao %.2f)", n, g_sprmean, g_set.sprite_ao);
}

// The light in the air (kAirFs): the light buffer and the scene at an eighth of the view, creatures left out, blurred.
void AirLightPass(const ViewMap& vm, int vx, int vy, int vw, int vh) {
  auto& gl = g_gl;
  gl.UseProgram(g_air_prog);
  gl.Disable(kBlend);
  gl.ColorMask(1, 1, 1, 1);  // the light pass may leave alpha off; it holds our weights
  gl.Viewport(0, 0, g_air_w, g_air_h);
  gl.Uniform2f(g_au.target, float(g_air_w), float(g_air_h));
  gl.Uniform1i(g_au.a, 0);
  gl.Uniform1i(g_au.b, 1);
  gl.Uniform1i(g_au.info, 6);
  gl.Uniform1i(g_au.cov, 7);
  gl.Uniform1i(g_au.cov_valid, g_cov_used ? 1 : 0);
  gl.Uniform1i(g_au.sprites, g_sprites_valid ? 1 : 0);
  gl.Uniform2f(g_au.vp_origin, float(vx), float(vy));
  gl.Uniform2f(g_au.vp_size, float(vw), float(vh));
  gl.Uniform3f(g_au.engine_tint, g_engine_tint.r, g_engine_tint.g, g_engine_tint.b);
  gl.ActiveTexture(kTexture0 + 7);
  gl.BindTexture(kTex2D, g_cov_tex);
  gl.ActiveTexture(kTexture0 + 6);
  gl.BindTexture(kTex2D, g_info_tex);
  gl.ActiveTexture(kTexture0);
  auto draw = [&](int mode, unsigned from, int to) {
    gl.BindFramebuffer(kFramebuffer, g_air_fbo[to]);
    gl.BindTexture(kTex2D, from);
    gl.Uniform1i(g_au.mode, mode);
    Quad(0, 0, float(g_air_w), float(g_air_h));
  };
  auto blur = [&](int at, int by, float area_px) {
    gl.Uniform1f(g_au.sigma, std::max(1.0f, std::min(12.0f, area_px / std::fabs(vm.ax) / 8.0f)));
    gl.Uniform2f(g_au.dir, 1, 0);
    draw(2, g_air_tex[at], by);
    gl.Uniform2f(g_au.dir, 0, 1);
    draw(2, g_air_tex[by], at);
  };
  draw(0, g_light_tex, 0);
  blur(0, 2, 16);
  draw(1, g_scene_tex, 1);
  blur(1, 2, 8);
  gl.ActiveTexture(kTexture0 + 1);
  gl.BindTexture(kTex2D, g_air_tex[1]);
  gl.ActiveTexture(kTexture0);
  draw(3, g_air_tex[0], 2);
}

// Probe: the shares drawn by debug mode 12, read back.
void AirMeasure(int draw_fbo, int vx, int vy, int vw, int vh) {
  std::vector<uint8_t> px;
  g_gl.BindFramebuffer(0x8CA8 /*read*/, unsigned(draw_fbo));
  ReadBack(vx, vy, vw, vh, &px);
  double fog = 0, haze = 0, body = 0;
  long long n = 0, fogged = 0, bodies = 0;
  for (size_t i = 0; i + 3 < px.size(); i += 4) {
    ++n;
    fog += px[i];
    haze += px[i + 1];
    if (px[i] > 12) ++fogged;
    if (px[i + 2] > 127) {
      body += px[i];
      ++bodies;
    }
  }
  if (!n) return;
  g_air_fog = fog / n / 255.0;
  g_air_haze = haze / n / 255.0;
  g_air_share = double(fogged) / n;
  g_air_body = bodies ? body / bodies / 255.0 : 0.0;
  // Air is soft: a hard step in it is a ghost of a body in the light, or the blocks of the height map.
  long long steps[2][256] = {}, pairs = 0;
  for (int y = 0; y < vh; ++y)
    for (int x = 0; x + 2 < vw; ++x) {
      const uint8_t* a = &px[(size_t(y) * vw + x) * 4];
      if (a[2] > 127 || a[6] > 127 || a[10] > 127) continue;  // a creature
      ++steps[0][std::abs(a[2] - a[10])];
      ++steps[1][std::abs(a[0] - a[8])];
      ++pairs;
    }
  auto sharpest = [&](const long long* h) {
    long long over = 0;
    int i = 255;
    while (i > 0 && (over += h[i]) <= pairs / 1000) --i;
    return double(i);
  };
  g_air_light_step = sharpest(steps[0]);
  long long hard = 0;
  for (int i = 4; i < 256; ++i) hard += steps[1][i];
  g_air_fog_step = pairs ? double(hard) * 1e4 / double(pairs) : 0.0;
}

// The composite (engine/gl_world.h): once per frame, after all tiles and objects, before fog.
void MarkShow(int vx, int vy, int vw, int vh);
void MarkCountPixels(int draw_fbo, int vx, int vy, int vw, int vh);

void Composite() {
  g_comp_done = true;  // marks drawn from here on land over the composite, unlit (MarkBegin counts them)
  PumpDepthPreload();
  if (!g_run || g_mode == DebugMode::Off || g_off) return;
  const uint64_t area = engine::WorldPassArea();
  if (!area) return;
  g_last_area = area;
  engine::EngineFlushBatch();
  static bool loaded = false;
  if (!loaded) {
    loaded = true;
    const std::string err = engine::LoadGl(&g_gl);
    if (!err.empty()) {
      Log("lighting: off, GL %s", err.c_str());
      g_off = true;
      return;
    }
  }
  auto& gl = g_gl;
  const unsigned pending = gl.GetError();  // an error the engine left: not ours, cleared so ours show
  engine::GlState saved;
  engine::SaveGlState(gl, &saved);
  if (!g_ready && !SetUp()) {
    engine::RestoreGlState(gl, saved);
    return;
  }

  const std::string wed = engine::AreaWed(area);
  if (!wed.empty() && wed != g_wed) LoadArea(wed, engine::AreaTypeFlags(area));
  UpdateAnimLights(area);
  Upload();
  DayNightFrame(area);

  const int vx = saved.viewport[0], vy = saved.viewport[1], vw = saved.viewport[2], vh = saved.viewport[3];
  if (vw <= 0 || vh <= 0 || vw > 16384 || vh > 16384) {
    engine::RestoreGlState(gl, saved);
    return;
  }
  float st[4], ox, oy;
  engine::WorldMatrix(st);
  engine::WorldPassOffset(&ox, &oy);
  if (st[0] == 0 || st[1] == 0) {
    engine::RestoreGlState(gl, saved);
    return;
  }
  const ViewMap vm = MakeViewMap(vw, vh, st, ox, oy);
  g_last_vm = vm;
  g_last_ox = ox;
  g_last_oy = oy;
  g_last_vw = vw;
  g_last_vh = vh;
  g_last_vx = vx;
  g_last_vy = vy;
  const bool check = g_check_req;
  if (check) {
    gl.BindFramebuffer(0x8CA8 /*read*/, static_cast<unsigned>(saved.draw_fbo));
    ReadBack(vx, vy, vw, vh, &g_before);
  }

  for (unsigned cap : {kScissor, kDepth, kCull, kStencil, kAlphaTest, kDither, kBlend}) gl.Disable(cap);
  gl.ColorMask(1, 1, 1, 1);
  {
    perf::Scope timed("lighting render targets");
    EnsureTargets(vw, vh);
  }
  // 1. the scene so far (current framebuffer, viewport rect) into our texture
  gl.BindFramebuffer(0x8CA8 /*read*/, static_cast<unsigned>(saved.draw_fbo));
  gl.ActiveTexture(kTexture0);
  gl.BindTexture(kTex2D, g_scene_tex);
  gl.CopyTexSubImage2D(kTex2D, 0, 0, 0, vx, vy, vw, vh);
  // 2. glow draws -> effect lights, glow mask, bloom; light buffer (all skipped for the round trip)
  const float to_phys = float(vw) / float(g_light_w);
  const bool has_h = g_height_tex && !g_scene.height.empty();
  if (g_mode != DebugMode::RoundTrip) {
    const std::vector<BakedLight> fx = GatherFx(ox, oy, vm, vw, vh);
    SpritePass(vm, ox, oy, to_phys, vx, vy, vw, vh, has_h);
    WallLightPass(saved, area, vm, vw, vh, fx);
    LightPass(vm, to_phys, fx);
    PaintPass(vm, vx, vy, vw, vh);
    BloomPass(to_phys, vx, vy);
  }
  if (g_cov_req && g_cap_used && !g_glows.empty()) {
    std::vector<uint8_t> px(size_t(g_cap_w) * g_cap_h * 4);
    gl.BindFramebuffer(0x8CA8 /*read*/, g_emis_fbo);
    gl.PixelStorei(kPackAlign, 1);
    gl.ReadPixels(0, 0, g_cap_w, g_cap_h, kRgba, kUByte, px.data());
    long long lit = 0;
    for (size_t i = 0; i < px.size(); i += 4)
      if (std::max(px[i], std::max(px[i + 1], px[i + 2])) > 10) ++lit;
    double rects = 0;
    for (const GlowDraw& g : g_glows) rects += double(g.w) * g.h / std::fabs(double(vm.ax) * vm.ay);
    g_cov = rects > 0 ? double(lit) / rects : -1;
    g_cov_req = false;
    Log("lighting: emissive capture covers %lld px for %zu draws (%.0f px of frame rects): ratio %.3f", lit,
        g_glows.size(), rects, g_cov);
  }
  g_air = atmosphere::Frame(g_night, g_has_day, g_air_hour);
  gl.Viewport(vx, vy, vw, vh);
  bool wall_h = false;
  if (g_air.fog > 0) {
    g_air_wall.Begin(area, vm, vw, vh);
    wall_h = g_air_wall.RenderHeights(area, saved, vm, 14);
  }
  if ((g_air.fog > 0 || g_air.haze > 0 || g_air.rain > 0 || g_air.wet > 0 || g_air.particles > 0) && g_mode != DebugMode::RoundTrip) AirLightPass(vm, vx, vy, vw, vh);
  VolumeScene vol;
  g_volume_on = false;
  if (g_air.volumetric && g_air.fog > 0 && g_mode != DebugMode::RoundTrip) {
    vol.vm = vm;
    vol.vx = vx, vol.vy = vy, vol.vw = vw, vol.vh = vh;
    vol.air = g_air;
    vol.ambient = g_amb;
    vol.lights = &g_volume_lights;
    if (g_set.sprite_occlusion)
      for (const Caster& c : g_casters)
        if (c.casts && !c.layer && c.lie < 0.5f) vol.posts.push_back(PostOf(c.ax, c.feet, c.top, c.w));
    vol.post_k = g_set.sprite_shadow_strength;
    vol.steps = has_h && g_set.occlusion ? 6 : 0;
    vol.height_texel = g_scene.height.texel;
    vol.height_tex = has_h ? g_height_tex : 0;
    vol.info_tex = g_sprites_valid ? g_info_tex : 0;
    vol.cov_tex = g_cov_used ? g_cov_tex : 0;
    vol.light_walls_tex = g_wall_blocked ? engine::WallMask::Texture() : 0;
    vol.air_tex = g_air_tex[2];
    vol.emis_tex = g_cap_used && g_set.emissive ? g_emis_tex : 0;
    vol.fxm_tex = g_fxm_used ? g_fxm_tex : 0;
    vol.wall_heights = wall_h ? 14 : -1;
    g_volume_on = g_volume.Build(gl, vol);
  }
  const float flat_fog = g_volume_on ? 0.0f : g_air.fog;  // the composite's share
  // 3. composite back into the engine's target
  gl.BindFramebuffer(kFramebuffer, static_cast<unsigned>(saved.draw_fbo));
  gl.Viewport(vx, vy, vw, vh);
  gl.Disable(kBlend);
  gl.UseProgram(g_comp_prog);
  gl.Uniform1i(g_cu.scene, 0);
  gl.Uniform1i(g_cu.light, 1);
  gl.Uniform1i(g_cu.height, 2);
  gl.Uniform1i(g_cu.emis, 4);
  gl.Uniform1i(g_cu.bloom, 5);
  gl.Uniform2f(g_cu.vp_origin, float(vx), float(vy));
  gl.Uniform2f(g_cu.vp_size, float(vw), float(vh));
  gl.Uniform1i(g_cu.mode, static_cast<int>(g_mode));
  gl.Uniform1f(g_cu.keep, g_set.keep);
  gl.Uniform1f(g_cu.max_light, g_set.max_light);
  gl.Uniform4f(g_cu.map, vm.ax, vm.ay, vm.bx, vm.by);
  gl.Uniform1f(g_cu.texel, float(g_scene.height.texel > 0 ? g_scene.height.texel : 2));
  gl.Uniform1i(g_cu.has_height, has_h ? 1 : 0);
  gl.Uniform1f(g_cu.emis_keep, g_set.emissive && g_cap_used ? g_set.emissive_keep : 0.0f);
  gl.Uniform1i(g_cu.emis_valid, g_cap_used ? 1 : 0);
  gl.Uniform1f(g_cu.bloom_strength, g_set.bloom && g_cap_used ? g_set.bloom_strength : 0.0f);
  const Atmosphere atmo;
  gl.Uniform4f(g_cu.atmo, atmo.haze, atmo.desat, atmo.contrast, g_set.atmosphere ? g_set.atmosphere_strength : 0.0f);
  const Rgb hz = HazeColour(g_scene, g_amb);
  gl.Uniform3f(g_cu.haze_colour, hz.r, hz.g, hz.b);
  gl.Uniform1i(g_cu.air_light, 15);
  gl.ActiveTexture(kTexture0 + 15);
  gl.BindTexture(kTex2D, g_air_tex[2]);
  gl.Uniform1i(g_cu.wall_h, 14);
  gl.Uniform1i(g_cu.wall_h_on, wall_h ? 1 : 0);
  gl.Uniform2f(g_cu.air, flat_fog, g_air.haze);
  gl.Uniform3f(g_cu.air_tint, g_air.tint.r, g_air.tint.g, g_air.tint.b);
  gl.Uniform1f(g_cu.air_time, float(g_air.time));
  gl.Uniform1f(g_cu.air_wind, g_air.wind);
  gl.Uniform1f(g_cu.fx_boost, g_set.emissive && g_cap_used ? g_set.fx_boost : 0.0f);
  gl.Uniform1f(g_cu.fringe, g_set.fx_fringe);
  gl.Uniform1i(gl.GetUniformLocation(g_comp_prog, "u_fxEdge"), g_fx_edge ? 1 : 0);
  const bool spr_on = g_sprites_valid && g_mode != DebugMode::RoundTrip;
  gl.Uniform1i(g_cu.sprites, spr_on ? 1 : 0);
  gl.Uniform1i(g_cu.info, 6);
  gl.Uniform1i(g_cu.cov, 7);
  gl.Uniform1i(g_cu.shadow, 3);
  gl.Uniform3f(g_cu.ambient, g_amb.r, g_amb.g, g_amb.b);
  gl.Uniform3f(g_cu.engine_tint, g_engine_tint.r, g_engine_tint.g, g_engine_tint.b);
  const bool lm_on = g_lm_ok && g_lm_area == area && g_set.day_night;
  gl.Uniform1f(g_cu.lm_pool, lm_on ? g_set.dn.lightmap * g_night : 0.0f);
  gl.Uniform1f(g_cu.lm_mean, g_lm_mean);
  gl.Uniform2f(g_cu.lm_area, float(g_lm_w * 16), float(g_lm_h * 12));
  gl.Uniform1i(g_cu.lm, 8);
  gl.ActiveTexture(kTexture0 + 8);
  gl.BindTexture(kTex2D, lm_on ? g_lm_tex : 0);
  const bool ao_on = g_set.sprite_ao > 0 && g_ao_tex && !g_scene.ao.empty();
  gl.Uniform1i(g_cu.ao, 9);
  gl.Uniform1f(g_cu.sprite_ao, ao_on ? g_set.sprite_ao : 0.0f);
  gl.Uniform1f(g_cu.ao_texel, float(g_scene.ao.texel > 0 ? g_scene.ao.texel : 2));
  gl.ActiveTexture(kTexture0 + 9);
  gl.BindTexture(kTex2D, (ao_on || g_mode == DebugMode::Ao || g_split_mode == DebugMode::Ao) ? g_ao_tex : 0);
  const bool nm_on = g_normal_tex && !g_scene.normal.empty();
  gl.Uniform1i(g_cu.spr_ao, 13);
  gl.ActiveTexture(kTexture0 + 13);
  gl.BindTexture(kTex2D, g_sprao_tex);
  gl.Uniform1i(g_cu.normal_map, 11);
  gl.Uniform1i(g_cu.has_normals, nm_on ? 1 : 0);
  gl.Uniform1f(g_cu.height_max, g_height_max);
  const float split = g_split < 0 ? -1.0f
                                  : WipeAt(g_split_from < 0 ? g_split : g_split_from, g_split,
                                           double(plat::TickMs()) - g_split_t0, g_split_ms);
  gl.Uniform1f(g_cu.split, split >= 0 ? float(vx) + split * float(vw) : -1.0f);
  gl.Uniform1i(g_cu.split_mode, static_cast<int>(g_split_mode));
  gl.ActiveTexture(kTexture0 + 11);
  gl.BindTexture(kTex2D, nm_on ? g_normal_tex : 0);
  // The shadow buffer holds the final darkening (key and contact passes write their own strength).
  gl.Uniform1f(g_cu.shadow_strength, g_shadow_drawn && g_mode != DebugMode::RoundTrip ? 1.0f : 0.0f);
  gl.Uniform1i(g_cu.cov_valid, g_cov_used ? 1 : 0);
  gl.Uniform1i(g_cu.shadow_fill, g_set.shadow_fill ? 1 : 0);
  {  // key shadows on creatures (creature_shadows): the casters this frame, nearest the view first-come
    const bool on = g_set.creature_shadows && g_set.key_shadows && g_scene.has_key && g_sprites_valid &&
                    g_cov_used && g_set.key_shadow_strength > 0 && g_mode != DebugMode::RoundTrip;
    const ShadowFrame sf = KeyShadowFrame(g_scene.key_dir[0], g_scene.key_dir[1], g_set.key_shadow_length);
    gl.Uniform2f(g_cu.key_l, sf.lx, sf.ly);
    gl.Uniform2f(g_cu.key_w, sf.wx, sf.wy);
    gl.Uniform1f(g_cu.key_k, on ? KeyShadowK(g_set.key_shadow_strength, g_scene.key_strength) : 0.0f);
    int nc = 0;
    for (size_t i = 0; on && i < g_casters.size() && nc < kSilMax; ++i) {
      const Caster& c = g_casters[i];
      if (c.slot != nc) continue;  // slots are given in this order (BuildSilhouettes), those that cast none skipped
      gl.Uniform4f(g_cu.cast_a[nc], c.ax, c.feet, c.feet - c.top, c.left);
      gl.Uniform1f(g_cu.cast_w[nc], c.w);
      gl.Uniform1f(g_cu.cast_h[nc], c.h);
      ++nc;
    }
    gl.Uniform1i(g_cu.n_cast, nc);
    gl.Uniform1i(g_cu.crowd_cov, g_crowd_cov ? 1 : 0);
    gl.Uniform1i(g_cu.sil, 12);
    gl.ActiveTexture(kTexture0 + 12);
    gl.BindTexture(kTex2D, g_sil_tex);
  }
  gl.Uniform1i(g_cu.fxm, 10);
  gl.Uniform1i(g_cu.fxm_valid, g_fxm_used ? 1 : 0);
  gl.ActiveTexture(kTexture0 + 10);
  gl.BindTexture(kTex2D, g_fxm_tex);
  gl.ActiveTexture(kTexture0 + 7);
  gl.BindTexture(kTex2D, g_cov_tex);
  gl.ActiveTexture(kTexture0 + 6);
  gl.BindTexture(kTex2D, g_info_tex);
  gl.ActiveTexture(kTexture0 + 3);
  gl.BindTexture(kTex2D, g_shadow_tex);
  gl.ActiveTexture(kTexture0 + 5);
  gl.BindTexture(kTex2D, g_bloom_tex[0]);
  gl.ActiveTexture(kTexture0 + 4);
  gl.BindTexture(kTex2D, g_emis_tex);
  gl.ActiveTexture(kTexture0 + 2);
  gl.BindTexture(kTex2D, has_h ? g_height_tex : 0);
  gl.ActiveTexture(kTexture0 + 1);
  gl.BindTexture(kTex2D, g_light_tex);
  gl.ActiveTexture(kTexture0);
  gl.BindTexture(kTex2D, g_scene_tex);
  if (g_spr_check_req && g_sprites_valid) {
    SpriteCheck(vx, vy, vw, vh, vm, to_phys);
    gl.BindFramebuffer(kFramebuffer, static_cast<unsigned>(saved.draw_fbo));
  }
  if (g_air_req) {  // the shares themselves (debug mode 12), then the picture over them
    g_air_req = false;
    // The volumetric fog binds textures of its own over the composite's.
    auto keep_bindings = [&](auto&& draw) {
      int bound[11] = {};
      for (int i = 0; i < 11; ++i) {
        gl.ActiveTexture(kTexture0 + unsigned(i));
        gl.GetIntegerv(0x8069 /*2D texture*/, &bound[i]);
      }
      draw();
      for (int i = 10; i >= 0; --i) {
        gl.ActiveTexture(kTexture0 + unsigned(i));
        gl.BindTexture(kTex2D, unsigned(bound[i]));
      }
      gl.UseProgram(g_comp_prog);
    };
    gl.Uniform1i(g_cu.mode, static_cast<int>(DebugMode::Air));
    gl.Uniform1f(g_cu.split, -1.0f);
    Quad(-1, -1, 1, 1);
    if (g_volume_on) keep_bindings([&] { g_volume.Show(gl, vol, static_cast<unsigned>(saved.draw_fbo), -1e9f, 1e9f, true); });
    AirMeasure(saved.draw_fbo, vx, vy, vw, vh);
    gl.BindFramebuffer(kFramebuffer, static_cast<unsigned>(saved.draw_fbo));
    gl.Uniform1i(g_cu.mode, static_cast<int>(g_mode));
    // What the air costs: the same picture drawn 20 times with it and without, each lot finished (a pixel read back waits for the GPU).
    auto lot = [&](float fog, float haze) {
      uint8_t one[4];
      gl.Uniform2f(g_cu.air, fog, haze);
      gl.ReadPixels(vx, vy, 1, 1, kRgba, kUByte, one);
      const double a = plat::NowMs();
      for (int i = 0; i < 20; ++i) Quad(-1, -1, 1, 1);
      gl.ReadPixels(vx, vy, 1, 1, kRgba, kUByte, one);
      return (plat::NowMs() - a) / 20.0;
    };
    if (g_volume_on) {
      keep_bindings([&] {
        uint8_t one[4];
        auto wait = [&] { gl.ReadPixels(vx, vy, 1, 1, kRgba, kUByte, one); return plat::NowMs(); };
        double a = 0;
        for (int i = 0; i < 24; ++i) {
          if (i == 4) a = wait();  // the first few wake the card
          g_volume.Build(gl, vol);
          g_volume.Show(gl, vol, static_cast<unsigned>(saved.draw_fbo), -1e9f, 1e9f, false);
        }
        g_volume_cost = (wait() - a) / 20.0;
      });
      Log("lighting: air: the volumetric fog takes %.3f ms (%dx%d, %d lights, %d with creatures in the way)", g_volume_cost, g_volume.width(),
          g_volume.height(), g_volume.lights(), g_volume.shadowed());
    }
    lot(flat_fog, g_air.haze);  // the first lot also wakes the card
    const double without = lot(0, 0), with = lot(flat_fog, g_air.haze);
    g_air_cost = with - without + (g_volume_on ? g_volume_cost : 0.0);
    Log("lighting: air: the composite takes %.3f ms, %.3f ms without haze and fog (%dx%d)", with, without, vw, vh);
    gl.Uniform1f(g_cu.split, split >= 0 ? float(vx) + split * float(vw) : -1.0f);
  }
  Quad(-1, -1, 1, 1);
  if (g_volume_on) {  // only over what the composite lit: a layer view, or the engine's own side of a wipe, stays as it is
    const float at = split >= 0 ? float(vx) + split * float(vw) : -1e9f;
    auto shows = [](DebugMode m) { return m == DebugMode::Lit || m == DebugMode::Air; };
    const float from = split >= 0 && shows(g_split_mode) ? -1e9f : at, to = shows(g_mode) ? 1e9f : at;
    const DebugMode seen = shows(g_mode) ? g_mode : g_split_mode;
    if (from < to) g_volume.Show(gl, vol, static_cast<unsigned>(saved.draw_fbo), from, to, seen == DebugMode::Air);
  }
  if (g_mode == DebugMode::Lit && g_mk_on && g_mk_used && g_mk_show_prog) MarkShow(vx, vy, vw, vh);
  if (!g_mk_logged && g_mk_frame.before + g_mk_frame.after > 0) {
    g_mk_logged = true;
    Log("lighting: marks: %d mark draws before the composite (%d kept, shown unlit%s), %d after it", g_mk_frame.before,
        g_mk_frame.kept, g_mk_on ? "" : ": off", g_mk_frame.after);
  }
  if (g_mode == DebugMode::Lit && split < 0) {
    NightGlowPass(vm, vx, vy, vw, vh);
    NightLampPass(vm, vx, vy, vw, vh);
  }
  if (g_sprmean_req && g_sprites_valid && g_mode == DebugMode::Lit) SpriteMean(saved.draw_fbo, vx, vy, vw, vh);

  const bool specks = g_air.particles > 0 && split < 0;
  atmosphere::ResetParticleCounts();
  if (g_mode == DebugMode::Lit && (g_air.rain > 0 || g_air.wet > 0 || specks)) {
    atmosphere::RainScene r;
    r.vm = vm;
    r.vx = vx, r.vy = vy, r.vw = vw, r.vh = vh;
    r.draw_fbo = static_cast<unsigned>(saved.draw_fbo);
    r.scene_tex = g_scene_tex, r.height_tex = has_h ? g_height_tex : 0, r.info_tex = g_sprites_valid ? g_info_tex : 0;
    r.cov_tex = g_cov_used ? g_cov_tex : 0, r.air_tex = g_air_tex[2];
    r.mark_tex = g_mk_on && g_mk_used ? g_mk_tex : 0;
    r.height = &g_scene.height;
    r.ambient = {g_amb.r * g_air_hour.r, g_amb.g * g_air_hour.g, g_amb.b * g_air_hour.b};
    r.shown = engine::SceneShown(area);
    r.area = area;
    if (specks) atmosphere::DrawParticles(gl, r, g_air, BurningFires());
    atmosphere::DrawRain(gl, r);
  }
  // the finished picture, wet ground and all
  if (g_mk_count_req && g_mode == DebugMode::Lit) MarkCountPixels(saved.draw_fbo, vx, vy, vw, vh);

  if (check) {
    gl.BindFramebuffer(0x8CA8 /*read*/, static_cast<unsigned>(saved.draw_fbo));
    ReadBack(vx, vy, vw, vh, &g_after);
    long long diff = 0;
    for (size_t i = 0; i < g_before.size(); i += 4)
      if (g_before[i] != g_after[i] || g_before[i + 1] != g_after[i + 1] || g_before[i + 2] != g_after[i + 2] ||
          g_before[i + 3] != g_after[i + 3])
        ++diff;
    g_check_diff = diff;
    g_check_total = static_cast<long long>(g_before.size() / 4);
    g_check_done = true;
    g_check_req = false;
    Log("lighting: check (%s) %dx%d at %d,%d: %lld of %lld pixels differ", DebugName(g_mode), vw, vh, vx, vy, diff,
        g_check_total);
    g_before.clear();
    g_after.clear();
  }
  const unsigned err = gl.GetError();
  engine::RestoreGlState(gl, saved);
  static int errors_logged = 0;
  if (++g_frames == 1 || ((err || pending) && errors_logged < 5)) {
    if (err || pending) ++errors_logged;
    Log("lighting: frame %llu: viewport %d,%d %dx%d fbo %d, uST %.5f %.5f %.3f %.3f, off %.0f,%.0f, lights %d, "
        "GL error ours %X engine %X",
        static_cast<unsigned long long>(g_frames), vx, vy, vw, vh, saved.draw_fbo, st[0], st[1], st[2], st[3], ox,
        oy, g_drawn, err, pending);
  }
}

void PreDraw() {
  if (g_run) engine::ArmWorldComposite();
  g_cap_used = false;
  g_cov_used = false;
  g_fxm_used = false;
  g_mk_used = false;
  g_mk_open = false;
  g_comp_done = false;
  g_mk_last = g_mk_frame;
  g_mk_frame = {};
}

int EmitDecision(const char* res, uint16_t cycle, uint16_t frame, uint32_t flags) {
  if (!g_run || g_mode == DebugMode::Off || g_mode == DebugMode::RoundTrip) return 0;  // debug "vanilla" modes
  if (g_set.hand_lights && FindHandLight(g_hand, res)) return 2;           // light, no glow mask
  if (g_set.hand_lights && g_set.emissive && res && res[0])
    if (FindGlowLight(g_hand, res))  // Ignus, fire elementals: their BAMs glow, all of them unlit, until the fire is out
      return FireOf(res, cycle, frame) >= kFireOut ? 1 | 8 : 0;
  if (!(g_set.emissive || g_set.bloom || g_set.fx_lights)) return 0;
  const GlowOverride* over = FindGlowOverride(g_glow_over, res);
  if (over && !over->glow) return 0;
  const bool glow = IsGlowBlend(flags);
  const bool listed = !glow && (over != nullptr || Emits(g_emit_names, res, 0));
  // Not at night: the screen blend adds the sprite untinted, so a dark-grey part the engine's own (tinted) draw
  // keeps near black there shows at full strength (Spiritual Hammer's oval became an opaque glowing blob).
  // Painting black over the scene, what the soften is for, does not show on a night scene anyway.
  const int soft = (listed && g_set.fx_soften && SoftenAt(g_night) && (!over || over->soften)) ? 4 : 0;
  static int logged = 0;
  if ((glow || listed) && logged < 40) {
    ++logged;
    Log("lighting: emit '%s' cycle %u frame %u flags %08X (%s)", res, cycle, frame, flags, glow ? "additive" : "listed");
  }
  return (glow || listed) ? (1 | soft) : 0;
}

// (Re)sizes the emissive buffer to w x h window px. Leaves the draw framebuffer as `prev_draw` and the read
// framebuffer, active texture and its binding as they were.
bool EnsureEmisBuffer(int w, int h, int prev_draw) {
  if (w == g_cap_w && h == g_cap_h) return true;
  auto& gl = g_gl;
  int prev_read = 0;
  gl.GetIntegerv(0x8CAA /*read fbo*/, &prev_read);
  int active = 0, bound = 0;
  gl.GetIntegerv(0x84E0, &active);
  gl.ActiveTexture(kTexture0);
  gl.GetIntegerv(0x8069, &bound);
  gl.BindTexture(kTex2D, g_emis_tex);
  gl.TexImage2D(kTex2D, 0, kRgba8, w, h, 0, kRgba, kUByte, nullptr);
  gl.BindTexture(kTex2D, unsigned(bound));
  gl.ActiveTexture(unsigned(active));
  gl.BindFramebuffer(kFramebuffer, g_emis_fbo);
  gl.FramebufferTexture2D(kFramebuffer, kColorAttach0, kTex2D, g_emis_tex, 0);
  const bool complete = gl.CheckFramebufferStatus(kFramebuffer) == kFbComplete;
  gl.BindFramebuffer(0x8CA8 /*read*/, unsigned(prev_read));  // GL_FRAMEBUFFER bound both: restore read
  gl.BindFramebuffer(0x8CA9 /*draw*/, unsigned(prev_draw));
  if (!complete) {
    Log("lighting: emissive capture %dx%d incomplete", w, h);
    g_cap_w = g_cap_h = 0;
    return false;
  }
  g_cap_w = w;
  g_cap_h = h;
  return true;
}

// Binds the emissive buffer (cleared on the first capture of the frame) as the draw target. `whole`: the
// draw's alpha goes into the buffer too (a self-lit creature: the composite keeps all its pixels unlit).
int g_cap_mask[4] = {1, 1, 1, 1};
bool CaptureBegin(bool whole) {
  if (!g_run || !g_ready || !(g_set.emissive || g_set.bloom)) return false;
  auto& gl = g_gl;
  int vp[4];
  gl.GetIntegerv(kViewport, vp);
  const int w = vp[0] + vp[2], h = vp[1] + vp[3];
  if (w <= 0 || h <= 0 || w > 16384 || h > 16384) return false;
  gl.GetIntegerv(0x8CA6 /*draw fbo*/, &g_cap_prev_fbo);
  if (!EnsureEmisBuffer(w, h, g_cap_prev_fbo)) return false;
  gl.BindFramebuffer(0x8CA9 /*draw*/, g_emis_fbo);
  gl.GetIntegerv(0x0C23 /*colour writemask*/, g_cap_mask);  // the engine's, put back by CaptureEnd
  if (!g_cap_used) {
    gl.ColorMask(1, 1, 1, 1);  // the clear zeroes alpha too (the self-lit cover)
    float cc[4];
    gl.GetFloatv(0x0C22, cc);
    const bool sc = gl.IsEnabled(kScissor) != 0;
    if (sc) gl.Disable(kScissor);
    gl.ClearColor(0, 0, 0, 0);
    gl.Clear(kColorBit);
    gl.ClearColor(cc[0], cc[1], cc[2], cc[3]);
    if (sc) gl.Enable(kScissor);
    g_cap_used = true;
  }
  gl.ColorMask(1, 1, 1, whole && g_set.self_lit ? 1 : 0);
  ++g_cap_draws;
  return true;
}

void CaptureEnd() {
  g_gl.ColorMask(g_cap_mask[0] != 0, g_cap_mask[1] != 0, g_cap_mask[2] != 0, g_cap_mask[3] != 0);
  g_gl.BindFramebuffer(0x8CA9 /*draw*/, unsigned(g_cap_prev_fbo));
}

// Creature coverage (sprite buffer): same as the emissive capture, own buffer.
bool SpriteWant(const char* res) {
  if (!g_run || !g_ready || !g_set.sprite_lighting || g_mode == DebugMode::Off || g_mode == DebugMode::RoundTrip) return false;
  return HasDepth(res);
}

bool CovBegin() {
  if (!g_ready) return false;
  auto& gl = g_gl;
  int vp[4];
  gl.GetIntegerv(kViewport, vp);
  const int w = vp[0] + vp[2], h = vp[1] + vp[3];
  if (w <= 0 || h <= 0 || w > 16384 || h > 16384) return false;
  gl.GetIntegerv(0x8CA6 /*draw fbo*/, &g_cov_prev_fbo);
  if (w != g_cov_w || h != g_cov_h) {
    int prev_read = 0, active = 0, bound = 0;
    gl.GetIntegerv(0x8CAA /*read fbo*/, &prev_read);
    gl.GetIntegerv(0x84E0, &active);
    gl.ActiveTexture(kTexture0);
    gl.GetIntegerv(0x8069, &bound);
    gl.BindTexture(kTex2D, g_cov_tex);
    gl.TexImage2D(kTex2D, 0, kRgba8, w, h, 0, kRgba, kUByte, nullptr);
    gl.BindTexture(kTex2D, unsigned(bound));
    gl.ActiveTexture(unsigned(active));
    gl.BindFramebuffer(kFramebuffer, g_cov_fbo);
    gl.FramebufferTexture2D(kFramebuffer, kColorAttach0, kTex2D, g_cov_tex, 0);
    const bool complete = gl.CheckFramebufferStatus(kFramebuffer) == kFbComplete;
    gl.BindFramebuffer(0x8CA8 /*read*/, unsigned(prev_read));
    if (!complete) {
      Log("lighting: coverage buffer %dx%d incomplete", w, h);
      gl.BindFramebuffer(0x8CA9 /*draw*/, unsigned(g_cov_prev_fbo));
      return false;
    }
    g_cov_w = w;
    g_cov_h = h;
  }
  gl.BindFramebuffer(0x8CA9 /*draw*/, g_cov_fbo);
  gl.GetIntegerv(0x0C23 /*colour writemask*/, g_cov_mask);
  gl.ColorMask(1, 1, 1, 1);  // the engine draws with alpha writes off: coverage lives in alpha
  if (!g_cov_used) {
    float cc[4];
    gl.GetFloatv(0x0C22, cc);
    const bool sc = gl.IsEnabled(kScissor) != 0;
    if (sc) gl.Disable(kScissor);
    gl.ClearColor(0, 0, 0, 0);
    gl.Clear(kColorBit);
    gl.ClearColor(cc[0], cc[1], cc[2], cc[3]);
    if (sc) gl.Enable(kScissor);
    g_cov_used = true;
  }
  return true;
}

void CovEnd() {
  g_gl.ColorMask(g_cov_mask[0] != 0, g_cov_mask[1] != 0, g_cov_mask[2] != 0, g_cov_mask[3] != 0);
  g_gl.BindFramebuffer(0x8CA9 /*draw*/, unsigned(g_cov_prev_fbo));
}

// Effect mask (gl_world SetFxMaskCallbacks): kind 1 writes alpha only, 2 colour only.
bool FxMaskBegin(int kind) {
  if (!g_run || !g_ready || g_mode == DebugMode::Off || g_mode == DebugMode::RoundTrip || !g_set.untinted_fx) return false;
  auto& gl = g_gl;
  int vp[4];
  gl.GetIntegerv(kViewport, vp);
  const int w = vp[0] + vp[2], h = vp[1] + vp[3];
  if (w <= 0 || h <= 0 || w > 16384 || h > 16384) return false;
  gl.GetIntegerv(0x8CA6 /*draw fbo*/, &g_fxm_prev_fbo);
  if (w != g_fxm_w || h != g_fxm_h) {
    int prev_read = 0, active = 0, bound = 0;
    gl.GetIntegerv(0x8CAA /*read fbo*/, &prev_read);
    gl.GetIntegerv(0x84E0, &active);
    gl.ActiveTexture(kTexture0);
    gl.GetIntegerv(0x8069, &bound);
    gl.BindTexture(kTex2D, g_fxm_tex);
    gl.TexImage2D(kTex2D, 0, kRgba8, w, h, 0, kRgba, kUByte, nullptr);
    gl.BindTexture(kTex2D, unsigned(bound));
    gl.ActiveTexture(unsigned(active));
    gl.BindFramebuffer(kFramebuffer, g_fxm_fbo);
    gl.FramebufferTexture2D(kFramebuffer, kColorAttach0, kTex2D, g_fxm_tex, 0);
    const bool complete = gl.CheckFramebufferStatus(kFramebuffer) == kFbComplete;
    gl.BindFramebuffer(0x8CA8 /*read*/, unsigned(prev_read));
    if (!complete) {
      Log("lighting: effect mask %dx%d incomplete", w, h);
      gl.BindFramebuffer(0x8CA9 /*draw*/, unsigned(g_fxm_prev_fbo));
      g_fxm_w = g_fxm_h = 0;
      return false;
    }
    g_fxm_w = w;
    g_fxm_h = h;
  }
  gl.BindFramebuffer(0x8CA9 /*draw*/, g_fxm_fbo);
  gl.GetIntegerv(0x0C23 /*colour writemask*/, g_fxm_mask);
  if (!g_fxm_used) {
    gl.ColorMask(1, 1, 1, 1);
    float cc[4];
    gl.GetFloatv(0x0C22, cc);
    const bool sc = gl.IsEnabled(kScissor) != 0;
    if (sc) gl.Disable(kScissor);
    gl.ClearColor(0, 0, 0, 0);
    gl.Clear(kColorBit);
    gl.ClearColor(cc[0], cc[1], cc[2], cc[3]);
    if (sc) gl.Enable(kScissor);
    g_fxm_used = true;
  }
  // kind 1 (normal blend): colour and alpha. FX-surface blits are premultiplied: a spell's glow pixels have
  // alpha 0 and add their colour (Spiritual Hammer's oval), a creature's are opaque. kind 2: colour only.
  if (kind == 1) gl.ColorMask(1, 1, 1, 1);
  else gl.ColorMask(1, 1, 1, 0);
  ++g_fxm_draws;
  return true;
}

void FxMaskEnd() {
  g_gl.ColorMask(g_fxm_mask[0] != 0, g_fxm_mask[1] != 0, g_fxm_mask[2] != 0, g_fxm_mask[3] != 0);
  g_gl.BindFramebuffer(0x8CA9 /*draw*/, unsigned(g_fxm_prev_fbo));
}

// --- UI marks (lighting_logic MarkWeight) -----------------------------------------------------------
// (Re)sizes the before/after copies and the mark buffer to w x h window px. Leaves the read and draw framebuffers, active
// texture and its binding as they were.
bool EnsureMarkBuffers(int w, int h) {
  if (w == g_mk_w && h == g_mk_h) return true;
  auto& gl = g_gl;
  int prev_read = 0, prev_draw = 0, active = 0, bound = 0;
  gl.GetIntegerv(0x8CAA /*read fbo*/, &prev_read);
  gl.GetIntegerv(0x8CA6 /*draw fbo*/, &prev_draw);
  gl.GetIntegerv(0x84E0, &active);
  gl.ActiveTexture(kTexture0);
  gl.GetIntegerv(0x8069, &bound);
  for (unsigned t : {g_mk_before, g_mk_after, g_mk_tex}) {
    gl.BindTexture(kTex2D, t);
    gl.TexImage2D(kTex2D, 0, kRgba8, w, h, 0, kRgba, kUByte, nullptr);
  }
  gl.BindTexture(kTex2D, unsigned(bound));
  gl.ActiveTexture(unsigned(active));
  gl.BindFramebuffer(kFramebuffer, g_mk_fbo);
  gl.FramebufferTexture2D(kFramebuffer, kColorAttach0, kTex2D, g_mk_tex, 0);
  const bool complete = gl.CheckFramebufferStatus(kFramebuffer) == kFbComplete;
  gl.BindFramebuffer(0x8CA8 /*read*/, unsigned(prev_read));
  gl.BindFramebuffer(0x8CA9 /*draw*/, unsigned(prev_draw));
  if (!complete) {
    Log("lighting: UI mark buffer %dx%d incomplete", w, h);
    g_mk_w = g_mk_h = 0;
    return false;
  }
  g_mk_w = w;
  g_mk_h = h;
  g_mk_used = false;  // its old contents are gone
  return true;
}

// Copies the rect of the engine's current target into `tex` (same window px). Leaves the read framebuffer, the active texture
// and unit 0's binding as they were.
void CopyView(unsigned tex, const PxRect& r) {
  auto& gl = g_gl;
  int prev_read = 0, draw = 0, active = 0, bound = 0;
  gl.GetIntegerv(0x8CAA /*read fbo*/, &prev_read);
  gl.GetIntegerv(0x8CA6 /*draw fbo*/, &draw);
  gl.GetIntegerv(0x84E0, &active);
  gl.ActiveTexture(kTexture0);
  gl.GetIntegerv(0x8069, &bound);
  gl.BindFramebuffer(0x8CA8 /*read*/, unsigned(draw));
  gl.BindTexture(kTex2D, tex);
  gl.CopyTexSubImage2D(kTex2D, 0, r.x, r.y, r.x, r.y, r.w, r.h);
  gl.BindTexture(kTex2D, unsigned(bound));
  gl.ActiveTexture(unsigned(active));
  gl.BindFramebuffer(0x8CA8 /*read*/, unsigned(prev_read));
}

// gl_world UiMarkBegin: a mark is about to be drawn into the world. Copies the view under it first (the engine's queued draws
// flushed, so they are in the copy and not taken for the mark's).
bool MarkBegin(const float* area_rect) {
  if (g_comp_done) {
    ++g_mk_frame.after;
    return false;
  }
  ++g_mk_frame.before;
  if (!g_run || !g_ready || g_off || g_mode != DebugMode::Lit || !g_mk_prog || !g_mk_show_prog || g_mk_open)
    return false;
  auto& gl = g_gl;
  int vp[4];
  gl.GetIntegerv(kViewport, vp);
  const int w = vp[0] + vp[2], h = vp[1] + vp[3];
  if (vp[2] <= 0 || vp[3] <= 0 || w > 16384 || h > 16384) return false;
  float st[4], ox, oy;
  engine::WorldMatrix(st);
  engine::WorldPassOffset(&ox, &oy);
  if (st[0] == 0 || st[1] == 0) return false;
  PxRect r;
  if (area_rect) {
    const ViewMap vm = MakeViewMap(vp[2], vp[3], st, ox, oy);
    if (!MarkRect(vm, vp[0], vp[1], vp[2], vp[3], w, h, area_rect[0], area_rect[1], area_rect[2], area_rect[3], &r)) return false;
  } else if (!MarkViewRect(vp[0], vp[1], vp[2], vp[3], w, h, &r)) {
    return false;
  }
  engine::EngineFlushBatch();
  if (!EnsureMarkBuffers(w, h)) return false;
  CopyView(g_mk_before, r);
  g_mk_rect = r;
  g_mk_open = true;
  return true;
}

// gl_world UiMarkEnd: the mark is drawn. What it changed in its rect goes into the mark buffer with the colour it left.
void MarkEnd() {
  if (!g_mk_open) return;
  g_mk_open = false;
  engine::EngineFlushBatch();
  auto& gl = g_gl;
  engine::GlState saved;
  engine::SaveGlState(gl, &saved);
  const PxRect& r = g_mk_rect;
  CopyView(g_mk_after, r);
  for (unsigned cap : {kScissor, kDepth, kCull, kStencil, kAlphaTest, kDither, kBlend}) gl.Disable(cap);
  gl.ColorMask(1, 1, 1, 1);
  gl.BindFramebuffer(kFramebuffer, g_mk_fbo);
  if (!g_mk_used) {
    gl.ClearColor(0, 0, 0, 0);
    gl.Clear(kColorBit);
    g_mk_used = true;
  }
  gl.Viewport(0, 0, g_mk_w, g_mk_h);
  gl.UseProgram(g_mk_prog);
  gl.Uniform2f(gl.GetUniformLocation(g_mk_prog, "u_target"), float(g_mk_w), float(g_mk_h));
  gl.Uniform1i(gl.GetUniformLocation(g_mk_prog, "u_before"), 0);
  gl.Uniform1i(gl.GetUniformLocation(g_mk_prog, "u_after"), 1);
  gl.ActiveTexture(kTexture0 + 1);
  gl.BindTexture(kTex2D, g_mk_after);
  gl.ActiveTexture(kTexture0);
  gl.BindTexture(kTex2D, g_mk_before);
  Quad(float(r.x), float(r.y), float(r.x + r.w), float(r.y + r.h));
  engine::RestoreGlState(gl, saved);
  ++g_mk_frame.kept;
}

// Inside the composite, right after the lit picture is drawn back (the engine's target bound, unit 0 = the scene copy): the
// marks that still show go back as the engine drew them.
void MarkShow(int vx, int vy, int vw, int vh) {
  auto& gl = g_gl;
  gl.UseProgram(g_mk_show_prog);
  gl.Uniform2f(gl.GetUniformLocation(g_mk_show_prog, "u_target"), float(vx + vw), float(vy + vh));
  gl.Uniform1i(gl.GetUniformLocation(g_mk_show_prog, "u_scene"), 0);
  gl.Uniform1i(gl.GetUniformLocation(g_mk_show_prog, "u_mark"), 1);
  gl.Uniform2f(gl.GetUniformLocation(g_mk_show_prog, "u_vpOrigin"), float(vx), float(vy));
  gl.ActiveTexture(kTexture0 + 1);
  gl.BindTexture(kTex2D, g_mk_tex);
  gl.ActiveTexture(kTexture0);
  gl.BindTexture(kTex2D, g_scene_tex);
  gl.Viewport(0, 0, vx + vw, vy + vh);
  gl.Enable(kBlend);
  gl.BlendEquationSeparate(kFuncAdd, kFuncAdd);
  gl.BlendFuncSeparate(0x0302 /*src alpha*/, 0x0303 /*1 - src alpha*/, kZero, kOne);
  Quad(float(vx), float(vy), float(vx + vw), float(vy + vh));
  gl.Disable(kBlend);
  gl.Viewport(vx, vy, vw, vh);
  gl.ActiveTexture(kTexture0 + 1);
  gl.BindTexture(kTex2D, g_light_tex);
  gl.ActiveTexture(kTexture0);
}

// Probe counts (PSTF_LightMarkers): the mark pixels in the view and those that show the mark's colour in the finished picture.
void MarkCountPixels(int draw_fbo, int vx, int vy, int vw, int vh) {
  g_mk_count_req = false;
  if (!g_mk_used || vx + vw > g_mk_w || vy + vh > g_mk_h) {
    g_mk_marked = g_mk_shown = 0;
    return;
  }
  auto& gl = g_gl;
  std::vector<uint8_t> mark(size_t(vw) * vh * 4), shown;
  gl.PixelStorei(kPackAlign, 1);
  gl.BindFramebuffer(0x8CA8 /*read*/, g_mk_fbo);
  gl.ReadPixels(vx, vy, vw, vh, kRgba, kUByte, mark.data());
  gl.BindFramebuffer(0x8CA8 /*read*/, unsigned(draw_fbo));
  ReadBack(vx, vy, vw, vh, &shown);
  long long marked = 0, same = 0;
  for (size_t i = 0; i + 3 < mark.size() && i + 3 < shown.size(); i += 4) {
    if (mark[i + 3] < 128) continue;  // mostly the mark's own
    ++marked;
    float a[3], b[3];
    for (int c = 0; c < 3; ++c) a[c] = mark[i + c] / 255.0f, b[c] = shown[i + c] / 255.0f;
    if (MarkShows(b, a)) ++same;
  }
  g_mk_marked = marked;
  g_mk_shown = same;
  Log("lighting: marks: %lld px of this frame's marks in view, %lld show as drawn (%d mark draws before the composite, %d after, %d kept)",
      marked, same, g_mk_frame.before, g_mk_frame.after, g_mk_frame.kept);
}

// --- Lua probes ------------------------------------------------------------------------------------
// PSTF_LightSplit(fraction[, left_mode[, from, ms]]) -> fraction: a wipe. Left of that fraction of the view the
// screen shows left_mode (default 4 = the engine's own picture), right of it the PSTF_LightDebug mode, with a thin
// bone line between. fraction < 0 = off. With from and ms the line sweeps from `from` to `fraction` in ms
// (eased, per drawn frame: WipeAt). (Showcase videos: vanilla -> lit, one layer view into the next.)
int __cdecl LuaSplit(engine::LuaState* L) {
  const double f = engine::LuaNumberArg(L, 1, -1);
  const int m = static_cast<int>(engine::LuaNumberArg(L, 2, 4));
  const double from = engine::LuaNumberArg(L, 3, -1), ms = engine::LuaNumberArg(L, 4, 0);
  g_split = f < 0 ? -1.0f : float(std::min(1.0, f));
  g_split_from = from < 0 ? -1.0f : float(std::min(1.0, from));
  g_split_ms = ms;
  g_split_t0 = double(plat::TickMs());
  if (m >= 0 && m <= kDebugModeMax && m != 3) g_split_mode = static_cast<DebugMode>(m);
  static int logged = 0;  // a wipe calls this every frame: log the first call and each left-mode change
  if (logged != m + 1 || f < 0 || ms > 0)
    Log("lua: PSTF_LightSplit(%.2f, %d, %.2f, %.0f ms) -> left %s, right %s", f, m, from, ms, DebugName(g_split_mode),
        DebugName(g_mode));
  logged = f < 0 ? 0 : m + 1;
  engine::LuaPushNumber(L, g_split);
  return 1;
}

// PSTF_LightDebug(mode) -> mode name. 0 lit, 1 light buffer, 2 round trip, 3 falloff, 4 off, 5 emissive,
// 6 sprites, 7 emissive raw, 8 untinted, 9 height map, 10 normals, 11 ambient occlusion (layer views).
int __cdecl LuaDebug(engine::LuaState* L) {
  const int m = static_cast<int>(engine::LuaNumberArg(L, 1, -1));
  if (m >= 0 && m <= kDebugModeMax) g_mode = static_cast<DebugMode>(m);
  Log("lua: PSTF_LightDebug(%d) -> %s", m, DebugName(g_mode));
  engine::LuaPushString(L, DebugName(g_mode));
  return 1;
}

// PSTF_LightState() -> "area=AR0202 lights=27 drawn=9 height=1 normals=1 ao=1 mode=lit frames=120 ready=1".
int __cdecl LuaState(engine::LuaState* L) {
  char b[256];
  std::snprintf(b, sizeof b, "area=%s lights=%zu drawn=%d height=%d normals=%d ao=%d key=%d mode=%s frames=%llu ready=%d",
                g_wed.empty() ? "-" : g_wed.c_str(), g_scene.lights.size(), g_drawn, g_scene.height.empty() ? 0 : 1,
                g_scene.normal.empty() ? 0 : 1, g_scene.ao.empty() ? 0 : 1, g_scene.has_key ? 1 : 0,
                DebugName(g_mode), static_cast<unsigned long long>(g_frames), g_ready ? 1 : 0);
  Log("lua: PSTF_LightState -> %s", b);
  engine::LuaPushString(L, b);
  return 1;
}

// PSTF_LightCheck(): on the next composite, read the world back before and after our pass and count
// the pixels that changed (round trip must be 0; lit must not).
int __cdecl LuaCheck(engine::LuaState* L) {
  g_check_req = true;
  g_check_done = false;
  Log("lua: PSTF_LightCheck()");
  engine::LuaPushNumber(L, 1);
  return 1;
}

// PSTF_LightCheckResult() -> done (0/1), differing pixels, total pixels.
int __cdecl LuaCheckResult(engine::LuaState* L) {
  engine::LuaPushNumber(L, g_check_done ? 1 : 0);
  engine::LuaPushNumber(L, static_cast<double>(g_check_diff));
  engine::LuaPushNumber(L, static_cast<double>(g_check_total));
  return 3;
}

// PSTF_LightCompare(): in falloff mode (3), on the next frame compare the GPU light buffer with the CPU
// model. PSTF_LightCompareResult() -> done, pixels compared, pixels lit, pixels off by > 0.02.
int __cdecl LuaCompare(engine::LuaState* L) {
  g_cmp_req = true;
  g_cmp_done = false;
  Log("lua: PSTF_LightCompare()");
  engine::LuaPushNumber(L, 1);
  return 1;
}
int __cdecl LuaCompareResult(engine::LuaState* L) {
  engine::LuaPushNumber(L, g_cmp_done ? 1 : 0);
  engine::LuaPushNumber(L, g_cmp_n);
  engine::LuaPushNumber(L, g_cmp_lit);
  engine::LuaPushNumber(L, g_cmp_bad);
  return 4;
}

// PSTF_LightFx() -> glow draws, table hits, effect lights (this frame), frames with an effect light,
// and the strongest effect light's drawn point x, y (area px; -1 without one). Logs a summary.
// PSTF_LightBloom() -> brightest bloom texel measured on the last frame with glow draws (asks for a new
// measurement on the next such frame).
int __cdecl LuaBloom(engine::LuaState* L) {
  engine::LuaPushNumber(L, g_bloom_max);
  g_bloom_req = true;
  return 1;
}

// PSTF_LightMapEdge([on[, guard]]) -> points kept off the last row or column of a 24 bit light map so far, times the map was built, its cells across
// and down, guarded. on 0 = the old way, which reads past the picture; 1 = back. Either builds this area's map again; guard 1 = with the
// picture behind a page no one may read, so that read crashes every time.
int __cdecl LuaLightMapEdge(engine::LuaState* L) {
  const int on = static_cast<int>(engine::LuaNumberArg(L, 1, -1));
  if (on >= 0) g_lm_area = 0;
  const bool guarded = engine::LuaNumberArg(L, 2, 0) != 0 && engine::LightMapBehindGuard(engine::VisibleAreaKey());
  const uint64_t moved = engine::TintEdgeGuard(on);
  Log("lua: PSTF_LightMapEdge(%d) -> %llu points moved, %d builds, %dx%d, guarded %d", on, static_cast<unsigned long long>(moved), g_lm_builds, g_lm_w, g_lm_h, guarded ? 1 : 0);
  for (double v : {double(moved), double(g_lm_builds), double(g_lm_w), double(g_lm_h), guarded ? 1.0 : 0.0}) engine::LuaPushNumber(L, v);
  return 5;
}

// PSTF_LightAtmo() -> share of the last frame's pixels the atmosphere changes (t > 0.01, every 8th
// pixel, CPU from the height map), mean t over those. Logs.
int __cdecl LuaAtmo(engine::LuaState* L) {
  const Atmosphere a;
  int n = 0, hit = 0;
  double sum = 0;
  for (int y = 0; y < g_last_vh; y += 8)
    for (int x = 0; x < g_last_vw; x += 8) {
      float mx, my;
      ToArea(g_last_vm, x + 0.5f, y + 0.5f, &mx, &my);
      const float t = AtmosphereT(a, HeightAt(g_scene.height, mx, my)) * g_set.atmosphere_strength;
      ++n;
      if (g_set.atmosphere && t > 0.01f) {
        ++hit;
        sum += t;
      }
    }
  const double share = n ? double(hit) / n : 0.0, mean = hit ? sum / hit : 0.0;
  Log("lua: PSTF_LightAtmo -> %s: %.3f of the view hazed, mean t %.3f", g_wed.c_str(), share, mean);
  engine::LuaPushNumber(L, share);
  engine::LuaPushNumber(L, mean);
  return 2;
}

// PSTF_LightAir() -> the area's fog and haze as drawn (0 = none), seconds drifted, then as measured on a frame after the last call (-1 =
// not yet): mean fog, mean haze, share of the view with fog over 5 %, mean fog on creatures, GPU ms a
// frame the air costs, sharpest light step, hard fog steps in 10000, then the volumetric fog: drawn (0 = the flat one), lights in it, those
// with a creature in the way, its GPU ms. Asks for a new measurement.
int __cdecl LuaAir(engine::LuaState* L) {
  const double v[] = {g_air.fog, g_air.haze, g_air.time, g_air_fog, g_air_haze, g_air_share, g_air_body, g_air_cost, g_air_light_step, g_air_fog_step,
                      g_volume_on ? 1.0 : 0.0, double(g_volume.lights()), double(g_volume.shadowed()), g_volume_cost};
  for (double x : v) engine::LuaPushNumber(L, x);
  Log("lua: PSTF_LightAir -> %s: fog %.2f haze %.2f at %.1f s; measured fog %.3f haze %.3f, fogged %.3f, on creatures %.3f, "
      "steps light %.0f fog %.1f in 10000; volumetric %.0f: %.0f lights, %.0f with creatures in the way, %.3f ms",
      g_wed.c_str(), v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[8], v[9], v[10], v[11], v[12], v[13]);
  g_air_req = true;
  g_air_fog = g_air_haze = g_air_share = g_air_body = g_air_cost = g_air_light_step = g_air_fog_step = g_volume_cost = -1;
  return 14;
}

// PSTF_LightAo(x, y) -> sprite AO factor at area px (x, y) with the current sprite_ao, raw ao (0..1, 1 = open or
// no map), hand area lights in this area, painted emitters drawn last frame.
// PSTF_LightAnim([i]) -> "lights=N shown=M pools=K statics=S rows=R seated=Z names=BAM xN,.." (the area animations' lights,
// seated = raised in front of the wall their flame is painted on,
// animlights.tsv); with i: "x y z radius strength on BAM" of the i-th of them.
int __cdecl LuaAnim(engine::LuaState* L) {
  const int i = static_cast<int>(engine::LuaNumberArg(L, 1, -1));
  char b[512];
  if (i >= 0 && size_t(i) < g_anim_slots.size() && g_anim_first + size_t(i) < g_scene.lights.size()) {
    const BakedLight& l = g_scene.lights[g_anim_first + size_t(i)];
    snprintf(b, sizeof b, "%.0f %.0f %.0f %.0f %.2f %d %s", l.x, l.y, l.z, l.radius, l.strength, g_anim_on[size_t(i)] ? 1 : 0,
             g_anim_bams[size_t(i)].c_str());
  } else {
    snprintf(b, sizeof b, "lights=%zu shown=%zu pools=%zu statics=%zu rows=%zu seated=%zu names=%s", g_anim_slots.size(), g_anim_shown,
             g_anim_pools, g_anim_statics, g_anim_table.size(), g_anim_seated, g_anim_names.c_str());
  }
  Log("lua: PSTF_LightAnim -> %s", b);
  engine::LuaPushString(L, b);
  return 1;
}

int __cdecl LuaAo(engine::LuaState* L) {
  const float x = float(engine::LuaNumberArg(L, 1, 0)), y = float(engine::LuaNumberArg(L, 2, 0));
  const float ao = AoAt(g_scene.ao, x, y);
  const float f = SpriteAoFactor(ao, g_set.sprite_ao);
  const float under = AoUnder(g_scene.ao, g_scene.height, x, y);
  Log("lua: PSTF_LightAo(%.0f, %.0f) -> factor %.3f ao %.3f, area lights %zu, painted %d, creature standing here %.3f", x,
      y, f, ao, g_area_added, g_painted, under);
  engine::LuaPushNumber(L, f);
  engine::LuaPushNumber(L, ao);
  engine::LuaPushNumber(L, double(g_area_added));
  engine::LuaPushNumber(L, g_painted);
  engine::LuaPushNumber(L, under);
  return 5;
}

// PSTF_LightSpriteMean() -> mean luma (0..255) of the lit creature pixels and their count, measured on the
// last frame asked for (asks again for the next frame; -1 before the first measurement).
int __cdecl LuaSpriteMean(engine::LuaState* L) {
  engine::LuaPushNumber(L, g_sprmean);
  engine::LuaPushNumber(L, double(g_sprmean_px));
  g_sprmean_req = true;
  return 2;
}

// PSTF_LightMask(ax, ay) at an area point: the sprite info and emissive capture texels under it, the
// composite's cover gate and the self-lit flag (the issue #3 gate: a self-lit creature's emissive cover is
// gated off where a creature drawn in front covers him). 12 values: info r g b a, emis r g b a, gate, self,
// bloom (0 = the capture texel is left out of the bloom source, BloomSourceGate), the AO of the creature drawn there;
// -1s when the point is outside the buffers or no frame has run.
int __cdecl LuaMask(engine::LuaState* L) {
  const float ax = float(engine::LuaNumberArg(L, 1, 0)), ay = float(engine::LuaNumberArg(L, 2, 0));
  auto& gl = g_gl;
  float ir[4] = {0.0f, -1.0f, 0.0f, 0.0f}, er[4] = {0.0f, 0.0f, 0.0f, 0.0f};
  float cao = 0.0f;
  bool ok = false;
  if (g_last_vw > 0 && g_last_vh > 0) {
    float px, py;
    ToPhys(g_last_vm, ax, ay, &px, &py);
    const int ix = int(std::floor(px)), iy = int(std::floor(py));
    const int ex = ix + g_last_vx, ey = iy + g_last_vy;
    if (ix >= 0 && iy >= 0 && ix < g_last_vw && iy < g_last_vh && ex >= 0 && ey >= 0 && ex < g_cap_w && ey < g_cap_h &&
        g_info_fbo && g_emis_fbo) {
      int prev = 0;
      gl.GetIntegerv(0x8CAA /*read framebuffer binding*/, &prev);
      gl.BindFramebuffer(0x8CA8 /*read*/, g_info_fbo);
      gl.PixelStorei(kPackAlign, 4);
      gl.ReadPixels(ix, iy, 1, 1, kRgba, kFloat, ir);
      float ab[4] = {0.0f, 0.0f, 0.0f, 0.0f};
      gl.ReadBuffer(kColorAttach0 + 1);
      gl.ReadPixels(ix, iy, 1, 1, kRgba, kFloat, ab);
      gl.ReadBuffer(kColorAttach0);
      cao = ab[0];
      gl.BindFramebuffer(0x8CA8 /*read*/, g_emis_fbo);
      gl.PixelStorei(kPackAlign, 1);
      uint8_t eb[4] = {0, 0, 0, 0};
      gl.ReadPixels(ex, ey, 1, 1, kRgba, kUByte, eb);
      for (int i = 0; i < 4; ++i) er[i] = eb[i] / 255.0f;
      gl.BindFramebuffer(0x8CA8 /*read*/, unsigned(prev));
      ok = true;
    }
  }
  const float gate = ir[1] < 0.0f || SpriteGSelfLit(ir[1]) ? 1.0f : 0.0f;
  const float self = SpriteGSelfLit(ir[1]) ? 1.0f : 0.0f;
  const float bloom = BloomSourceGate(er[3], ir[1]);
  Log("lua: PSTF_LightMask(%.0f, %.0f) -> %s; info %.3f %.3f %.3f %.3f, emis %.3f %.3f %.3f %.3f, gate %.0f self "
      "%.0f bloom %.0f creature ao %.3f",
      ax, ay, ok ? "ok" : "outside the buffers", ir[0], ir[1], ir[2], ir[3], er[0], er[1], er[2], er[3], gate, self,
      bloom, cao);
  for (int i = 0; i < 4; ++i) engine::LuaPushNumber(L, ok ? double(ir[i]) : -1.0);
  for (int i = 0; i < 4; ++i) engine::LuaPushNumber(L, ok ? double(er[i]) : -1.0);
  engine::LuaPushNumber(L, ok ? double(gate) : -1.0);
  engine::LuaPushNumber(L, ok ? double(self) : -1.0);
  engine::LuaPushNumber(L, ok ? double(bloom) : -1.0);
  engine::LuaPushNumber(L, ok ? double(cao) : -1.0);
  return 12;
}

// PSTF_LightMarkers([on]) -> mark draws before the composite, after it, copied (the last whole frame), mark px in the view and
// those that show as drawn (the last frame asked for: asks again; -1 before the first), on. The marks are the selection and hover
// circles (CGameSprite::RenderMarkers) and our movement line and target rings (gl_world UiMarkBegin). on 0 = still copied but lit
// with the floor as before (the A/B: the count of those that show drops), 1 = shown as drawn.
int __cdecl LuaMarkers(engine::LuaState* L) {
  if (engine::LuaTop(L) >= 1) g_mk_on = engine::LuaNumberArg(L, 1, 1) != 0;
  Log("lua: PSTF_LightMarkers -> %d before the composite, %d after, %d kept; %lld px, %lld shown; on %d", g_mk_last.before,
      g_mk_last.after, g_mk_last.kept, g_mk_marked, g_mk_shown, g_mk_on ? 1 : 0);
  engine::LuaPushNumber(L, g_mk_last.before);
  engine::LuaPushNumber(L, g_mk_last.after);
  engine::LuaPushNumber(L, g_mk_last.kept);
  engine::LuaPushNumber(L, double(g_mk_marked));
  engine::LuaPushNumber(L, double(g_mk_shown));
  engine::LuaPushNumber(L, g_mk_on ? 1 : 0);
  g_mk_count_req = true;
  return 6;
}

// PSTF_LightWalls() -> lights behind a wall last frame, the largest share kept off a wall's front (0..1), switch.
int __cdecl LuaWalls(engine::LuaState* L) {
  Log("lua: PSTF_LightWalls -> %d light(s) behind a wall, share %.2f, on %d", g_wall_blocked, g_wall_most,
      g_set.wall_block ? 1 : 0);
  engine::LuaPushNumber(L, g_wall_blocked);
  engine::LuaPushNumber(L, g_wall_most);
  engine::LuaPushNumber(L, g_set.wall_block ? 1 : 0);
  return 3;
}

// A [lighting] key set while the game runs (ini names and values; percents as 0..300). False = not one of them.
// PSTF_LightSet and the in-game options panel both come here.
bool SetByName(const std::string& k, double v) {
  bool ok = true;
  if (k == "atmosphere") g_set.atmosphere = v != 0;
  else if (k == "atmosphere_strength") g_set.atmosphere_strength = float(v) / 100.0f;
  else if (k == "highlight_keep") g_set.keep = float(v) / 100.0f;
  else if (k == "bloom") g_set.bloom = v != 0;
  else if (k == "bloom_strength") g_set.bloom_strength = float(v) / 100.0f;
  else if (k == "emissive") g_set.emissive = v != 0;
  else if (k == "fx_lights") g_set.fx_lights = v != 0;
  else if (k == "fx_soften") g_set.fx_soften = v != 0;
  else if (k == "untinted_fx") g_set.untinted_fx = v != 0;
  else if (k == "self_lit") g_set.self_lit = v != 0;
  else if (k == "sprite_lighting") g_set.sprite_lighting = v != 0;
  else if (k == "sprite_occlusion") g_set.sprite_occlusion = v != 0;
  else if (k == "wall_block") g_set.wall_block = v != 0;
  else if (k == "key_shadows") g_set.key_shadows = v != 0;
  else if (k == "contact_shadows") g_set.contact_shadows = v != 0;
  else if (k == "contact_shadow_strength") g_set.contact_shadow_strength = float(v) / 100.0f;
  else if (k == "contact_shadow_size") g_set.contact_shadow_size = float(v);
  else if (k == "contact_shadow_flat") g_set.contact_shadow_flat = float(v) / 100.0f;
  else if (k == "sprite_shadow_strength") g_set.sprite_shadow_strength = float(v) / 100.0f;
  else if (k == "key_shadow_length") g_set.key_shadow_length = float(v) / 100.0f;
  else if (k == "key_shadow_blur") g_set.key_shadow_blur = float(v) / 100.0f;
  else if (k == "point_shadows") g_set.point_shadows = v != 0;
  else if (k == "shadow_fill") g_set.shadow_fill = v != 0;
  else if (k == "shadow_feet") g_set.shadow_feet = v != 0;
  else if (k == "shadow_fall") g_set.shadow_fall = v != 0;
  else if (k == "shadow_jump") g_set.shadow_jump = v != 0;
  else if (k == "shadow_burning") g_set.shadow_burning = v != 0;
  else if (k == "shadow_burning_strength") g_set.shadow_burning_strength = float(v) / 100.0f;
  else if (k == "creature_shadows") g_set.creature_shadows = v != 0;
  else if (k == "fx_edge") g_fx_edge = v != 0;  // A/B only: the lit floor under faint glow
  else if (k == "fire_out") g_fire_out = v != 0;  // A/B only: 0 = burning creatures burn on when they are down
  else if (k == "crowd_coverage") g_crowd_cov = v != 0;  // A/B only: cut-outs read everyone's coverage
  else if (k == "hand_lights") g_set.hand_lights = v != 0;
  else if (k == "day_night") g_set.day_night = v != 0;
  else if (k == "night_level") g_set.dn.night_level = float(v) / 100.0f;
  else if (k == "night_light_gain") g_set.dn.night_light = float(v) / 100.0f;
  else if (k == "dusk_warmth") g_set.dn.dusk_warmth = float(v) / 100.0f;
  else if (k == "lightmap_night") g_set.dn.lightmap = float(v) / 100.0f;
  else if (k == "night_tint_luma") g_set.dn.night_luma = float(v) / 100.0f;
  else if (k == "key_shadow_strength") g_set.key_shadow_strength = float(v) / 100.0f;
  else if (k == "sprite_normal_strength") g_set.sprite_normal_strength = float(v) / 100.0f;
  else if (k == "sprite_light_gain") g_set.sprite_light_gain = float(v) / 100.0f;
  else if (k == "fx_light_gain") g_set.fx_light_gain = float(v) / 100.0f;
  else if (k == "fx_boost") g_set.fx_boost = float(v) / 100.0f;
  else if (k == "fx_fringe") g_set.fx_fringe = float(v);
  else if (k == "bloom_passes") g_set.bloom_passes = int(v);
  else if (k == "baked_lights") g_set.baked_lights = v != 0;
  else if (k == "sprite_ao") g_set.sprite_ao = float(v) / 100.0f;
  else if (k == "painted_glow") g_set.painted_glow = v != 0;
  else if (k == "painted_glow_gain") g_set.painted_glow_gain = float(v) / 100.0f;
  else if (k == "anim_lights") {
    g_set.anim_lights = v != 0;
    g_anim_area = 0;  // rebuilt on the next frame
  }
  else if (k == "area_lights") {
    g_set.area_lights = v != 0;
    g_wed.clear();  // reload the area's lights on the next frame
  }
  else if (k == "night_lamps") {
    g_set.night_lamps = v != 0;
    g_wed.clear();
  }
  else if (k == "torch_art") g_torch_art = int(v);
  else if (k == "occlusion") g_set.occlusion = v != 0;
  else if (k == "light_gain") g_set.light_gain = float(v) / 100.0f;
  else if (k == "ambient") {
    g_set.ambient = float(v) / 100.0f;
    g_ambient = Ambient(g_area_type, g_set.ambient, &g_scene, g_set.key_light);
  } else ok = atmosphere::SetByName(k, v);  // PSTF_LightSet reaches the air too
  return ok;
}

// The keys SetByName knows that the ini has (crowd_coverage is A/B only): live in the in-game options panel.
const char* const kLiveKeys[] = {
    "atmosphere", "atmosphere_strength", "bloom", "bloom_strength", "emissive", "fx_lights", "fx_soften",
    "untinted_fx", "self_lit", "sprite_lighting", "sprite_occlusion", "wall_block", "key_shadows", "contact_shadows",
    "contact_shadow_strength", "contact_shadow_size", "contact_shadow_flat", "sprite_shadow_strength",
    "key_shadow_length", "key_shadow_blur", "point_shadows", "shadow_fill", "shadow_feet", "shadow_fall",
    "shadow_jump", "shadow_burning", "shadow_burning_strength", "creature_shadows", "hand_lights", "day_night",
    "night_level", "night_light_gain", "dusk_warmth", "lightmap_night", "night_tint_luma", "key_shadow_strength",
    "sprite_normal_strength", "sprite_light_gain", "fx_boost", "fx_light_gain", "fx_fringe", "bloom_passes", "baked_lights",
    "sprite_ao", "painted_glow", "painted_glow_gain", "anim_lights", "area_lights", "night_lamps", "torch_art", "occlusion", "light_gain",
    "ambient", "highlight_keep"};

// Parts with hooks and tables of their own: in the first time one of their settings is on.
bool g_in = false;  // the lighting itself is in (Install)

bool GlowPart() {
  static bool in = false;
  if (in) return true;
  if (!engine::InstallGlowGather()) return false;
  in = true;
  std::vector<uint8_t> buf;
  const std::string path = std::string(DataDir()) + "\\assets\\vfx\\vfxauto.tsv";
  if (ReadFile(path, &buf) && ParseVfxTable(std::string(buf.begin(), buf.end()), &g_vfx))
    Log("lighting: vfx table %zu frames", g_vfx.rows.size());
  else
    Log("lighting: no vfx table at %s: glow draws give no light (tools/vfxscan.py run)", path.c_str());
  const std::string mod_path = std::string(DataDir()) + "\\assets\\vfx\\vfxmod.tsv";
  if (ReadFile(mod_path, &buf) && ParseVfxTable(std::string(buf.begin(), buf.end()), &g_vfx_mod))
    Log("lighting: mod vfx table %zu frames", g_vfx_mod.rows.size());
  return true;
}

void SpritePart() {
  static bool in = false;
  if (in) return;
  in = true;
  auto scan = [](const char* dir, std::vector<uint64_t>* names) {
    for (const std::wstring& w : plat::FileNames(std::string(DataDir()) + "\\assets\\sprites\\" + dir, L"", L".DEP")) {
      const std::string n = std::filesystem::path(w).string();
      const size_t dot = n.find('.');
      if (dot <= 8) names->push_back(PackResRef(n.substr(0, dot).c_str()));
    }
    std::sort(names->begin(), names->end());
  };
  scan("depth", &g_dep_names);
  scan("body", &g_body_names);
  engine::SetSpriteCallbacks(&SpriteWant, &CovBegin, &CovEnd);
  Log("lighting: sprite buffer on, %zu sprite depth files, %zu bodies of burning creatures (shadow_burning=%d)",
      g_dep_names.size(), g_body_names.size(), g_set.shadow_burning ? 1 : 0);
}

size_t g_bam_shadow_rows = 0;  // rows of bamshadow.tsv
bool g_bam_hidden = false;     // the engine's blobs are off

// Our shadows replace the blobs painted into the creatures' BAMs: hidden only while the lighting runs.
void BamShadows() {
  const bool hide = g_run && !g_set.bam_shadows;
  if (!hide) {
    engine::ShowBamShadows();
    g_bam_hidden = false;
    return;
  }
  if (g_bam_hidden) return;
  g_bam_hidden = engine::HideBamShadows();
  Log(g_bam_hidden ? "lighting: BAM contact shadows hidden (bam_shadows=0)"
                   : "lighting: BAM shadow sites do not match: engine blobs stay");
  std::vector<uint8_t> buf;
  if (g_bam_hidden && !g_bam_shadow_rows && ReadFile(std::string(DataDir()) + "\\assets\\sprites\\bamshadow.tsv", &buf)) {
    auto table = ParseBamShadows(std::string(buf.begin(), buf.end()));
    const size_t n = table.size();
    const bool ok = engine::SetBamShadowTable(std::move(table));
    g_bam_shadow_rows = ok ? n : 0;
    Log("lighting: %zu creature BAMs with a shadow of their own entry (bamshadow.tsv)%s", n, ok ? "" : ": palette site does not match, off");
  }
}

void LiveSet(std::string_view id, int value) {
  const std::string k(id.substr(id.find('.') + 1));
  if (g_in && value && (k == "emissive" || k == "bloom" || k == "fx_lights") && !GlowPart()) return LiveFailed();
  if (g_in && value && k == "sprite_lighting") SpritePart();
  SetByName(k, double(value));
  Log("lighting: %s = %d from the options panel", k.c_str(), value);
}

// PSTF_LightSet(name, value) -> 1 if known: runtime toggles for A/B tests.
int __cdecl LuaSet(engine::LuaState* L) {
  const std::string k = engine::LuaStringArg(L, 1);
  const double v = engine::LuaNumberArg(L, 2, 0);
  const bool ok = SetByName(k, v);
  Log("lua: PSTF_LightSet(%s, %g) -> %d", k.c_str(), v, ok ? 1 : 0);
  engine::LuaPushNumber(L, ok ? 1 : 0);
  return 1;
}

// PSTF_LightTrace(prefix): log how cells whose resref starts with prefix are drawn (path, flags).
int __cdecl LuaTrace(engine::LuaState* L) {
  const std::string p = engine::LuaStringArg(L, 1);
  engine::TraceDraws(p.c_str());
  engine::LuaPushNumber(L, 1);
  return 1;
}

// PSTF_LightCoverage() -> last measured capture coverage (lit capture px / frame-rect px; -1 none yet) and
// asks for a new measurement. A per-pixel capture stays well below 1; the old rect mask was exactly 1.
int __cdecl LuaCoverage(engine::LuaState* L) {
  engine::LuaPushNumber(L, g_cov);
  engine::LuaPushNumber(L, static_cast<double>(g_cap_draws));
  g_cov_req = true;
  return 2;
}

int __cdecl LuaFx(engine::LuaState* L) {
  float lx = -1, ly = -1;
  if (!g_last_fx.empty()) {
    lx = g_last_fx[0].x;
    ly = g_last_fx[0].y - g_last_fx[0].z;
  }
  uint64_t rt = 0, rtw = 0, r3 = 0;
  uint32_t fl = 0;
  engine::GlowStats(&rt, &rtw, &r3, &fl);
  static int calls = 0;
  if (g_fx_glows > 0 || ++calls % 50 == 1)
  Log("lua: PSTF_LightFx -> glows %d hits %d lights %d frames %llu dropped %d top %.0f,%.0f (RenderTexture %llu, in "
      "world %llu, Render3d %llu, flags %08X)",
      g_fx_glows, g_fx_hits, g_fx_lights, static_cast<unsigned long long>(g_fx_frames_with_light),
      engine::GlowDrawsDropped(), lx, ly, static_cast<unsigned long long>(rt), static_cast<unsigned long long>(rtw),
      static_cast<unsigned long long>(r3), fl);
  engine::LuaPushNumber(L, g_fx_glows);
  engine::LuaPushNumber(L, g_fx_hits);
  engine::LuaPushNumber(L, g_fx_lights);
  engine::LuaPushNumber(L, static_cast<double>(g_fx_frames_with_light));
  engine::LuaPushNumber(L, lx);
  engine::LuaPushNumber(L, ly);
  engine::LuaPushNumber(L, g_hand_lights);
  engine::LuaPushNumber(L, g_buff_lights);
  return 8;
}

// PSTF_LightBamShadow() -> creature BAMs in bamshadow.tsv (0 = not loaded or off), draws whose palette was put right.
int __cdecl LuaBamShadow(engine::LuaState* L) {
  const uint64_t d = engine::BamShadowDraws();
  Log("lua: PSTF_LightBamShadow -> %zu rows, %llu draws", g_bam_shadow_rows, static_cast<unsigned long long>(d));
  engine::LuaPushNumber(L, double(g_bam_shadow_rows));
  engine::LuaPushNumber(L, double(d));
  return 2;
}

// PSTF_LightFxCells() -> FX-surface blits, pure-effect blits, softened draws, cells (session totals), and
// the last frame's FX-surface cell draws as "RES cycle/frame anchor x,y rect w x h pure;..." (area px).
int __cdecl LuaFxCells(engine::LuaState* L) {
  uint64_t blits = 0, pure = 0, soft = 0, cells = 0;
  engine::FxSurfaceStats(&blits, &pure, &soft, &cells);
  const float ox = g_last_ox, oy = g_last_oy;
  int n = 0;
  const engine::EngineGlowDraw* d = engine::GlowDraws(&n);
  std::string list;
  char buf[128];
  for (int i = 0; i < n && list.size() < 900; ++i) {
    if (!d[i].from_fx) continue;
    snprintf(buf, sizeof buf, "%s %u/%u anchor %.0f,%.0f rect %dx%d pure %d;", d[i].resref, d[i].cycle, d[i].frame,
             d[i].anchor_x + ox, d[i].anchor_y + oy, d[i].w, d[i].h, d[i].pure);
    list += buf;
  }
  Log("lua: PSTF_LightFxCells -> blits %llu pure %llu softened %llu cells %llu | %s",
      static_cast<unsigned long long>(blits), static_cast<unsigned long long>(pure),
      static_cast<unsigned long long>(soft), static_cast<unsigned long long>(cells), list.c_str());
  engine::LuaPushNumber(L, double(blits));
  engine::LuaPushNumber(L, double(pure));
  engine::LuaPushNumber(L, double(soft));
  engine::LuaPushNumber(L, double(cells));
  engine::LuaPushString(L, list.c_str());
  return 5;
}

// PSTF_LightCreatureTrace(frames) starts a per-drawn-frame trace of the (first) creature light; with no
// argument -> samples, moving samples, holds (a moving light that did not move this frame), largest step px,
// largest step px of the creature's sprite draw anchor.
int __cdecl LuaCreatureTrace(engine::LuaState* L) {
  const int frames = int(engine::LuaNumberArg(L, 1, 0));
  if (frames > 0) {
    g_cl_trace.clear();
    g_cl_trace_anchor.clear();
    g_cl_trace_left = std::min(frames, 2000);
    Log("lua: PSTF_LightCreatureTrace(%d) started", frames);
    engine::LuaPushNumber(L, 1);
    return 1;
  }
  int moving = 0, holds = 0;
  float big = 0;
  const auto& v = g_cl_trace;
  for (size_t i = 1; i + 1 < v.size(); ++i) {
    const float d0 = std::hypot(v[i].first - v[i - 1].first, v[i].second - v[i - 1].second);
    const float span = std::hypot(v[i + 1].first - v[i - 1].first, v[i + 1].second - v[i - 1].second);
    big = std::max(big, d0);
    if (span < 0.5f) continue;  // standing still around this frame
    ++moving;
    if (d0 < 0.25f || std::hypot(v[i + 1].first - v[i].first, v[i + 1].second - v[i].second) < 0.25f) ++holds;
  }
  float big_anchor = 0;
  const auto& a = g_cl_trace_anchor;
  for (size_t i = 1; i < a.size(); ++i)
    big_anchor = std::max(big_anchor, std::hypot(a[i].first - a[i - 1].first, a[i].second - a[i - 1].second));
  Log("lua: PSTF_LightCreatureTrace -> samples %zu moving %d holds %d largest step %.2f (sprite anchor %.2f)", v.size(),
      moving, holds, big, big_anchor);
  engine::LuaPushNumber(L, double(v.size()));
  engine::LuaPushNumber(L, moving);
  engine::LuaPushNumber(L, holds);
  engine::LuaPushNumber(L, big);
  engine::LuaPushNumber(L, big_anchor);
  return 5;
}

// PSTF_LightGlobal() -> the engine's global lighting of the visible area: tod tint, applied tint (0xBBGGRR),
// day/night flag (1/0). Logs.
int __cdecl LuaGlobal(engine::LuaState* L) {
  engine::GlobalLight g;
  const bool ok = engine::AreaGlobalLight(g_last_area, &g);
  Log("lua: PSTF_LightGlobal -> %s tod %06X weather %06X add %06X applied %06X daynight %d", ok ? "ok" : "none", g.tod,
      g.weather, g.add, g.applied, g.day_night ? 1 : 0);
  engine::LuaPushNumber(L, double(g.tod));
  engine::LuaPushNumber(L, double(g.applied));
  engine::LuaPushNumber(L, g.day_night ? 1 : 0);
  return 3;
}

// PSTF_LightCreatures([prefix]) -> creature bodies and weapon layers with that resref prefix in the last frame's
// sprite list. 0 bodies for a creature in view = it was not captured, so it is not lit and has no shadow.
int __cdecl LuaCreatures(engine::LuaState* L) {
  const std::string prefix = engine::LuaStringArg(L, 1);
  int n = 0, bodies = 0, layers = 0;
  float ox = 0, oy = 0;
  const engine::EngineSpriteDraw* d = engine::SpriteDrawsSnapshot(&n, &ox, &oy);
  for (int i = 0; i < n; ++i)
    if (!strncmp(d[i].resref, prefix.c_str(), prefix.size())) ++(d[i].layer ? layers : bodies);
  Log("lua: PSTF_LightCreatures(%s) -> bodies %d layers %d (of %d)", prefix.c_str(), bodies, layers, n);
  engine::LuaPushNumber(L, bodies);
  engine::LuaPushNumber(L, layers);
  return 2;
}

// PSTF_LightShadows() -> contact shadows drawn last frame, BAM blobs hidden (1/0), shadow buffer used (1/0),
// the last creature light's x, y (area px) and red channel (-1 without one), key shadows drawn last frame,
// point lights that cast creature shadows and how many shadows they drew (point_shadows), burning creatures whose
// body cast last frame (shadow_burning), creatures of air drawn without a shadow last frame.
int __cdecl LuaShadows(engine::LuaState* L) {
  Log("lua: PSTF_LightShadows -> contact %d key shadows %d bam_hidden %d buffer %d (key line %d), point lights "
      "with creature shadows %d (%d shadows), burning bodies %d, air %d", g_contact_drawn, g_key_drawn, g_bam_hidden ? 1 : 0,
      g_shadow_drawn ? 1 : 0, g_scene.has_key ? 1 : 0, g_lshadow_lights, g_lshadow_casts, g_body_casts, g_airy);
  engine::LuaPushNumber(L, g_contact_drawn);
  engine::LuaPushNumber(L, g_bam_hidden ? 1 : 0);
  engine::LuaPushNumber(L, g_shadow_drawn ? 1 : 0);
  engine::LuaPushNumber(L, g_cl_x);
  engine::LuaPushNumber(L, g_cl_y);
  engine::LuaPushNumber(L, g_cl_r);
  {  // why no point-light shadows: the casters and the baked light reaching nearest into one
    float best = 1e9f, bz = 0, br = 0;
    for (const Caster& c : g_casters)
      for (const BakedLight& l : g_scene.lights) {
        const float dx = c.ax - l.x, dy = (c.feet - l.y) / 0.72f;
        const float d = std::sqrt(dx * dx + dy * dy + l.z * l.z);
        if (l.radius > 0 && d / l.radius < best) best = d / l.radius, bz = l.z, br = l.radius;
      }
    Log("lighting: shadows: %d casters, %zu baked lights, nearest light at %.2f of its radius %.0f (height %.0f), "
        "point_shadows %d sprite_occlusion %d", int(g_casters.size()), g_scene.lights.size(), best, br, bz,
        g_set.point_shadows ? 1 : 0, g_set.sprite_occlusion ? 1 : 0);
  }
  engine::LuaPushNumber(L, g_key_drawn);
  engine::LuaPushNumber(L, g_lshadow_lights);
  engine::LuaPushNumber(L, g_lshadow_casts);
  engine::LuaPushNumber(L, g_body_casts);
  engine::LuaPushNumber(L, g_airy);
  return 11;
}

// PSTF_LightAt(i) -> baked light i of the area: x, y (ground, area px), height, radius (-1 past the end),
// and the count. Tests walk a creature into a light's reach with it.
int __cdecl LuaLightAt(engine::LuaState* L) {
  const int i = int(engine::LuaNumberArg(L, 1, -1));
  const bool ok = i >= 0 && size_t(i) < g_scene.lights.size();
  const BakedLight l = ok ? g_scene.lights[size_t(i)] : BakedLight{};
  Log("lua: PSTF_LightAt(%d) -> %.0f,%.0f height %.0f radius %.0f of %zu", i, l.x, l.y, l.z, ok ? l.radius : -1.0f,
      g_scene.lights.size());
  engine::LuaPushNumber(L, l.x);
  engine::LuaPushNumber(L, l.y);
  engine::LuaPushNumber(L, l.z);
  engine::LuaPushNumber(L, ok ? l.radius : -1.0f);
  engine::LuaPushNumber(L, double(g_scene.lights.size()));
  return 5;
}

// PSTF_LightSprites() -> creature draws seen, with a depth frame, drawn into the sprite buffer, frames
// with a valid sprite buffer, mean LM luma of the drawn ones, depth files known. Logs (also depth files read ahead / on the game thread).
int __cdecl LuaSprites(engine::LuaState* L) {
  const float lm = g_spr_depth ? g_spr_lm_sum / float(g_spr_depth) : -1.0f;
  Log("lua: PSTF_LightSprites -> seen %d depth %d drawn %d frames %llu lm %.3f (depth files %zu, loaded %zu = %zu MB, "
      "read ahead %llu, on the game thread %llu, textures %zu, coverage %dx%d)",
      g_spr_seen, g_spr_depth, g_spr_drawn, static_cast<unsigned long long>(g_spr_frames), lm, g_dep_names.size(),
      g_deps.size(), g_dep_bytes >> 20, static_cast<unsigned long long>(g_deps_ahead + g_deps_preloaded),
      static_cast<unsigned long long>(g_deps_sync), g_dep_tex.size(), g_cov_w, g_cov_h);
  engine::LuaPushNumber(L, g_spr_seen);
  engine::LuaPushNumber(L, g_spr_depth);
  engine::LuaPushNumber(L, g_spr_drawn);
  engine::LuaPushNumber(L, double(g_spr_frames));
  engine::LuaPushNumber(L, lm);
  engine::LuaPushNumber(L, double(g_dep_names.size()));
  return 6;
}

// PSTF_LightSpriteCheck() -> last measured sprite-buffer px, coverage px, both, floor shadow darkness sum
// (light-buffer px; -1 = none yet), places where feet touch the floor and how many of them have a shadow there
// (key shadows; hovering creatures and raised ground left out); asks for a new measurement on the next frame with creatures.
int __cdecl LuaSpriteCheck(engine::LuaState* L) {
  engine::LuaPushNumber(L, double(g_spr_info_px));
  engine::LuaPushNumber(L, double(g_spr_cov_px));
  engine::LuaPushNumber(L, double(g_spr_both_px));
  engine::LuaPushNumber(L, g_shadow_sum);
  engine::LuaPushNumber(L, g_feet_seen);
  engine::LuaPushNumber(L, g_feet_shadowed);
  g_spr_check_req = true;
  return 6;
}

// PSTF_LightFall(x, y) -> of the creature drawn nearest to (x, y): how far down it is (0..1, -1 = none within 40 px)
// and how far its key shadow reaches from its body (px, from the middle of its frame's top edge), how many px its feet
// are off the floor (shadow_jump), and how far its lowest point's shadow is from that point (px; 0 = standing on it).
// PSTF_LightFire(id) -> how much of its light a burning creature gives now (0..1, -1 = none here), its last draw glowed 1|0.
int __cdecl LuaFire(engine::LuaState* L) {
  const int id = int(engine::LuaNumberArg(L, 1, 0));
  float fire = -1;
  int self = -1;
  for (const Burning& b : g_burning)
    if (b.id == id) fire = b.fire, self = b.self_lit;
  engine::LuaPushNumber(L, fire);
  engine::LuaPushNumber(L, self);
  return 2;
}

int __cdecl LuaFall(engine::LuaState* L) {
  const float x = float(engine::LuaNumberArg(L, 1, 0)), y = float(engine::LuaNumberArg(L, 2, 0));
  const Caster* best = nullptr;
  float bd = 40.0f;
  for (const Caster& c : g_casters) {
    const float d = std::hypot(c.ax - x, c.feet - y);
    if (d < bd) bd = d, best = &c;
  }
  float reach = -1.0f, gap = -1.0f;
  if (best && best->ground) {
    const ShadowFrame f = KeyShadowFrame(g_scene.key_dir[0], g_scene.key_dir[1], g_set.key_shadow_length);
    const GroundLine& g = *best->ground;
    const float u = best->left + 0.5f * best->w - best->ax, z = best->feet - best->top;
    float px = 0, py = 0;
    ShadowPoint(f, u, z, z - g.At(0.5f * best->w), g.fade, best->stand, &px, &py, best->lie, best->lift);
    reach = std::hypot(px - u, py + z);
    const size_t c = size_t(std::max_element(g.y.begin(), g.y.end()) - g.y.begin());
    const float cu = best->left + (best->mirror ? best->w - float(c) - 0.5f : float(c) + 0.5f) - best->ax;
    const float cz = z - g.y[c];
    ShadowPoint(f, cu, cz, cz, g.fade, best->stand, &px, &py, best->lie, best->lift);
    gap = std::hypot(px - cu, py + cz);
  }
  engine::LuaPushNumber(L, best ? best->lie : -1.0);
  engine::LuaPushNumber(L, reach);
  engine::LuaPushNumber(L, best ? best->lift : -1.0);
  engine::LuaPushNumber(L, gap);
  return 4;
}

// PSTF_LightShot(path) -> "" or the error: saves the last presented frame (half-size BMP).
int __cdecl LuaShot(engine::LuaState* L) {
  const std::string path = engine::LuaStringArg(L, 1);
  const std::string err = SaveScreenshot(path, engine::LuaNumberArg(L, 2, 0) != 0);  // 1 = full size
  Log("lua: PSTF_LightShot(%s) -> %s (read fbo was %d)", path.c_str(), err.empty() ? "ok" : err.c_str(),
      g_last_read_fbo);
  engine::LuaPushString(L, err.c_str());
  return 1;
}

}  // namespace

namespace {

// At the start, or when the options panel switches the lighting on: reads the settings, puts the hooks in. False = it cannot run.
bool Install(const IniMap& ini) {
  if (g_in) return true;
  const std::string area_dir = std::string(DataDir()) + "\\assets\\lighting";
  // Same count as the options window's warning (core/install_check).
  const size_t areas = CountBakedAreas(std::wstring(area_dir.begin(), area_dir.end()));
  if (StartDecision(true, areas) != Start::On) {
    Log("lighting: off, no baked areas in %s (dynamic lighting needs the lighting files from Nexus Mods)", area_dir.c_str());
    return false;
  }
  Log("lighting: %zu baked areas in the assets", areas);
  auto pct = [&](const char* key, int def, int lo, int hi) {
    return std::max(lo, std::min(hi, IniInt(ini, key, def))) / 100.0f;
  };
  g_set.baked_lights = IniBool(ini, "lighting.baked_lights", true);
  g_set.height_map = IniBool(ini, "lighting.height_map", true);
  g_set.occlusion = IniBool(ini, "lighting.occlusion", true);
  g_set.occlusion_steps = std::max(4, std::min(32, IniInt(ini, "lighting.occlusion_steps", 16)));
  g_set.area_normals = IniBool(ini, "lighting.area_normals", true);
  g_set.key_light = IniBool(ini, "lighting.key_light", true);
  g_set.light_gain = pct("lighting.light_gain", 100, 0, 200);
  g_set.ambient = pct("lighting.ambient", 100, 0, 200);
  g_set.normal_strength = pct("lighting.normal_strength", 80, 0, 100);
  g_set.max_light = pct("lighting.max_light", 125, 100, 300);
  g_set.keep = pct("lighting.highlight_keep", 0, 0, 100);
  g_set.emissive = IniBool(ini, "lighting.emissive", true);
  g_set.emissive_keep = pct("lighting.emissive_keep", 80, 0, 100);
  g_set.bloom = IniBool(ini, "lighting.bloom", true);
  g_set.bloom_strength = pct("lighting.bloom_strength", 25, 0, 200);
  g_set.bloom_threshold = pct("lighting.bloom_threshold", 45, 0, 100);
  g_set.fx_lights = IniBool(ini, "lighting.fx_lights", true);
  g_set.fx_soften = IniBool(ini, "lighting.fx_soften", false);
  g_set.untinted_fx = IniBool(ini, "lighting.untinted_fx", true);
  g_set.self_lit = IniBool(ini, "lighting.self_lit", true);
  g_set.sprite_lighting = IniBool(ini, "lighting.sprite_lighting", true);
  g_set.sprite_occlusion = IniBool(ini, "lighting.sprite_occlusion", true);
  g_set.wall_block = IniBool(ini, "lighting.wall_block", true);
  g_set.key_shadows = IniBool(ini, "lighting.key_shadows", true);
  g_set.sprite_normal_strength = pct("lighting.sprite_normal_strength", 60, 0, 200);
  g_set.sprite_light_gain = pct("lighting.sprite_light_gain", 100, 0, 300);
  g_set.key_shadow_strength = pct("lighting.key_shadow_strength", 60, 0, 100);
  g_set.key_shadow_length = pct("lighting.key_shadow_length", 95, 20, 200);
  g_set.key_shadow_blur = pct("lighting.key_shadow_blur", 100, 0, 300);
  g_set.point_shadows = IniBool(ini, "lighting.point_shadows", true);
  g_set.shadow_fill = IniBool(ini, "lighting.shadow_fill", true);
  g_set.shadow_feet = IniBool(ini, "lighting.shadow_feet", true);
  g_set.shadow_fall = IniBool(ini, "lighting.shadow_fall", true);
  g_set.shadow_jump = IniBool(ini, "lighting.shadow_jump", true);
  g_set.shadow_burning = IniBool(ini, "lighting.shadow_burning", true);
  g_set.shadow_burning_strength = pct("lighting.shadow_burning_strength", 70, 0, 100);
  g_set.creature_shadows = IniBool(ini, "lighting.creature_shadows", false);
  g_set.contact_shadows = IniBool(ini, "lighting.contact_shadows", true);
  g_set.contact_shadow_strength = pct("lighting.contact_shadow_strength", 45, 0, 100);
  g_set.contact_shadow_size = float(std::max(0, std::min(120, IniInt(ini, "lighting.contact_shadow_size", 18))));
  g_set.contact_shadow_flat = pct("lighting.contact_shadow_flat", 50, 20, 100);
  g_set.sprite_shadow_strength = pct("lighting.sprite_shadow_strength", 75, 0, 100);
  g_set.bam_shadows = IniBool(ini, "lighting.bam_shadows", false);
  g_set.day_night = IniBool(ini, "lighting.day_night", true);
  g_set.dn.night_level = pct("lighting.night_level", 45, 5, 100);
  g_set.dn.night_light = pct("lighting.night_light_gain", 150, 100, 400);
  g_set.dn.dusk_warmth = pct("lighting.dusk_warmth", 35, 0, 100);
  g_set.dn.lightmap = pct("lighting.lightmap_night", 60, 0, 200);
  g_set.dn.night_luma = pct("lighting.night_tint_luma", 43, 5, 95);
  g_set.budget = std::max(1, std::min(256, IniInt(ini, "lighting.light_budget", 64)));
  g_set.fx_boost = pct("lighting.fx_boost", 5, 0, 200);
  g_set.fx_light_saturation = pct("lighting.fx_light_saturation", 160, 0, 300);
  g_set.fx_fringe = float(std::max(0, std::min(8, IniInt(ini, "lighting.fx_fringe", 2))));
  g_set.bloom_passes = std::max(1, std::min(3, IniInt(ini, "lighting.bloom_passes", 2)));
  g_set.fx_light_gain = pct("lighting.fx_light_gain", 100, 0, 300);
  g_set.fx_budget = std::max(0, std::min(64, IniInt(ini, "lighting.fx_budget", 24)));
  g_set.atmosphere = IniBool(ini, "lighting.atmosphere", true);
  g_set.hand_lights = IniBool(ini, "lighting.hand_lights", true);
  g_set.hand_light_gain = pct("lighting.hand_light_gain", 150, 0, 300);
  g_set.buff_lights = IniBool(ini, "lighting.buff_lights", true);
  g_set.buff_light_gain = pct("lighting.buff_light_gain", 70, 0, 300);
  g_set.weapon_glow_gain = pct("lighting.weapon_glow_gain", 30, 0, 300);
  g_set.weapon_glow_radius = float(IniInt(ini, "lighting.weapon_glow_radius", 70));
  g_set.atmosphere_strength = pct("lighting.atmosphere_strength", 100, 0, 300);
  g_set.sprite_ao = pct("lighting.sprite_ao", 60, 0, 100);
  g_set.painted_glow = IniBool(ini, "lighting.painted_glow", true);
  g_set.painted_glow_gain = pct("lighting.painted_glow_gain", 100, 0, 300);
  g_set.painted_core = pct("lighting.painted_glow_size", 20, 5, 50);
  g_set.area_lights = IniBool(ini, "lighting.area_lights", true);
  g_set.night_lamps = IniBool(ini, "lighting.night_lamps", false);
  g_torch_art = IniInt(ini, "lighting.torch_art", 0);
  g_set.anim_lights = IniBool(ini, "lighting.anim_lights", true);
  int dbg = IniInt(ini, "lighting.debug", 0);
  if (const char* e = std::getenv("PSTF_LIGHT_DEBUG")) dbg = std::atoi(e);
  if (dbg >= 0 && dbg <= kDebugModeMax) g_mode = static_cast<DebugMode>(dbg);

  if (!engine::InstallWorldComposite(&Composite) || !engine::InstallWorldPreDraw(&PreDraw)) {
    Log("lighting: off, world pass sites do not match");
    return false;
  }
  g_in = true;
  if (!engine::AddFileLoadListener(&OnLightingFileLoad))
    Log("lighting: dimmServiceFromFile differs from the manifest: area maps are read in the area's first frame");
  // Phase 4: glow draws need the sprite hooks; without them the rest still runs.
  const bool want_glow = g_set.emissive || g_set.bloom || g_set.fx_lights;
  const bool glow_ok = want_glow && GlowPart();
  if (want_glow && !glow_ok) {
    Log("lighting: glow hooks do not match: no emissive, bloom or effect lights");
    g_set.emissive = g_set.bloom = g_set.fx_lights = false;
  }
  {
    std::vector<uint8_t> buf;
    const std::string path = std::string(DataDir()) + "\\assets\\vfx\\vfxemit.txt";
    if (ReadFile(path, &buf)) g_emit_names = ParseEmitList(std::string(buf.begin(), buf.end()));
    Log("lighting: %zu effect BAMs emit besides the additive draws", g_emit_names.size());
  }
  {
    std::vector<uint8_t> buf;
    const std::string path = std::string(DataDir()) + "\\assets\\vfx\\vfxlight.tsv";
    if (ReadFile(path, &buf)) {
      const std::string text(buf.begin(), buf.end());
      g_hand = ParseHandLights(text);
      g_shadowless = ParseShadowless(text);
    }
    size_t creature = 0;
    for (const HandLight& h : g_hand) creature += h.anim >= 0 ? 1 : 0;
    g_has_creature_lights = creature > 0;
    Log("lighting: %zu hand lights, %zu of them creature lights, %zu shadowless patterns (vfxlight.tsv)", g_hand.size(),
        creature, g_shadowless.size());
    const std::string fpath = std::string(DataDir()) + "\\assets\\vfx\\fireframes.tsv";
    if (ReadFile(fpath, &buf)) g_fire_frames = ParseFireFrames(std::string(buf.begin(), buf.end()));
    Log("lighting: %zu animation cycles in which a burning creature's fire goes down (fireframes.tsv)", g_fire_frames.size());
    const std::string gpath = std::string(DataDir()) + "\\assets\\vfx\\vfxglow.tsv";
    if (ReadFile(gpath, &buf)) g_glow_over = ParseGlowOverrides(std::string(buf.begin(), buf.end()));
    Log("lighting: %zu glow overrides (vfxglow.tsv)", g_glow_over.size());
  }
  {
    std::vector<uint8_t> buf;
    const std::string path = std::string(DataDir()) + "\\assets\\lighting\\arealights.tsv";
    if (ReadFile(path, &buf)) g_area_lights = ParseAreaLights(std::string(buf.begin(), buf.end()));
    Log("lighting: %zu hand area lights (arealights.tsv)", g_area_lights.size());
    buf.clear();
    if (ReadFile(std::string(DataDir()) + "\\assets\\lighting\\nightlamps.tsv", &buf)) g_lamp_table = ParseLampProps(std::string(buf.begin(), buf.end()));
    buf.clear();
    if (!g_lamp_table.empty() && (!ReadFile(std::string(DataDir()) + "\\assets\\lighting\\nightlamps.bin", &buf) || !UnpackFile(&buf) ||
                                  !ReadMap(buf.data(), buf.size(), "NLA1", 4, g_lamp_atlas)))
      Log("lighting: assets\\lighting\\nightlamps.bin missing or bad: torches and fires at night light the ground but are not drawn");
    Log("lighting: %zu torches and fires at night (nightlamps.tsv)", g_lamp_table.size());
  buf.clear();
  if (ReadFile(std::string(DataDir()) + "\\assets\\lighting\\animlights.tsv", &buf)) g_anim_table = ParseAnimLights(std::string(buf.begin(), buf.end()));
  size_t lit_rows = 0;
  for (const AnimLightRow& a : g_anim_table) lit_rows += a.lit ? 1 : 0;
  Log("lighting: %zu area animations in animlights.tsv, %zu of them lights%s", g_anim_table.size(), lit_rows,
      g_set.anim_lights ? "" : " (anim_lights off)");
  }
  engine::SetEmissiveCallbacks(&EmitDecision, &CaptureBegin, &CaptureEnd);
  engine::SetFxMaskCallbacks(&FxMaskBegin, &FxMaskEnd);
  engine::SetUiMarkCallbacks(&MarkBegin, &MarkEnd);
  if (!engine::InstallMarkerHook()) Log("lighting: the selection circles' draw differs; they stay lit with the floor");
  if (g_set.sprite_lighting) SpritePart();
  dev::AddLuaFunction("PSTF_LightDebug", &LuaDebug);
  dev::AddLuaFunction("PSTF_LightSplit", &LuaSplit);
  dev::AddLuaFunction("PSTF_LightState", &LuaState);
  dev::AddLuaFunction("PSTF_LightCheck", &LuaCheck);
  dev::AddLuaFunction("PSTF_LightCheckResult", &LuaCheckResult);
  dev::AddLuaFunction("PSTF_LightShot", &LuaShot);
  dev::AddLuaFunction("PSTF_LightCompare", &LuaCompare);
  dev::AddLuaFunction("PSTF_LightCompareResult", &LuaCompareResult);
  dev::AddLuaFunction("PSTF_LightFx", &LuaFx);
  dev::AddLuaFunction("PSTF_LightFxCells", &LuaFxCells);
  dev::AddLuaFunction("PSTF_LightBamShadow", &LuaBamShadow);
  dev::AddLuaFunction("PSTF_LightSprites", &LuaSprites);
  dev::AddLuaFunction("PSTF_LightCreatures", &LuaCreatures);
  dev::AddLuaFunction("PSTF_LightShadows", &LuaShadows);
  dev::AddLuaFunction("PSTF_LightAt", &LuaLightAt);
  dev::AddLuaFunction("PSTF_LightGlobal", &LuaGlobal);
  dev::AddLuaFunction("PSTF_LightCreatureTrace", &LuaCreatureTrace);
  dev::AddLuaFunction("PSTF_LightSpriteCheck", &LuaSpriteCheck);
  dev::AddLuaFunction("PSTF_LightFall", &LuaFall);
  dev::AddLuaFunction("PSTF_LightFire", &LuaFire);
  dev::AddLuaFunction("PSTF_LightBloom", &LuaBloom);
  dev::AddLuaFunction("PSTF_LightAtmo", &LuaAtmo);
  dev::AddLuaFunction("PSTF_LightAir", &LuaAir);
  dev::AddLuaFunction("PSTF_LightSet", &LuaSet);
  dev::AddLuaFunction("PSTF_LightAo", &LuaAo);
  dev::AddLuaFunction("PSTF_LightMapEdge", &LuaLightMapEdge);
  dev::AddLuaFunction("PSTF_LightWalls", &LuaWalls);
  dev::AddLuaFunction("PSTF_LightAnim", &LuaAnim);
  dev::AddLuaFunction("PSTF_LightSpriteMean", &LuaSpriteMean);
  dev::AddLuaFunction("PSTF_LightMask", &LuaMask);
  dev::AddLuaFunction("PSTF_LightMarkers", &LuaMarkers);
  dev::AddLuaFunction("PSTF_LightTrace", &LuaTrace);
  dev::AddLuaFunction("PSTF_LightCoverage", &LuaCoverage);
  Log("lighting: installed (mode %s, gain %.2f, ambient %.2f, occlusion %d x%d, normals %d)", DebugName(g_mode),
      g_set.light_gain, g_set.ambient, g_set.occlusion ? 1 : 0, g_set.occlusion_steps, g_set.area_normals ? 1 : 0);
  return true;
}

void Run(bool on) {
  g_run = on;
  g_wed.clear();  // the area's maps and lights are loaded in the next frame
  g_anim_area = 0;
  BamShadows();
}

void LiveEnabled(std::string_view, int v) {
  if (v && !Install(ConfigOnDisk())) return LiveFailed();
  Run(v != 0);
  Log("lighting: %s from the options panel", v ? "on" : "off");
}

void LiveBamShadows(std::string_view, int v) {
  g_set.bam_shadows = v != 0;
  BamShadows();
  Log("lighting: bam_shadows = %d from the options panel", v);
}

}  // namespace

void InstallLighting(const IniMap& ini) {
  if (!IniBool(ini, "lighting.enabled", true)) Log("lighting: disabled in ini");
  else if (Install(ini)) Run(true);
  RegisterLive("lighting.enabled", &LiveEnabled);
  RegisterLive("lighting.bam_shadows", &LiveBamShadows);
  for (const char* k : kLiveKeys) RegisterLive((std::string("lighting.") + k).c_str(), &LiveSet);
}

void PreloadDepth(const std::vector<std::string>& codes) {
  if (g_dep_names.empty() || codes.empty()) return;
  g_max_deps = 1024;
  g_max_dep_bytes = size_t(512) << 20;
  size_t n = 0;
  for (uint64_t name : g_dep_names) {
    if (!(name >> 56)) continue;
    const std::string r = Unpacked(name), code = r.substr(4, 3);
    if (std::find(codes.begin(), codes.end(), code) == codes.end() || g_deps.count(name)) continue;
    const std::string path = DepPath(r, false);
    DepLoads().Ask(r, [path](std::vector<uint8_t>* b, uint64_t*) { return ReadFile(path, b); });
    g_dep_pending.push_back(r);
    ++n;
  }
  for (const std::string& code : codes) {
    if (code.size() != 3) continue;
    const uint64_t want = uint64_t(uint8_t(code[0])) | uint64_t(uint8_t(code[1])) << 8 | uint64_t(uint8_t(code[2])) << 16;
    AskBodies([](uint64_t other, uint64_t with) { return (other >> 32 & 0xFFFFFF) == with; }, want);
  }
  if (n) Log("lighting: preload: %zu depth files of %zu creature kinds asked for", n, codes.size());
}

}  // namespace pstf::lighting
