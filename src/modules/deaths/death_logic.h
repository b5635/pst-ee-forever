// SPDX-License-Identifier: GPL-2.0-or-later
// How a body looks as it dies: torn to pieces, turned to stone, frozen, burnt, struck by lightning, eaten by acid. Pure rules: which
// death it is, what the body looks like at each moment of it, the pieces that fly. Only pictures: the engine's corpse, loot, scripts
// and rules stay as they are, and nothing here stands in anybody's way.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace pstf::deaths {

enum class Death : uint8_t { None, Gibs, Break, Stone, Ice, Burnt, Shocked, Acid, Count };
const char* DeathName(Death d);

// What a body is made of, for this (gore::Material folded): flesh has blood in it, Hard breaks like bone, stone or metal,
// Thin (spirits, shadows, fire, empty armour) has nothing that could fly.
enum class Body : uint8_t { Flesh, Hard, Thin };

struct Options {
  bool gibs = true, stone = true, elements = true;
};
// The death of a killing blow. `bits` = the damage type (param2 >> 16), `hp_left` = the hit points it left. Pieces: BG2's rule
// (CGameEffectDamage::ApplyEffect, lin 21F1B0): crushing, piercing or slashing and under -8. The elements: any killing blow.
// Party members are raised again, so they keep their body: only the marks of fire and lightning.
constexpr int kGibsBelow = -8;
Death DeathOf(uint32_t bits, int hp_left, Body body, bool party, const Options& o);
bool Allowed(Death d, const Options& o);

// The body at `t` seconds of its death. All 0..1.
struct Look {
  float stone = 0, ice = 0, burnt = 0, ember = 0, acid = 0;  // how far it has turned
  float rot = 0;     // how much of it has rotted away
  float crack = 0;   // cracks before it breaks
  bool hold = false;     // it stands still as it was when it died (frame 0 of its fall)
  bool shaded = false;   // any of the above is to be drawn
  bool gone = false;     // not drawn any more
};
Look LookAt(Death d, float t, bool party);
// The moment the body breaks up (s), below 0 = it never does. Gibs and Break: at once.
float BreakAt(Death d, bool party);
// Lightning still runs through it: how many frames back from its last one the lying body shows now, 0 = lies still.
int Twitch(float t, int length, uint32_t seed);
// True while the body is drawn at its own depth among the living: on its feet, falling, or in flying pieces. A lying one is drawn under
// everybody, as the engine does it.
bool Upright(Death d, float t, bool party);

// --- pieces ----------------------------------------------------------------------------------------------
struct Rng {
  uint32_t s = 0x9E3779B9u;
  float Next();
  float Range(float lo, float hi) { return lo + (hi - lo) * Next(); }
};

constexpr int kGibFrames = 30, kGibTurn = 6;  // SPBLOOD: five kinds of piece, six frames each
constexpr int kChunkFirst = 30, kChunks = 30;  // SPCHUNKS, each its own
constexpr float kStays = 1e9f, kChipLife = 1.8f;
struct Piece {
  float x = 0, y = 0, z = 0;     // floor point (area px) and height above it
  float vx = 0, vy = 0, vz = 0;  // px/s
  float turn = 0, spin = 0;      // radians, rad/s
  float age = 0, life = 0, fade = 2;  // s
  float scale = 1;
  float r = 1, g = 1, b = 1;
  float drip = 0;                // s until the next drop of blood falls off it
  int32_t owner = -1;            // the creature it comes from
  int frame = 0, first = 0;      // atlas picture; a gib turns through first .. first + 5
  bool gib = false, landed = false;
  int bounces = 0;
  float Alpha() const;
};
struct Splash {  // a gib hits the floor or drips on its way: the gore module's blood
  float x, y, z;
  bool landed;
  int32_t owner = -1;
};

class Pieces {
 public:
  Rng rng;
  size_t most = 900;
  std::vector<Piece> p;
  // What is left of `owner`'s body at (x, y), `height` px tall: it stays as long as the corpse does (Release).
  // BG2's nine pieces and one more (CGameSprite::Shatter).
  void Gibs(int32_t owner, float x, float y, float height);
  // The body falls to BG2's lumps of ice or stone (SPCHUNKS). `burst` = how hard they fly (1 = a statue that breaks by itself).
  void Shatter(int32_t owner, float x, float y, float height, Death d, float burst);
  // A blow of cold knocks a few lumps of ice off a creature. Gone within kChipLife.
  void Chips(int32_t owner, float x, float y, float height, float power);
  void Step(float dt, std::vector<Splash>* blood);
  void Release(int32_t owner);  // the corpse is gone: its pieces fade
  void Settle(int32_t owner);   // they lie there already (a body found dead after a load)
  void Clear() { p.clear(); }

 private:
  Piece& Add();
};

// --- gibs.bin / HDS frames ---------------------------------------------------------------------------------
struct Atlas {
  struct Frame {
    int x = 0, y = 0, w = 0, h = 0;  // texels
    float cx = 0, cy = 0;            // the centre, texels from x, y
  };
  int w = 0, h = 0;
  float scale = 1;  // texels per area px
  std::vector<Frame> frames;
  std::vector<uint8_t> rgba;  // straight alpha
};
bool ParseGibs(const std::vector<uint8_t>& file, Atlas* out);  // tools/death_art.py
// A BC3 picture (w x h, whole blocks) into rgba at `stride` bytes a row.
void DecodeBc3(const uint8_t* in, int w, int h, uint8_t* out, int stride);

// Who dies how, kept while the area is shown.
struct Corpse {
  int32_t id = -1;
  Death death = Death::None;
  bool party = false;
  double t0 = 0;
  uint32_t seed = 1;
  bool broken = false;   // its pieces have flown (or it was out of sight when they would have)
};

}  // namespace pstf::deaths
