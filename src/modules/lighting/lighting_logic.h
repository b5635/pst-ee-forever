// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Contributors to the GemRB project <https://gemrb.org> (ParseLights, ReadMap,
// HeightAt, the light model: ported from gemrb/core/AreaSceneData.cpp, Map.cpp and GLShaders.h LightFS)
//
// Lighting module, pure part: the baked scene data per area (lights.txt, height.bin GLH1, normal.bin
// GLN1, ao.bin GLA1, all in area pixels) and CPU mirrors of the GLSL light model, so every number the
// shaders use is unit-tested. No Windows, no GL, no engine.
#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace pstf::lighting {

enum class Kind : uint8_t { Fire, Magic, Steady, Pool };

struct BakedLight {
  float x = 0, y = 0, z = 0, radius = 0, r = 1, g = 1, b = 1, strength = 1;
  Kind kind = Kind::Steady;
  bool casts_shadow = false;
  bool night = false;  // a lamp of the night (arealights.tsv, last field): fades in with the dark, nothing by day (NightLamp)
  // Carried by a creature standing at (x, y): its own sprite does not block it (no self-shadow ring).
  bool owned = false;
  // A burning creature (Ignus): his own sprite never blocks this light (it is all around him, a wider owner
  // test than `owned`); other creatures do, and throw shadows away from him.
  bool unblocked = false;
  // Its creature's feet are known, so a wall that hides the creature keeps the light off the side we see (engine/walls.h
  // WallShade). Not for painted torches and loose effects: where those stand is a guess.
  bool grounded = false;
  float feet_x = 0, feet_y = 0;
};

struct SceneMap {
  int w = 0, h = 0, texel = 2;
  float unit = 1.0f;
  std::vector<uint8_t> data;  // u16 LE for height, rgb8 for normals, u8 for ao
  bool empty() const { return data.empty(); }
};

struct AreaScene {
  bool known = true;  // false = we have no lights and no maps for this area (another mod's): its picture is left as bright as it is painted
  std::vector<BakedLight> lights;
  bool has_key = false;
  float key_dir[2] = {0, 1};
  float key_strength = 0;
  float key_ambient[3] = {1, 1, 1};
  int size_w = 0, size_h = 0;  // "size" line (area pixels), 0 if absent
  SceneMap height, normal, ao;
  SceneMap glow;  // glow.bin: rgb the doorways and windows of the area give off at night (empty = none)
};

// lights.txt v1. False (out untouched) without a "version 1" line; malformed light lines are skipped.
bool ParseLights(const std::string& text, AreaScene& out);
// 32-byte header: magic, u32 version (1), u32 w, u32 h, u32 texel, f32 unit, 8 spare; then w*h*bpt.
bool ReadMap(const uint8_t* bytes, size_t n, const char magic[4], int bytes_per_texel, SceneMap& out);
// Nearest texel, clamped (the GLSL heightAt samples the uploaded float texture the same way).
float HeightAt(const SceneMap& map, float area_x, float area_y);
// Height texture contents: one float per texel, value * unit (area pixels).
std::vector<float> HeightFloats(const SceneMap& map);

// Per-frame light model (GemRB Map::CollectSceneLights).
// ARE area type flags (ARE +0x48): 0x01 outdoor, 0x20 dungeon.
struct Rgb {
  float r = 0, g = 0, b = 0;
};
Rgb Ambient(uint16_t area_type, float strength /*0..2, 1 = default*/, const AreaScene* scene, bool use_key);
float Luma(const Rgb& c);
// Flicker factor of light `index` of `kind` at presentation time t_ms.
float Flicker(Kind kind, size_t index, double t_ms);
// Colour scale for a baked light: strength * gain * flicker * ((1 - ambient luma) + 0.1).
float LightScale(const BakedLight& l, float gain, float flicker, float ambient_luma);

// Falloff of light (lx, ly ground, lz height, radius) at surface point P = (x, ground, h): the GLSL
// `att` before occlusion (0 outside the radius). The y axis is squashed by 0.72 (isometric floor).
float Falloff(float px, float pground, float ph, float lx, float ly, float lz, float radius);
// Height-map occlusion between surface point P and the light (GLSL occlusion()); `jitter` in [0,1)
// (the shader uses a per-pixel hash; tests pass a fixed value). Returns 1 = lit, 0 = blocked.
float Occlusion(const SceneMap& height, float px, float pground, float ph, float lx, float ly, float lz,
                int steps, float bias, float thickness, float jitter);
// Wrapped Lambert (GLSL lambert()) and the normal ratio against a flat floor normal.
float Lambert(const float n[3], const float l[3]);
float NormalRatio(const float n[3], const float l[3]);
// Composite of scene colour c with light l (GLSL composite: soft shoulder to max_light, highlight keep).
Rgb Composite(const Rgb& c, const Rgb& l, float max_light, float keep);

// Framebuffer <-> area mapping inside the world pass. The engine's vertex shader does
// clip = draw * uST.xy + uST.zw; draw = area - off, off = view - rect.left (CGameSprite::RenderActions).
// phys = framebuffer pixel relative to the viewport origin, y up (GL window coords).
struct ViewMap {
  float ax = 1, ay = 1, bx = 0, by = 0;  // area = phys * a + b
};
ViewMap MakeViewMap(int vp_w, int vp_h, const float st[4], float off_x, float off_y);
void ToArea(const ViewMap& m, float phys_x, float phys_y, float* ax, float* ay);
void ToPhys(const ViewMap& m, float area_x, float area_y, float* px, float* py);
// Light footprint in area pixels (ground ellipse plus up to one radius above it: walls).
struct Rect {
  float x0, y0, x1, y1;
};
Rect LightFootprint(const BakedLight& l);
// Footprint in light-buffer pixels (phys / to_phys), y up; false when it is outside [0,w]x[0,h].
bool FootprintInBuffer(const ViewMap& m, const BakedLight& l, float to_phys, int buf_w, int buf_h, Rect* out);

