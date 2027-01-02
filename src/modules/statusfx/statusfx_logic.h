// SPDX-License-Identifier: GPL-2.0-or-later
// Status-effect visuals instead of the engine's colour pulses: fear (a spectral skull over the head), stun (stars
// circling the head, a lightning burst), blindness (growing glints), poison (acid sparks spiralling up into a
// green burst), silence (the same in white), confusion (rings swirling over the head with violet stars riding
// them, the Infinity Engine's own look) and a spell mantle when magic resistance stops a spell. Every
// effect is a small particle system whose timings, rates, speeds, sizes and colours follow the matching
// Neverwinter Nights effect models (numbers only; the art is ours, tools/make_statusfx_art.py). The other
// colour glows of timed spells (taunt, ...) run for a moment and stop.
// Presentation only: states, effects, saves and scripts stay the engine's. Pure logic (no engine).
#pragma once
#include <algorithm>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace pstf::statusfx {

// Atlas cells (tools/make_statusfx_art.py, data/statusfx_atlas.bin).
enum Cell : uint8_t {
  kGlint = 0,   // 4 frames
  kDust = 4,
  kStreak = 5,
  kBurst = 6,
  kShard = 7,   // spell mantle pane
  kBolt = 8,    // 4 variants
  kRing = 12,   // 4 frames
  kSmoke = 16,  // 8 frames
  kFire = 24,   // 8 frames, own colour
  kSkull = 32,  // 2 variants, own colour, normal blend
  kGlow = 34,
  kWisp = 35,   // 4 frames
  kIce = 40,    // 4 variants, normal blend (tinted)
  kDrop = 44,   // 2 variants, normal blend, bead at the top (mode 4: flies bead first)
  kBubble = 46,
  kFlake = 47
};
constexpr int kAtlasCell = 128, kAtlasCols = 8, kAtlasRows = 6;

// Flipbooks (tools/make_vfx_atlas.py STRIPS, data/vfx_atlas.bin): simulated fire, explosion and smoke, the
// screaming skull, acid. Colour premultiplied by alpha; neighbouring frames are blended when drawn.
enum Strip : uint8_t {
  kNoStrip, kFlameStrip, kLickStrip, kBoomStrip, kSmokeStrip, kSplatStrip, kDripStrip, kSkullStrip,
  kChunkStrip, kOrbStrip, kGlowFlameStrip,  // magic cold and magic fire
  kStripCount
};
struct StripDef {
  int x, y, w, h, cols, n;  // first cell, cell size (px), cells per row, frames
};
extern const StripDef kStrips[kStripCount];
constexpr int kVfxW = 2048, kVfxH = 3200;

// Baldur's Gate II's own art for horror and confusion is the engine's VVC files (override\PFG2HORR.VVC,
// PFG2CONF.VVC), not a statusfx flipbook. The module adds and removes those on the creature from its
// STATE bits; their light, bloom and HD frames are the engine's. This pure helper says which to draw.
constexpr const char* kBg2HorrorVvc = "PFG2HORR";
constexpr const char* kBg2ConfusionVvc = "PFG2CONF";

// Drawn by a shader of their own: what is behind them bent (heat haze, shock wave, frost), or an electric arc.
enum class WarpKind : uint8_t { None, Haze, Shock, Frost, Arc };

// Fear .. Mantle: states and spell resistance. Burn .. Daze: a hit of one damage type (DamageFx).
enum class Fx : uint8_t {
  Fear, Stun, StunLoop, Blind, Acid, Sonic, Mantle,
  Confuse,  // a loop: swirling rings and stars over the head while the creature is confused
  Burn, Spectral, Frost, Rime, Shock, Corrode, Toxin, Daze,
  Blast, Flare,  // Burn's fire for Ignus' weapon actions: a bursting fireball; flames that shoot up the body, blue at the heart
  Count
};
const char* FxName(Fx f);
bool FxFromName(const std::string& name, Fx* out);  // any case
bool IsLoop(Fx f);       // runs until stopped (Fear, StunLoop, Confuse)
float FxLength(Fx f);    // s an impact emits (loops: one cycle)