// The shader's per-pixel jitter: fract(52.9829189 * fract(dot(frag, (0.06711056, 0.00583715)))) at the
// pixel centre (gl_FragCoord = x + 0.5, y + 0.5).
float Jitter(float frag_x, float frag_y);
// What the light shader writes in falloff debug mode for light-buffer pixel (bx, by): red = 0.5 on a
// vertical surface, green = 0.5 * falloff * occlusion. False when the pixel is outside the light.
struct FalloffPixel {
  float red, green;
};
bool DebugFalloffAt(const ViewMap& m, float to_phys, int bx, int by, const BakedLight& l, const SceneMap* height,
                    int steps, FalloffPixel* out);
// --- Phase 4: emissive draws, effect lights, bloom -------------------------------------------------
// CVidCell::RenderTexture (lin 687BA0 / win 1404AEA60) picks the blend from its flags: flags & 0x208 =
// 0 normal (SRC_ALPHA, 1-SRC_ALPHA), 0x8 screen (1-DST, ONE), 0x200 (DST, ONE), 0x208 (SRC, ONE): the three
// additive ones are the "glow" draws; bit 0x20000000 overrides with multiply (DST, 1-SRC_ALPHA).
bool IsGlowBlend(uint32_t flags);

// Emitters beyond the additive blend: effect BAMs named by the exe or effect data (vfxemit.txt), as
// sorted packed names. A draw emits when its blend is additive or its cell's BAM is listed.
uint64_t PackResRef(const char* resref);  // up to 8 chars, upper case, packed little-endian
bool Emits(const std::vector<uint64_t>& sorted_names, const char* resref, uint32_t flags);
// vfxemit.txt: one name per line, '#' comments, CR/LF; returns the sorted packed names.
std::vector<uint64_t> ParseEmitList(const std::string& text);

// One frame of a BAM from tools/vfxscan.py (assets/vfx/vfxauto.tsv): luminance-weighted colour (max
// channel 1), strength = mean luminance over the frame rect, bright centroid in frame pixels, bright px.
struct VfxFrame {
  float r = 1, g = 1, b = 1, strength = 0, cx = 0, cy = 0;
  int bright = 0;
};
uint64_t VfxKey(const char* resref, int cycle, int frame);
struct VfxTable {
  std::vector<std::pair<uint64_t, VfxFrame>> rows;  // sorted by VfxKey
  const VfxFrame* Find(const char* resref, int cycle, int frame) const;
};
// "BAM cycle frame r g b strength cx cy bright" (whitespace separated), '#' comments; bad lines skipped.
bool ParseVfxTable(const std::string& text, VfxTable* out);

// A glow draw of this frame, in area pixels (frame rect top-left x, y, size w, h).
struct GlowDraw {
  float x = 0, y = 0, w = 0, h = 0;
  const VfxFrame* vfx = nullptr;  // null: not in the table (no light, still emissive)
};
// Light of a glow draw (GemRB AddGlowLight): on the frame's bright centroid, ground at the frame bottom,
// radius from the frame size (60..380), colour * clamp(strength * gain, 0.12, 0.9). False = no light.
bool FxLight(const GlowDraw& d, float gain, BakedLight* out);
// Merges lights whose drawn points are closer than `dist` (colours add, capped at 1.5; larger radius)
// and keeps the `budget` strongest.
std::vector<BakedLight> MergeFxLights(std::vector<BakedLight> in, float dist, size_t budget);
// Bloom bright pass soft knee (GemRB PostFS): weight of a pixel of luminance l, threshold t, knee k.
float SoftKnee(float l, float t, float k);
// Emissive mask of a captured effect pixel (colour over black, 0..1): brightness through a soft ramp,
// raised by saturation, so dark edges and grey smoke stay unlit while bright or coloured parts glow.
// Every effect is blitted alone (one cell per FX surface, measured), so the capture holds exactly the
// effect's pixels and this per-pixel weight is the effect's emissive map. Mirrored by emisWeight() in
// the composite shader.
float EmissiveWeight(float r, float g, float b);
// Pushes a light colour away from its grey (k = 1 unchanged, 1.6 = the default for effect lights, so a
// pale pink-white Magic Missile frame lights violet); channels stay >= 0, the luminance is kept.
Rgb Saturate(const Rgb& c, float k);