// STATE.IDS bits drawn by this module.
constexpr uint32_t kStatePanic = 0x4, kStateStunned = 0x8, kStateDead = 0x800, kStateSilenced = 0x1000,
                   kStatePoisoned = 0x4000, kStateBlind = 0x40000,
                   kStateConfused = 0x80000000u;  // op 128 (tbc/conditions.h "Confused")

struct Rng {
  uint32_t s = 0x2545F491u;
  float Next();  // [0, 1)
  float Range(float lo, float hi) { return lo + (hi - lo) * Next(); }
};

// Metres from the owner's feet: x right, y away from the viewer, z up (NWN model space).
struct Particle {
  float x = 0, y = 0, z = 0;
  float vx = 0, vy = 0, vz = 0;
  float age = 0, life = 1;
  float size0 = 0.1f, size1 = 0.1f;  // metres
  float a0 = 1, a1 = 1;              // alpha from start to end
  float fade_in = 0;                 // s
  float hold = 0;                    // 0..1 of the life the alpha stays a0 before it moves to a1
  float r0 = 1, g0 = 1, b0 = 1, r1 = 1, g1 = 1, b1 = 1;
  float rot = 0, vrot = 0;           // radians, rad/s
  float spin = 0;                    // rad/s the position turns about the owner's vertical axis (inherit_local)
  float drag = 0;                    // 1/s
  uint8_t cell = 0, frames = 1;
  float fps = 0;                     // 0: frame0 for life
  uint8_t frame0 = 0;
  uint8_t mode = 0;                  // 0 sprite, 1 streak along the velocity, 2 floor ring, 3 mantle pane,
                                     // 4 turned along the velocity at its own aspect (drops), 5 bolt flicker,
                                     // 7 a dash along rot (confusion's ring lines), 8 a star's points along rot
  bool additive = true;
  float theta = 0, rad0 = 0, rad1 = 0, close_t = 0.3f;  // mode 3: angle about the owner, radius rad0 -> rad1
  float trail = 0, trail_acc = 0;    // fire puffs per second left behind (burning skulls)
  float trail_until = 0;             // s of its life it trails fire
  // Point-to-point (NWN p2p, gravity type): pulled at `grav` m/s^2 toward a target that turns about the
  // owner's vertical axis: target = rot_z(tphase + tspin * age) * (tx, ty) + (0, 0, tz).
  float grav = 0, tx = 0, ty = 0, tz = 0, tphase = 0, tspin = 0;
  int32_t owner = -1;
  float delay = 0;                   // s before it shows (mantle panes in turn)
  float gz = 0;                      // m/s^2 along z (negative: falls)
  bool floor = false;                // stops on the floor (z = 0): slides a little and lies there
  // flipbooks (strip != kNoStrip; cell/frames/fps above are not used): size0/1 = the cell's height in metres
  uint8_t strip = kNoStrip;
  float sframe = 0, sfps = 0;        // first frame, frames/s (0: the whole strip once over its life)
  bool still = false;                // one frame (sframe) for life: a variant
  bool base = false;                 // stands on its point instead of being centred on it (flames)
  bool mono = false;                 // recoloured: the tint by brightness, white-hot where brightest
  float lit = 0;                     // 0 shines by itself .. 1 only as bright as the scene where it is
  bool acid = false;                 // a run (mode 6: thread from top_z down to z) lets go a drop, a drop makes a puddle
  float top_z = 0;
  float ttl = 1e9f;                  // s left of its effect's kShowTime
  bool haunt = false;                // the fear skull: hangs there until Stop, then tears apart over kHauntEnd
  WarpKind warp = WarpKind::None;    // Arc: from x, y, z to tx, ty, tz
  // Confusion: a star rides ring `ring` (SwirlPoint), at the point the ring's head was at `ring_t0` + its age,
  // `ring_off` radians behind it. swirl = one of the confusion's particles (they fade out together at Stop);
  // dim_back = drawn dimmer on the far side of the head.
  int8_t ring = -1;
  float ring_t0 = 0, ring_off = 0;
  bool swirl = false, dim_back = false;
};