// --- Phase 2: sprite buffer ------------------------------------------------------------------------
// The sprite info buffer (RGBA16F, one texel per framebuffer pixel; G < 0 = no sprite):
//   R = z, height of the pixel above its creature's feet line (area px)
//   G = LM level * 64 + depth, LM level = round(lm * 15) (the creature's own LM luma, its ambient), depth =
//       height of the surface toward the camera (sprite_depth .DEP, px, capped at 63); a self-lit creature
//       (Ignus: kSelfLitG) adds kSelfLitG on top, so the pixel's last draw is a self-lit one
//   B, A = normal x, z (y = toward the camera = sqrt(1 - x^2 - z^2))
// One quad per creature frame drawn this frame, in draw order: the buffer holds the last creature drawn at
// each pixel, so it also says which pixels a self-lit creature's emissive cover may light: a creature drawn
// after it (larger y, in front) overwrites the texel and gates the cover off there (CoverGate).
constexpr float kSelfLitG = 2048.0f;
float PackSpriteG(float lm, float depth, bool self_lit = false);
void UnpackSpriteG(float g, float* lm, float* depth);
// The G channel's self-lit flag (a whole-creature emissive capture, Ignus).
bool SpriteGSelfLit(float g);
// 1 = a self-lit creature's emissive cover applies at this pixel (it or no creature info is there);
// 0 = another creature was drawn in front of it: the cover (unlit cover, keep-bright, fx boost) is gated
// off, so the foreground creature keeps its own lighting instead of the self-lit silhouette showing on it.
float CoverGate(float si_g);
// The bloom's bright pass reads the same emissive capture, so a self-lit creature's pixels that another
// creature covers still fed the halo, and his glow showed through the creature in front (issue #3, by day:
// the bloom is what is left of him over her once the composite's own terms are gated). 0 = leave this capture
// texel out of the bloom source: it is the self-lit creature's (capture alpha > 0) and the last creature drawn
// there is another one; 1 = keep it. Effects' captures carry no alpha and always stay, also over a creature,
// so a spell drawn on top of someone keeps its halo; his visible flames still bloom round her outline.
float BloomSourceGate(float cap_alpha, float si_g);
// Light factor of a sprite pixel: the engine already drew it with its LM tint (the LM is its ambient), so
// it gets the same scene-wide darkening as the floor (the area ambient, `ambient` in the ini) and gains
// what the lights add above that ambient relative to its own LM (a torch next to a creature in a painted
// dark nook still lights its lit side). l = light buffer value.
// ao_factor (SpriteAoFactor) darkens only the ambient part: a torch still lights a creature in a corner.
float SpriteLight(float l, float ambient, float lm, float gain, float ao_factor = 1.0f);
// Sprite ambient occlusion (ao.bin GLA1: 255 open .. 0 enclosed; GemRB LIGHTING_PLAN 8.1.2, built for a
// creature standing on the floor): nearest texel at (x, feet y), clamped, 0..1; 1 without a map.
float AoAt(const SceneMap& ao, float x, float y);
// The AO of a whole creature standing at (x, feet): the mean over the floor round its feet (an ellipse of kAoFootX x
// kAoFootY px, soft at its edge). One value for all of its pixels: with the texel under each pixel's own column, a map
// that jumps there (the floor beside a slab 0.18, the slab's top 1.0) drew a hard vertical line through the body.
// Raised ground (over kAoRaised px, as wallAt) next to the feet hardly counts: the creature is not standing on it;
// where all of it is raised (a platform) it is the ground.
constexpr float kAoFootX = 24.0f, kAoFootY = 12.0f, kAoRaised = 6.0f, kAoRaisedWeight = 0.02f;
float AoUnder(const SceneMap& ao, const SceneMap& height, float x, float feet);
// Multiplier of a sprite pixel's ambient: 1 - (1 - ao) * strength (strength 0..1, sprite_ao).
float SpriteAoFactor(float ao, float strength);

// Painted emitters: a baked light from the lights stage stands at its emitter's ground point, z above it
// (GemRB lights 6.1 F / depth 7.2.7: y = ey + h, z = h), so the painted flame is at (x, y - z). Pools have
// no emitter in the art. core = radius * core_scale, 8..48 px. False = no emitter.
bool PaintedEmitter(const BakedLight& l, float core_scale, float* ex, float* ey, float* core);
// Glow weight of a scene pixel (colour 0..1) at `dist` px from a painted emitter (GLSL paintFs): bright
// pixels only (max channel 0.70..0.92 ramp), full inside half the core, 0 at the core's edge.
float PaintedGlowWeight(float r, float g, float b, float dist, float core);

// Hand area lights (assets/lighting/arealights.tsv, shipped from data/arealights.tsv): baked lights placed
// by hand where the GemRB pipeline found none. Line: WED x y z radius r g b strength kind shadow [night], the
// lights.txt light fields after the area's WED ('#' comments; bad lines skipped); night = burns only in the dark.
struct AreaLight {
  char wed[9] = {};
  BakedLight light;
};
std::vector<AreaLight> ParseAreaLights(const std::string& text);
// Appends the rows of `wed` (case-insensitive) to `out`; returns how many.
// Torches and fires that are there only at night (data/nightlamps.tsv -> assets/lighting). Line: WED kind x y z scale radius
// strength; kind torch (a post with a fire basket) or fire (flames in something the map has); x y = the foot on the floor,
// z = px from there up to the flames. Each brings its light (BakedLight::night). Bad lines are skipped.
struct LampProp {
  std::string wed;
  bool post = false;
  float x = 0, y = 0, z = 0, scale = 1;
  BakedLight light;
};
std::vector<LampProp> ParseLampProps(const std::string& text);
// The lamps of `wed`; their lights are added to *lights.
std::vector<LampProp> AddLampProps(const std::vector<LampProp>& table, const std::string& wed, std::vector<BakedLight>* lights);
// Which of `frames` flame pictures lamp i shows at t ms (each lamp starts elsewhere in the loop).
int LampFrame(size_t i, double t_ms, int frames);
// [lighting] torch_art: 0 = as the area is drawn, 1 = the original game's pixels, 2 = HD. True = draw in original pixels.
inline bool LampsOriginal(int torch_art, bool hd_area) { return torch_art == 1 || (torch_art != 2 && !hd_area); }
size_t AddAreaLights(const std::vector<AreaLight>& table, const std::string& wed, std::vector<BakedLight>* out);

// Area animations that light the scene (assets/lighting/animlights.tsv, shipped from data/animlights.tsv; audit and offsets:
// tools/anim_lights.py). One row per BAM placed in an area:
//   BAM light r g b radius z kind strength dx dy   (dx, dy = the glow's centre from the animation's point, area px;
//                                                   strength 0..2)
//   BAM none [why]                                  (looked at: gears, corpses, statues; no light)
// The light stands z px below its glow (BakedLight convention: glow at (x, y - z)) and casts creature shadows.
struct AnimLightRow {
  char bam[9] = {};
  bool lit = false;
  BakedLight light;  // x/y unused
  float dx = 0, dy = 0;
};
std::vector<AnimLightRow> ParseAnimLights(const std::string& text);
const AnimLightRow* FindAnimLight(const std::vector<AnimLightRow>& table, const char* bam);  // exact BAM, any case
// The light of the animation whose point (ARE x, y) is (ax, ay).
BakedLight AnimLightAt(const AnimLightRow& row, float ax, float ay);
// A flame painted on a wall or a bulging vat: the height map says the surface at its glow point stands `surface_h` px up,
// so a light lower than that sits behind the surface and the occlusion blocks it. Raises the light to surface_h + front
// and moves its ground point down as much, so the glow stays where it is drawn (x, y - z unchanged). Returns how far.
float SeatOnSurface(BakedLight* l, float surface_h, float front);
// Does the engine draw this area animation now? CGameStatic::Render (lin 265560 / win 140214370): hidden on a slow machine
// (CInfGame +0xBA10 / +0xB98C) unless flag 0x1000, needs flag 1 (enabled) and its resource (+0xC8), then the hour's bit
// of the schedule turned left by one in 24 bits (CUtil::BarrelShiftLeft): hour = (world time + 2250) % 108000 / 4500.
bool StaticShown(uint32_t flags, uint32_t schedule, bool ready, bool slow_machine, uint32_t world_time);
// Removes the "pool" lights (the GemRB pipeline's guess from a bright patch of floor) whose ground point is within `reach`
// px of one of `near`: those patches are the light of an animation we now place where it burns. Returns how many.
size_t DropPoolsNear(std::vector<BakedLight>* lights, const std::vector<BakedLight>& near, float reach);
// Key-light shadow: the sprite as a cut-out turned to face the key light. The key line's dir is where
// shadows fall (ground plane, screen y of the ground = 0.72 of its length). A sprite pixel u px right of
// the anchor and h px above the feet lands on the floor at anchor + u*W + h*L: L = k*(gx, 0.72*gy) along
// the light, W = (gy, -0.72*gx) across it (g = dir normalised; W points right or up, never mirrored).
// Width and height never share an axis, so arms and legs stay apart in the shadow whatever the light's
// angle (the old GemRB shear kept the width horizontal: a sideways light folded the figure into a line).
// KeyShadowSource inverts it for a floor point: the source pixel and h; false when no pixel of a sprite
// up to max_h lands there.
struct ShadowFrame {
  float lx = 0, ly = 0, wx = 1, wy = 0;
};
ShadowFrame KeyShadowFrame(float dir_x, float dir_y, float k);
void KeyShadowFloor(float ax, float feet, const ShadowFrame& f, float u, float h, float* x, float* y);
// The feet (shadow_feet). The cut-out above is hinged at the anchor alone: a foot beside it swings away from where
// it stands and one below the anchor line casts nothing, so the shadow floated or hung on one foot. The ground
// line is the lower hull of a frame's silhouette (both feet lie on it, whatever the pose): every point of it
// maps to itself, and the figure turns into the cut-out by `fade` px above it. Same code: tools/shadow_sheet.py.
struct GroundLine {
  std::vector<float> y;      // per frame column: the ground's y (frame px, unmirrored; bottom edge of the lowest pixel)
  std::vector<char> touch;   // per frame column: the figure reaches the ground there
  float fade = 0;            // px above the line where the plain cut-out takes over
  float stand = 0;           // 1 = stands on it, 0 = hovers (its lowest pixel 14 px over the anchor: Morte)
  // One per foot on the ground: centre (frame px) and the radii of its contact patch. The cut-out has no
  // thickness: where the ground line runs along the light it folds to less than a pixel, the patch does not.
  struct Foot {
    float x = 0, y = 0, rx = 0, ry = 0;
  };
  std::vector<Foot> feet;
  // ground y at frame x (columns' centres at +0.5, clamped to the ends)
  float At(float x) const;
};
// From a depth frame (w x h, > 0 = the creature; its outermost ring is 0, so one px is added below). A point
// more than max(10, a quarter of the figure's height) over the lowest one counts as that high: a lifted foot or
// an arm moves the line smoothly instead of popping in. False for an empty frame.
bool FindGroundLine(const std::vector<float>& heights, int w, int h, int cy, GroundLine* out);
// Where a sprite point u px right of the anchor and z px above it (screen) falls on the floor, relative to the
// anchor; zg = the ground line's z in that column. On the line (z = zg, stand 1): (u, -zg), its own spot.
// lie (shadow_fall): 1 = the body lies on the floor: every point falls on its own spot, kLieHeight px of shadow past it.
constexpr float kLieHeight = 6.0f;
// lift (shadow_jump): px the feet are off the floor: the shadow of a figure standing `lift` px lower, moved along the
// light by that height. Nothing touches the floor then, so by kLiftFree px it is the plain cut-out.
constexpr float kLiftFree = 12.0f;
void ShadowPoint(const ShadowFrame& f, float u, float z, float zg, float fade, float stand, float* x, float* y,
                 float lie = 0.0f, float lift = 0.0f);