// Confusion's rings: kSwirlRings of them over the head, each tilted its own way and turning about the vertical;
// the point of ring k that its head reaches `t` s into the effect, `off` radians behind the head, metres from the feet.
constexpr int kSwirlRings = 3;
constexpr float kSwirlZ = 0.3f;     // the rings' centre over the head
constexpr float kSwirlR = 0.46f;    // their radius (the reference: rings about as wide as the shoulders)
constexpr float kSwirlGrow = 0.5f;  // s the rings take to open from a third of their size
void SwirlPoint(int k, float t, float off, float* x, float* y, float* z);

struct Instance {
  Fx fx = Fx::Fear;
  int32_t owner = -1;
  float t = 0;          // s since start
  bool stopping = false;
  float acc[6] = {};    // emitter accumulators
  bool fired = false;   // one-shot parts done (detonations)
  float power = 1.0f;   // damage hits: more and bigger particles for a heavier hit (DamagePower)
  float size = 1.0f;    // hit visuals: an extra size factor for the particles (a save that held shows it smaller)
  int amount = 0;       // damage hits: the HP behind it (hits that came together add up)
  float burst = 0;      // the power its one-shot burst went off with
};

// Where a creature is drawn: feet (area px) and the engine's overhead text height (px above the feet).
struct Anchor {
  float x = 0, y = 0;
  float head_px = 70;
};

// One textured quad, area px (centre), rotation in radians (screen, clockwise), cell = atlas index.
struct Quad {
  float x, y, w, h, rot;
  uint8_t cell;
  float r, g, b, a;
  bool additive;
  uint8_t strip = kNoStrip;
  float frame = 0;   // strips: the fraction blends into the next frame
  bool mono = false;
  float lit = 0;
  uint8_t layer = 2; // draw order: 0 smoke and floor, 1 flames, 2 additive sprites, 3 normal-blend ones
  int16_t slot = -1; // the owner's draw slot this frame (engine::CreatureDrawSlot), -1 = unknown:
                     // the shader anchors the quad's occlusion to it (issue #2)
  uint32_t wall = 0; // the wall polygons in front of its owner (engine::WallMask bits)
};
// A bent patch of the scene or an arc, area px.
struct Warp {
  WarpKind kind;
  float x, y, w, h;    // centre and size; Arc: start (x, y) -> end (x2, y2), w = its width
  float x2 = 0, y2 = 0;
  float a = 1;         // strength 0..1
  float f = 0;         // 0..1 of its life (Shock: how far the ring is)
  float age = 0, seed = 0;
  uint32_t wall = 0;   // as Quad::wall; a spell's own warps have none (no feet to go by)
  int16_t slot = -1;   // as Quad::slot
};

// The IE 3/4 view, ~35 degrees down: a height z rises z * cos, depth y rises y * sin.
constexpr float kCosE = 0.819f, kSinE = 0.574f;
constexpr float kSmallBoost = 1.8f;  // small particles' size over NWN's (System::Draw)
// Every effect but a state's loop is gone this long after its hit, whatever its particles' own lives (and what they
// turn into: a run of acid, its drop, the puddle): the last kShowFade s it fades out. A hit is a moment, not a state.
constexpr float kShowTime = 1.8f, kShowFade = 0.35f;
constexpr float kHauntEnd = 0.9f;  // s the fear skull takes to tear apart
constexpr float kHeadM = 1.75f;  // the NWN head attach point of a human, metres above the feet
// Px per metre for a creature whose overhead text sits head_px above its feet (the top of its frame ~ 1.9 m).
float PxPerMetre(float head_px);

class System {
 public:
  float scale = 1.0f;  // ini size / 100
  size_t max_particles = 4000;
  Rng rng;
  std::vector<Instance> inst;
  std::vector<Particle> p;

  void Start(Fx fx, int32_t owner, float power = 1.0f, float size = 1.0f);
  void Stop(Fx fx, int32_t owner);           // a loop stops emitting; its particles finish
  bool Active(Fx fx, int32_t owner) const;   // emitting (not stopping)
  int Count(int32_t owner) const;            // particles of that owner
  void Update(float dt);
  void Clear() {
    inst.clear();
    p.clear();
  }
  void Forget(int32_t owner);  // creature gone or left the area
  // Quads of one owner in draw order (Quad::layer) and, when asked for, its warps.
  void Draw(int32_t owner, const Anchor& a, std::vector<Quad>* out, std::vector<Warp>* warps = nullptr) const;