// Falling and getting up (shadow_fall). PST names them in the BAM: ?DFB* dies (RESDATA diebackward), ?GUP* gets up.
enum class FallKind { None, Die, GetUp };
FallKind FallOf(const std::string& resref);
struct PoseFrame {
  int w = 0, h = 0, cx = 0, cy = 0;
  std::vector<float> heights;  // depth frame, > 0 = the creature
};
// How alike two silhouettes are, laid over each other at their anchors: shared px / px of either (both empty: 1).
float PoseOverlap(const PoseFrame& a, const PoseFrame& b);
// Per frame of a fall (or a get-up, the other way round) how far the body is down, 0..1: how close its silhouette has
// come to the lying pose (the last frame; the first one of a get-up). Never goes back up while it falls, at most
// kLieStep per frame so the shadow slides. Same code: tools/shadow_sheet.py lie_curve.
// All 0 for a creature that floats when it is up (Morte): its shadow meets it by itself as it drops.
constexpr float kLieStep = 0.25f;
std::vector<float> LieCurve(const std::vector<PoseFrame>& cycle, FallKind kind);
// Bottom edge of the lowest pixel, px below the anchor (negative: above it). False for an empty frame.
bool PoseLow(const PoseFrame& f, float* low);
// The upright end of a fall or get-up hovers (Morte): its shadow is the plain cut-out all the way down.
bool FloatsUp(const std::vector<PoseFrame>& cycle, FallKind kind);
// Leaps (shadow_jump; Annah's second attack flips 49 px up). Animations that can hold one: attacks, spells, hits, ...;
// not walks and runs (the far leg's step looks like a hop), not standing, falling or getting up.
bool CanLeap(const std::string& resref);
// Per frame how many px the feet are off the floor, from the SIDE view of the animation (the middle cycle): there a
// step forward does not move the feet up or down the screen, so what rises is height. Every direction uses it.
// Measured from the lower of the first and last frame's height. All 0 unless the animation rises kLeapMin px, and
// for creatures that float anyway. Same code: tools/shadow_sheet.py leap_curve.
constexpr float kLeapMin = 16.0f;
std::vector<float> LeapCurve(const std::vector<PoseFrame>& side);
// A creature pixel at (x, feet), h px up, in another creature's key shadow (creature_shadows; the composite's
// keyShadowOn): the pixel's ray to the light lands on the floor at (x, feet) + h*L; the caster (anchor cax,
// feet cfeet, ctop px tall, frame cleft..cleft+cw) blocks it when its cut-out point over that floor spot is
// higher than h + 2 (nearer the light) and inside its frame: true with that sprite point (sx, sy; its
// coverage there is how much). A pixel of the caster itself (same feet, inside its frame) never is.
bool KeyShadowOn(float x, float feet, float h, float cax, float cfeet, float ctop, float cleft, float cw,
                 const ShadowFrame& f, float* sx, float* sy);
// The same cut-out for a point light (torch, spell light) at ground (lx, ly), height lz: the shadow falls
// away from the light, longer the farther the creature stands and the lower the light: k = ground distance
// / (light height - half the creature's height), at least 16, clamped to 0.15..3. False when the feet
// (fx, fy) are within 6 px of the light or out of its radius (no shadow to draw).
bool PointShadowFrame(float lx, float ly, float lz, float radius, float fx, float fy, float top_h, ShadowFrame* f);
bool KeyShadowSource(float mx, float my, float ax, float feet, const ShadowFrame& f, float max_h, float* src_x,
                     float* src_y, float* h);
// Soft key shadow edge: the floor-space blur radius (area px) at height z, half a pixel at the feet, a
// little wider toward the head (penumbra) but small enough to keep limbs apart; blur = [lighting]
// key_shadow_blur / 100 (0 = one tap, a hard edge).
float KeyShadowBlur(float z, float blur);
// Darkness along the shadow: full at the feet, 75 % at the head (top = the sprite's height above its feet).
float KeyShadowFade(float z, float top);
// Contact shadow (our replacement for the BAM blob, shadow shader mode 1): darkening at (dx, dy) area px
// from a creature's feet, ellipse radii rx, ry: k at the centre, flat to r = 0.3, smooth to 0 at the rim.
float ContactShadow(float dx, float dy, float rx, float ry, float k);
// Key shadow darkness written at the feet: the ini strength scaled by the area's key-light strength,
// which is floored at 0.85 so a weak key light still casts a readable shadow (0.4, then 0.7: too faint).
float KeyShadowK(float strength, float key_strength);
// Caster silhouettes: every cut-out (key, torch and spell shadows, creature_shadows) reads its caster's own
// frame mask, never the shared coverage buffer. In a crowd the coverage inside one creature's frame rect is
// everyone standing there, so each shadow was a dark rectangle. The composite reads up to kSilMax casters
// from an atlas of kSilCols x kSilRows slots, kSilSlotW x kSilSlotH px each (a frame is scaled into its slot,
// mirrored as drawn).
constexpr int kSilCols = 8, kSilRows = 4, kSilSlotW = 128, kSilSlotH = 256, kSilMax = kSilCols * kSilRows;
void SilSlotOrigin(int slot, int* x, int* y);
// The atlas texel of frame pixel (fx, fy) of a fw x fh frame in its slot; false outside the frame.
bool SilTexel(int slot, float fx, float fy, float fw, float fh, int* tx, int* ty);
// The frame pixel an atlas texel (tx, ty) of a slot samples (its centre, scaled back); the writer's side.
void SilSource(int slot, int tx, int ty, float fw, float fh, int* fx, int* fy);

// Hand glow overrides (assets/vfx/vfxglow.tsv, shipped from data/vfxglow.tsv): BAMs matching `pattern`
// ('?' = any char) glow or not, and are softened (screen blend) or not, whatever the scan says.
// Line: pattern glow soften   (0/1 each; '#' comments)
struct GlowOverride {
  char pattern[9] = {};
  bool glow = true, soften = true;
};
std::vector<GlowOverride> ParseGlowOverrides(const std::string& text);
const GlowOverride* FindGlowOverride(const std::vector<GlowOverride>& table, const char* resref);

// Creature BAMs whose floor shadow is not (only) palette entry 1 (assets/sprites/bamshadow.tsv, shipped from
// data/bamshadow.tsv, written by tools/sprite_depth/sprite_depth.py shadows). Line: BAM shadow stand_in.
struct BamShadow {
  int shadow = 0;    // the shadow's entry besides 1 (0 = none)
  int stand_in = 0;  // entry 1 is body: it takes this entry's colour (0 = entry 1 is shadow)
};
std::unordered_map<std::string, BamShadow> ParseBamShadows(const std::string& text);
// Realized palette (256 colours, entry 1 already cleared by the engine): only the shadow's entries end up clear.
void FixShadowPalette(const BamShadow& s, uint32_t* pal);

// Hand light table (assets/vfx/vfxlight.tsv, shipped from data/vfxlight.tsv): any world draw whose BAM
// matches `pattern` ('?' = any one char, a '*' at the end = whatever follows, upper case, <= 8) carries a light: Ignus is always on fire.
// Line: pattern r g b radius z kind [strength]   (kind fire|magic|steady|pool; '#' comments)
// pattern "anim:N" = a creature light instead: every creature of animation id N (RESDATA.INI section)
// carries it at its own drawn feet, z px up: fixed to the creature, not to the drawn frame.
// Creature light flags after the strength: "noshadow" (the creature is the light: it casts no contact or
// key shadow and no creature blocks its light), "glow=PATTERN" (its BAMs keep their brightness: emissive), "stands"
// (its body, data/shadowbody, has its feet on the floor; without it the shadow is that of a hovering one, as Ignus).
// "shadowless PATTERN" = a line of its own: creatures of air, whose BAMs throw no shadow at all.
struct HandLight {
  char pattern[9] = {};
  char glow[9] = {};    // creature lights: BAM pattern drawn emissive ("" = none)
  bool noshadow = false;
  bool stands = false;
  int anim = -1;     // >= 0: creature light for this animation id (pattern unused)
  BakedLight light;  // x/y unused; z = height above the frame bottom / feet, radius, colour, kind, strength
};
std::vector<HandLight> ParseHandLights(const std::string& text);
struct ResPattern { char text[9] = {}; };
std::vector<ResPattern> ParseShadowless(const std::string& text);  // the "shadowless PATTERN" lines of the same file
bool Shadowless(const std::vector<ResPattern>& t, const char* res);
// The creature light whose glow pattern takes this BAM (a self-lit creature); null = none.
const HandLight* FindGlowLight(const std::vector<HandLight>& t, const char* res);
bool MatchPattern(const char* pattern, const char* resref);
const HandLight* FindHandLight(const std::vector<HandLight>& table, const char* resref);
// How much a burning creature burns in a frame, 0..1 (data/fireframes.tsv, written by sprite_depth.py bodies): its flames
// go out as it falls, dead or knocked down, and come back as it gets up. Line: BAM cycle percent percent ..; no row = 1.
using FireFrames = std::unordered_map<std::string, std::vector<uint8_t>>;  // key "BAM:cycle"
FireFrames ParseFireFrames(const std::string& text);
float FireAt(const FireFrames& t, const char* res, int cycle, int frame);
// Below this the fire is out: the frame is lit, shaded and throws its shadow like any other creature's.
constexpr float kFireOut = 0.2f;
// The light follows the fire over kFireFadeMs from full to none, so it doesn't jump from frame to frame.
constexpr float kFireFadeMs = 400.0f;
float FireStep(float now, float want, double ms);
// The light for a matched draw (frame rect in area px): centred, ground at the frame bottom.
BakedLight HandLightAt(const HandLight& h, const GlowDraw& d, size_t index, double t_ms, float gain);
// Creature light for animation id `anim`: the id itself, else its RESDATA section (AnimSection); null = none.
const HandLight* FindCreatureLight(const std::vector<HandLight>& table, int anim);
// The light of a creature standing at (x, y) area px: owned, flicker phase from the animation id (stable
// from frame to frame, whatever else is drawn).
BakedLight CreatureLightAt(const HandLight& h, float x, float y, double t_ms, float gain);
// Sprite occlusion of an owned light (GLSL occlusion(), u_owner): a sprite pixel whose feet line is within
// 8 px of the owner's feet and whose ray sample is within 40 px of the owner's x is the owner itself, and
// does not block the light it carries.
inline bool OwnerSprite(float owner_x, float owner_feet, float sample_x, float sprite_feet) {
  return (sprite_feet - owner_feet < 8.0f && owner_feet - sprite_feet < 8.0f) &&
         (sample_x - owner_x < 40.0f && owner_x - sample_x < 40.0f);
}

// Colour glow effects on creatures (opcodes 8 solid, 9 pulse, 52 bright tint, 61 fade; param1 =
// 0xBBGGRR00; 353 tint screen, param1 = 0x00BBGGRR, the buffs' fade in/out): a light of that colour on
// the creature. age_ms = time since the effect was first seen.
// Returns false when the light has faded out.
// Size of a buff light. Effects held by equipped items (timing 2: the glow pulse on 39 magic weapons,
// e.g. Annah's punch daggers) are the weapon glowing, not the body: one common weapon size, small and
// weak, at hand height. Everything else lights around the whole creature.
struct BuffLightShape {
  float radius, z, gain;
};
inline BuffLightShape BuffLightFor(uint32_t timing, float weapon_radius, float weapon_gain) {
  if (timing == 2) return {weapon_radius, 30.0f, weapon_gain};
  return {170.0f, 45.0f, 1.0f};
}
bool ColorEffectLight(int opcode, uint32_t param1, uint32_t param2, double age_ms, double t_ms, float gain,
                      Rgb* out);