 private:
  float ttl_ = 1e9f;  // for the particles being emitted
  Particle& Add(int32_t owner);
  void Emit(Instance& in, float t0, float t1);
};

// --- which state draws what ----------------------------------------------------------------------------
struct Toggles {
  bool fear = true, stun = true, blind = true, poison = true, silence = true, confusion = true;
};
// The VVCs to have on the creature: [statusfx] bg2 with the matching sub-switch and STATE bit. Death
// clears both. The caller (the module) suppresses its own fear/confusion particles while bg2 is on.
struct Bg2Rings {
  bool horror = false, confusion = false;
};
Bg2Rings Bg2RingsFor(uint32_t state, const Toggles& on, bool bg2);
// Starts and stops effects from each creature's STATE bits: a new state plays its impact (and its loop,
// held while the state lasts); one without a loop plays its impact again every `repeat` s (0 = once).
class Watcher {
 public:
  Toggles on;
  float repeat = 6.0f;
  void Step(int32_t id, uint32_t state, double now, System* sys);
  void Forget(int32_t id) { s_.erase(id); }
  void Clear() { s_.clear(); }
  uint32_t Bits(int32_t id) const;
  // The creatures still in the area this scan: everyone else (removed from the object list, vanished) is
  // forgotten here and in `sys`, loops and particles at once. -> how many went.
  int Keep(const std::set<int32_t>& present, System* sys);
  size_t Tracked() const { return s_.size(); }

 private:
  struct S {
    uint32_t bits = 0;
    double last[6] = {};
  };
  std::map<int32_t, S> s_;
};

// --- paralysis pulse -------------------------------------------------------------------------------------
// Brightness of the yellow glow `t` s after it began, 0.25 .. 1: starts at full (the moment it takes hold), then breathes.
constexpr float kPulseSeconds = 1.6f;
float PulseAt(double t);
// Is a creature blit with its draw point at (ax, ay) the creature standing at (x, y)? (no draw hook to tell us who it is)
// Floating ones (Morte) are drawn above their spot.
constexpr bool SameFeet(int ax, int ay, int x, int y) {
  return ax - x <= 2 && x - ax <= 2 && ay - y <= 2 && y - ay <= 48;
}

// --- damage hits --------------------------------------------------------------------------------------
// Damage type bits (CGameEffectDamage param2 >> 16, IESDP opcode 12, PST): the effects of a hit, in this
// order: magic fire 0x200 Spectral, magic cold 0x400 Rime, fire 0x8 Burn, cold 0x2 Frost, electricity 0x4
// Shock, acid 0x1 Corrode, poison 0x20 Toxin, stunning 0x800 Daze. Weapon damage (crushing 0, piercing 0x10,
// missile 0x80, slashing 0x100) and plain magic 0x40 have none. -> how many written (<= 8).
int DamageFx(uint32_t bits, Fx out[8]);
bool IsDamageFx(Fx f);
// How heavy a hit of `amount` HP looks: under 5 minor (0.35 .. 0.5), 10 medium (1), 20 or more a lot (2).
float DamagePower(int amount);
// Size of a hit effect of that power (medium = 1).
inline float PowerSize(float power) { return 0.55f + 0.45f * power; }
// A hit at `strength` of the common one (1 = full, 0.5 = the save held): its power (fewer particles, a dimmer light)
// and the extra size factor that keeps the drawn growth at PowerSize(base) * strength.
inline void HitStrength(float base, float strength, float* power, float* size) {
  const float s = std::clamp(strength, 0.05f, 4.0f);
  *power = base * s;
  *size = PowerSize(base) * s / PowerSize(*power);
}