// --- Day / night -------------------------------------------------------------------------------------
// The engine darkens a day/night area with one global tint (CInfinity +0x2EC, time of day: white by day,
// SetDusk/SetDawn ramp it, the night colour at night). The composite divides that tint back out of the
// scene (albedo) and lights it with our own time-of-day ambient, so lights act on the real colours.
struct DayNight {
  float night_level = 0.45f;   // night ambient / day ambient
  float night_light = 1.5f;    // dynamic lights at full night (x)
  float dusk_warmth = 0.35f;   // warm tint at dusk and dawn
  float lightmap = 0.6f;       // lightmap light pools at night
  float night_luma = 0.43f;    // luma of the engine's full-night tint (n = 1 there)
};
// 0 = day (tint white) .. 1 = full night, from the engine's time-of-day tint (0x00BBGGRR).
float Nightness(uint32_t tod_tint, float night_luma);
// The ambient at nightness n: day ambient -> moonlight (cool, night_level), warm between (dusk/dawn).
Rgb TimeOfDayAmbient(const Rgb& day, float n, const DayNight& d);
// Light gain at nightness n: 1 by day, night_light at full night.
float NightLightGain(float n, const DayNight& d);
// How bright a light burns at nightness n: a night lamp follows the dark, every other light is always 1.
float NightLamp(const BakedLight& l, float n);
// Scene pixel with the engine tint taken out (composite): c / max(tint, 0.2), capped at 1.
Rgb UndoTint(const Rgb& c, const Rgb& tint);
// Where a spell effect is drawn (its capture fx): EffectCover is 0 below 0.01, 1 from 0.12 of the capture's
// brightest channel (the composite keeps those pixels unlit).
float EffectCover(const Rgb& fx);
// The unlit cover of a pixel: EffectCover of the capture, or its alpha, written only by a self-lit creature
// (Ignus, hand light with glow=): all of him keeps his own (tint-free) colour at night, the dark parts too.
inline float FxCover(const Rgb& fx, float self_lit_alpha) {
  const float e = EffectCover(fx);
  return e > self_lit_alpha ? e : self_lit_alpha;
}
// fx_soften (normal-alpha effect draws in the screen blend) only by day: nightness below 0.5.
inline bool SoftenAt(float nightness) { return nightness < 0.5f; }
// The engine tints a cell's palette with the global (time-of-day) tint only when its draw flags have 0x10000
// (CVidPalette::GetTint lin 690700: 0x10000 global tint, 0x20000 the cell's own tint; creatures 0x30000).
// Most spell BAMs (A010SPIN, A009NECR, S083*: flags 0x40/0x41) are drawn untinted: dividing the night tint
// (0xC86464 = r g 0.39, b 0.78) out of those pixels raised red and green 2.5x: a white Spiritual Hammer went
// yellow, dark layers became visible copies. An FX-surface blit is untinted when every cell in it is.
inline bool UntintedCell(uint32_t cell_flags) { return (cell_flags & 0x10000u) == 0; }
// How much of the scene's own light (min(tod, weather) + add) the tint in force leaves, by its brightest channel: 0 = a spell
// has turned the world black, never over 1 (colours 0x00BBGGRR).
inline float TintShown(uint32_t applied, uint32_t tod, uint32_t weather, uint32_t add) {
  uint32_t have = 0, now = 0;
  for (int sh = 0; sh < 24; sh += 8) {
    have = std::max(have, std::min(255u, std::min(tod >> sh & 0xFF, weather >> sh & 0xFF) + (add >> sh & 0xFF)));
    now = std::max(now, applied >> sh & 0xFF);
  }
  return have ? std::min(1.0f, float(now) / float(have)) : 1.0f;
}
// How an untinted draw marks the effect mask: 1 = colour and alpha (normal blend; FX blits are premultiplied,
// glow pixels have alpha 0), 2 = colour only (additive blend: black adds nothing, so only the light counts),
// 0 = not at all (multiply: a darkening layer).
// A softened draw (fx_soften: normal blend turned into the screen blend) keeps kind 1: its dark parts are part
// of the effect too (Elysium's Fires' ring has dark spokes; marked by colour only they were relit, darker).
inline int FxMaskKind(uint32_t blit_flags, bool softened) {
  (void)softened;
  if (blit_flags & 0x20000000u) return 0;
  return (blit_flags & 0x208u) ? 2 : 1;
}
// Untinted cover of a pixel from the effect mask (the colour untinted draws added, their alpha; sqrt: with a
// SRC_ALPHA blend one layer writes a^2): the share of the pixel the engine drew without its tint.
float UntintedCover(const Rgb& add, float alpha_sq);
// The composite's albedo: the engine tint taken out except by the untinted cover k (kept as drawn).
Rgb UndoTintFx(const Rgb& c, const Rgb& tint, float k);
// The dim end of an effect's glow: the pixel is the effect's own light plus the floor that shows through it. That floor is lit like
// the floor beside it and only the effect's light is kept as drawn. Without this a trace of glow left the whole pixel
// unlit, and every halo ended in a hard line of unlit floor. drawn = the engine's pixel, lit = that pixel as lit floor,
// fx = the light the effect added (one channel).
inline float FaintFx(float drawn, float lit, float fx) {
  fx = std::min(fx, drawn);
  return drawn > 1e-3f ? lit * (drawn - fx) / drawn + fx : lit;
}
// How far a pixel is the effect alone (kept as drawn, whole): by its brightest channel and its alpha cover.
float SolidFx(const Rgb& fx, float alpha_cover);
Rgb TintRgb(uint32_t bbggrr);
// Night light of the area lightmap (LM, painted light pools): what a LM texel holds above the area's
// mean LM luma, scaled by k (0 where it is at or below the mean).
Rgb LightmapPool(const Rgb& lm, float mean_luma, float k);

// --- Phase 5: atmosphere v1 ------------------------------------------------------------------------
// Vertical depth cue: surfaces high above the floor drift toward the haze colour (VISUALS_PLAN §5.4).
struct Atmosphere {
  float haze = 0.06f, desat = 0.08f, contrast = 0.05f, h0 = 200.0f, h1 = 1024.0f;
};
float AtmosphereT(const Atmosphere& a, float h);  // smoothstep(h0, h1, h)
Rgb ApplyAtmosphere(const Atmosphere& a, const Rgb& c, float h, const Rgb& haze_colour, float strength);
// Haze colour: the key-light ambient hue at the ambient's luma; without a key line the ambient itself.
Rgb HazeColour(const AreaScene& s, const Rgb& ambient);

// Debug modes (PSTF_LightDebug): what the composite does.
enum class DebugMode : int {
  Lit = 0,        // normal
  LightOnly = 1,  // the light buffer as colour
  RoundTrip = 2,  // copy the scene and draw it back unchanged (pixel-identical: phase-0 test)
  Falloff = 3,    // GemRB debug: red = vertical surface, green = falloff, blue = normal x
  Off = 4,        // no pass at all (the hooks just call through)
  Emissive = 5,   // the emissive mask (red) and the bloom (green) of the glow draws
  Sprites = 6,    // creatures violet, coverage-only (engine shadow blobs) green, buffer-only red, key shadows yellow
  EmisRaw = 7,    // the emissive capture as drawn (colour), over the scene dimmed to a quarter
  Untinted = 8,   // the untinted effect cover (red) and the unlit effect cover (green) over the dimmed scene
  Height = 9,     // layer view: the area height map (grey, white = highest), creatures' depth maps amber
  Normals = 10,   // layer view: area and creature normals as colour (x red, toward the camera green, up blue)
  Ao = 11,        // layer view: the area's ambient occlusion (grey, black = enclosed)
  Air = 12,       // how much ground fog (red) and haze (green) covers each pixel, creatures marked blue
};
constexpr int kDebugModeMax = 12;

// The wipe's position (PSTF_LightSplit) after elapsed_ms of a ms-long sweep from -> to, eased in and out
// (smoothstep); ms <= 0 = at `to` at once.
inline float WipeAt(float from, float to, double elapsed_ms, double ms) {
  if (ms <= 0 || elapsed_ms >= ms) return to;
  const double t = elapsed_ms <= 0 ? 0.0 : elapsed_ms / ms;
  return float(from + (to - from) * (t * t * (3.0 - 2.0 * t)));
}
const char* DebugName(DebugMode m);

// UI marks: the engine's selection and hover circles (CGameSprite::RenderMarkers) and our movement line and target rings are
// drawn into the world before the composite, so the lighting took them like the floor under them: a creature's shadow, the
// night and the fog lay over its own circle. Each mark draw is copied before and after into the mark buffer (what it changed,
// MarkWeight), and right after the composite the pixels it changed are put back as the engine drew them wherever nothing was
// drawn over them since (MarkShows): unlit, at full brightness, as in the original game.
// Area px round a creature's feet that its marks can change (its circle; the biggest PST creatures' are ~70 px wide).
constexpr float kMarkHalfW = 112.0f, kMarkUp = 120.0f, kMarkDown = 90.0f;
struct PxRect {
  int x = 0, y = 0, w = 0, h = 0;  // window px, GL y up
};
// The window px of the area rect (x0, y0)-(x1, y1) (any order), 2 px wider each side, inside the window [0, win_w) x [0, win_h)
// and the viewport at (vx, vy) of m's size. false = nothing of it is inside.
bool MarkRect(const ViewMap& m, int vx, int vy, int vw, int vh, int win_w, int win_h, float x0, float y0, float x1, float y1,
              PxRect* out);
// The viewport itself (a mark that can be anywhere: our movement line), inside the window. false = empty.
bool MarkViewRect(int vx, int vy, int vw, int vh, int win_w, int win_h, PxRect* out);
// How much a mark draw made a pixel its own, from the largest change of a channel before -> after (0..1): nothing under 2 of
// 255 (a faint halo stays lit with the floor), all of it from 24. The mark shader writes the same (kMarkFs).
constexpr float kMarkLo = 2.0f / 255.0f, kMarkHi = 24.0f / 255.0f;
float MarkWeight(const float before[3], const float after[3]);
// The pixel still shows the mark: the scene there is the colour the mark draw left (to within 1.5 of 255, the buffers are
// 8 bit). A creature or anything else drawn over it later changed it, and that is lit as usual.
constexpr float kMarkSame = 1.5f / 255.0f;
bool MarkShows(const float scene[3], const float mark[3]);

// Whether the module starts. The baked scene data comes in its own download (the lighting download):
// with the switch on but no area folder holding a lights.txt, lighting stays off (no hooks), because
// a lit pass with nothing baked would be neither vanilla nor the intended look.
enum class Start : uint8_t { On, OffIni, OffNoAssets };
inline Start StartDecision(bool ini_enabled, size_t baked_areas) {
  if (!ini_enabled) return Start::OffIni;
  return baked_areas == 0 ? Start::OffNoAssets : Start::On;
}

}  // namespace pstf::lighting