// The Icewind Dale hit art (data/override: PFFIREH.VVC etc., copied from DMGTYPES rows by
// tools/import_iwd_damage_hits.py): the hit VVC, the lingering BAM, the hit WAV and the CGameSprite effect.
enum class IwdHit : uint8_t { None, Fire, Cold, Electricity, Acid };
struct IwdHitArt {
  int row;           // DMGTYPES row
  uint8_t effect;    // CGameSprite::EFFECT_* (1 flames, 2 sparks, 3 cold, 4 acid)
  const char* vvc;   // ANIMATION1 with the PF prefix
  const char* linger;// ANIMATION2 with the PF prefix, "" for none
  const char* sound; // hit WAV with the PF prefix
};
IwdHit IwdHitFor(Fx f);  // Burn/Spectral -> fire, Frost/Rime -> cold, Shock -> electricity, Corrode -> acid, others None
const IwdHitArt* IwdHitArtOf(IwdHit h);

// The light a damage hit throws (lighting module flash, core/flash_lights.h): colour, radius px, height px,
// rise s, fade s, flicker (0 steady, 1 fire, 2 strobe).
struct HitLight {
  float r, g, b, radius, z, attack, decay;
  int flicker;
};
bool DamageLight(Fx f, HitLight* out);

// Starts the hit effects one damage event earns: the same effect on the same creature within `gap` s grows
// the running one instead (several dice of one spell): their damage adds up, and when that makes it a much heavier hit
// the burst goes off again at the new size. -> effects newly started or gone off again.
class HitThrottle {
 public:
  float gap = 0.35f;
  int Hit(int32_t owner, uint32_t bits, int amount, double now, System* sys, Fx started[8]);
  void Forget(int32_t owner);
  void Clear() { last_.clear(); }

 private:
  std::map<std::pair<int32_t, int>, double> last_;
};

// --- distortion on the engine's own spell effects ---------------------------------------------------------
// data/spellwarp.tsv rows: BAM pattern ('?' = any one char), haze | shock | frost, size % of the drawn frame, strength %.
struct SpellWarpRow {
  std::string pattern;
  WarpKind kind;
  float size, strength;
};
std::vector<SpellWarpRow> ParseSpellWarps(const std::string& text);
struct SpellDraw {  // one effect cell the engine drew this frame, area px
  std::string resref;
  float x, y, w, h;  // centre, size
};
// Haze and frost lie over the effect while it is drawn. Shock: one wave when the effect appears, from where it did;
// the same BAM within 96 px counts as still there until it has been gone for half a second.
class SpellWarps {
 public:
  std::vector<SpellWarpRow> rows;
  uint64_t shocks = 0;  // waves started
  void Step(const std::vector<SpellDraw>& draws, double now, std::vector<Warp>* out);
  void Clear() { live_.clear(); }

 private:
  struct Live {
    std::string resref;
    float x, y, size, strength;
    double born, seen;
  };
  std::vector<Live> live_;
};

// --- the engine's colour glows ---------------------------------------------------------------------------
struct EffectInfo {
  uint64_t key = 0;
  int opcode = -1;
  uint32_t type = 0;  // 4096 running timed, 6/7/8 delayed
  bool equipped = false;
  std::string parent, res;  // upper case
};
struct CutPlan {
  std::vector<uint64_t> expire;  // colour glows to end now
  std::vector<uint64_t> blank;   // pending op 369 overlays to play the blank BAM instead
};
inline bool IsGlowOpcode(int op) { return op == 8 || op == 9 || op == 51 || op == 52 || op == 61; }
// State opcodes whose glows (and overlays) this module replaces with its own visual.
bool ReplacedStateOpcode(int op, const Toggles& on);
constexpr const char* kBlankBam = "PFVBLANK";

// Timed colour glows (spells, potions, weapon hits; not an equipped item's own glow) end `cut_after` s after
// they started; those of a spell that also gives a state drawn here end at once. A pending sticky overlay
// (op 369) of a blinding spell plays nothing (our blind visual replaces it).
class GlowCutter {
 public:
  float cut_after = 2.0f;  // 0 = leave other glows alone
  Toggles on;
  CutPlan Plan(int32_t id, const std::vector<EffectInfo>& effs, double now);
  void Forget(int32_t id);
  size_t Tracked() const { return first_.size(); }

 private:
  std::map<std::pair<int32_t, uint64_t>, double> first_;
};

}  // namespace pstf::statusfx
