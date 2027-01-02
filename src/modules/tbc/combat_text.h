// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Combat text ([tbc] combat_text), BG3 style (reference: youtube.com/watch?v=mfZz9N57glw, read at 5 and 60 fps):
// nothing rises. A line appears where the creature's head was (a fixed world point: the creature may walk away),
// sits there and fades out. Lines of one creature share that point and stack upward from just above the head: a
// new line takes the lowest free slot, so nothing drops onto the body or the feet. A neighbour's lines count only
// when they would really run into ours (CtOverlapX on the text widths): then we share their rows, else creatures
// side by side keep their lines level over their own heads.
// Damage is a bare number, white for weapon damage and coloured by damage type, a heal a white "+N"; numbers glide
// out from the middle of the body and stop at random spots round it; a weapon hit's numbers of one colour within kCtMergeMs are one
// number (a dagger's 1d6 + 1 shows "7", not "6 1"); spell and heal numbers each show alone (Magic Missile's bolts).
// "Miss!" or "Critical Miss!" (never both), "Critical Hit!" in red. A buff or debuff shows its name
// when it starts; when it ends the name shows again and a line is drawn through it from left to right.
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "core/text_en.h"

namespace pstf::tbc {

constexpr uint32_t kCtFadeInMs = 120;
constexpr uint32_t kCtFadeOutMs = 2300;   // fully shown until here (the clip: ~2.4 s, then a 0.5 s fade)
constexpr uint32_t kCtLifeMs = 2800;
constexpr uint32_t kCtStrikeDelayMs = 300;  // a status that ends: shown plain, then struck through
constexpr uint32_t kCtStrikeMs = 400;       // the line crosses the name in this time
constexpr uint32_t kCtMergeMs = 100;        // weapon numbers of one creature, kind and colour this close add up: 6 + 1 -> "7"
constexpr uint32_t kFloaterWeaponHit = 3;  // AddToFloaterList type of a weapon hit's damage (spell/script damage: 2)
constexpr int kCtLines = 24;                // on screen at once (UI menus PSTF_CT1..N)
constexpr int kCtSegs = 4;                  // numbers in one row
// Damage numbers: PTSERIF. The game's VOLLKORN has old-style figures, its "1" is a short capital I.
constexpr const char* kCtNumFont = "PTSERIF";
constexpr int kCtSlots = 6;                 // lines over one creature
constexpr int kCtLinePx = 26;               // UI px between slots (slot n is n * this ABOVE slot 0)
constexpr int kCtAboveHeadPx = 20;          // world px from the overhead-text point up to slot 0
constexpr int kCtNearY = 90;  // a new stack this close in height to a line it would run into shares its rows

enum class CtKind : uint8_t { Text, Crit, Miss, Damage, Heal, StatusOn, StatusOff };

// Text colours as the UI wants them: 0xBBGGRR.
constexpr uint32_t Bgr(int r, int g, int b) {
  return (static_cast<uint32_t>(b) << 16) | (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(r);
}
constexpr uint32_t kCtWhite = Bgr(236, 232, 224);   // BG3's warm white
constexpr uint32_t kCtNumber = Bgr(255, 255, 255);  // weapon damage
constexpr uint32_t kCtRed = Bgr(214, 34, 30);       // "Concentration Broken!" / "Critical Hit!"
constexpr uint32_t kCtHeal = Bgr(255, 255, 255);  // heals: white "+N"
inline std::string HealText(int v) { return "+" + std::to_string(v); }

// Damage and heal numbers (reference clip at 25-30 fps: the dagger's 12 at 0:10, Magic Missile's 3 5 3 at 0:41):
// a number appears at the middle of the body, glides out ~30 px with an ease-out in kCtDriftMs and stops, then sits
// until it fades. Each number stops at a random spot round the body; it may cover a little of another number
// (kCtCoverMax), never so much that one cannot be read. Offsets are world px at zoom 1.
constexpr uint32_t kCtDriftMs = 300;
// Where a number may stop, from the middle of the body: mostly up and to the sides, a little down (not onto the legs
// or a neighbour's head). Never nearer than kCtMinGlide: it must be seen to fly out.
constexpr int kCtSpotX = 44, kCtSpotUp = 62, kCtSpotDown = 18, kCtMinGlide = 24;
constexpr int kCtSpotTries = 48;         // random spots looked at; the second half of them from a region half as large again
constexpr double kCtCoverMax = 0.2;      // the part of the smaller number another may cover
constexpr int kCtGlyphH = 20;            // how tall the digits are (26 pt)
// The share of the smaller of two boxes (centres, widths, both kCtGlyphH tall) the other one covers, 0..1.
inline double CtCover(int ax, int ay, int aw, int bx, int by, int bw) {
  const int ix = std::min(2 * ax + aw, 2 * bx + bw) - std::max(2 * ax - aw, 2 * bx - bw);  // in half px
  const int iy = 2 * kCtGlyphH - 2 * std::abs(ay - by);
  const int w = std::min(aw, bw);
  return ix <= 0 || iy <= 0 || w <= 0 ? 0.0 : (ix / 2.0) * (iy / 2.0) / (static_cast<double>(w) * kCtGlyphH);
}
// Share of the glide done at ms since the number appeared (ease-out cubic).
inline double CtDrift(uint32_t ms) {
  if (ms >= kCtDriftMs) return 1.0;
  const double t = 1.0 - static_cast<double>(ms) / kCtDriftMs;
  return 1.0 - t * t * t;
}

// Damage type bits (the damage effect's param2 high word, IESDP opcode 12) -> the number's colour.
// Weapon damage (crushing 0, piercing 0x10, slashing 0x100, missile 0x80) stays white.
inline uint32_t DamageColor(uint32_t bits) {
  if (bits & (0x8 | 0x200)) return Bgr(246, 124, 40);    // fire, magic fire
  if (bits & (0x2 | 0x400)) return Bgr(124, 204, 246);   // cold, magic cold
  if (bits & 0x4) return Bgr(86, 146, 255);              // electricity
  if (bits & 0x1) return Bgr(176, 214, 44);              // acid
  if (bits & 0x20) return Bgr(96, 184, 64);              // poison
  if (bits & 0x40) return Bgr(214, 72, 60);              // magic (BG3 force)
  if (bits & 0x800) return Bgr(156, 112, 224);           // stunning
  return kCtNumber;
}

// What an attack roll shows over its target: "" for a plain hit (its damage number says it), "Miss!" or
// "Critical Miss!" (one of them), "Critical Hit!". Blocked / takedown outcomes (1, 2) have their own lines.
inline const char* AttackText(bool hit, bool crit, int roll, int outcome) {
  if (outcome != 0) return "";
  if (!hit) return roll == 1 ? Tx(T::ct_crit_miss) : Tx(T::ct_miss);
  return crit || roll == 20 ? Tx(T::ct_crit_hit) : "";
}
inline CtKind AttackKind(const char* text) {
  return std::strcmp(text, Tx(T::ct_crit_hit)) == 0 || std::strcmp(text, Tx(T::ct_crit_miss)) == 0 ? CtKind::Crit
                                                                                                     : CtKind::Miss;
}

// Trip / Knockdown: the swing missed, it hit and the target saved, or the target went down.
enum class TakedownResult : uint8_t { Missed, Failed, Success };
inline std::string TakedownText(const char* name, TakedownResult r) {
  return Txf(r == TakedownResult::Missed ? T::ct_takedown_missed : r == TakedownResult::Failed ? T::ct_takedown_failed
                                                                                               : T::ct_takedown_success,
             {name});
}

// The engine's rising messages: "Damage: 7" (damage effects), "Heal: 3" (heals, and a heal through a damage
// effect in PST), anything else (spell names, script text) as it is. -> kind and, for numbers, the value.
// The words are the engine's own (dialog.tlk, the game's language): engine.heal is what a translation names it.
// The number of a heal the engine posts no floater for. ea 2 = the party: the engine's own job (it says nothing on a menu screen).
// vis = the party's sight of the creature (-1 unreadable: shown); mine = this PC runs it, the other PCs are told.
constexpr bool HealNumberShows(int ea, int vis, bool mine) { return ea != 2 && vis != 0 && mine; }

struct FloaterParse {
  CtKind kind = CtKind::Text;
  int value = 0;
};
inline FloaterParse ParseFloater(const std::string& text, bool in_damage) {
  FloaterParse p;
  size_t end = text.size();
  while (end > 0 && text[end - 1] == ' ') --end;
  size_t start = end;
  while (start > 0 && text[start - 1] >= '0' && text[start - 1] <= '9') --start;
  const bool number = start < end && start > 0 && (text[start - 1] == ' ' || text[start - 1] == ':');
  if (!number) return p;
  const int v = std::atoi(text.c_str() + start);
  const std::string heal = Tx(T::engine_heal);
  if (!heal.empty() && text.compare(0, heal.size(), heal) == 0) {
    p.kind = CtKind::Heal, p.value = v;
  } else if (in_damage) {
    p.kind = CtKind::Damage, p.value = v;
  }
  return p;
}

// The engine's feedback lines over a creature lose its name (" Casts Magic Missile : Morte"): trimmed; a cast
// keeps only the spell's name, as BG3 names the action.
// An innate spell's line has no "Casts" ("Litany of Curses : Hive Thug"): the name before a " : " that no number follows.
// *cast (optional) = it was a cast's line.
inline std::string CleanFloaterText(const std::string& text, bool* cast = nullptr) {
  size_t a = 0, b = text.size();
  while (a < b && (text[a] == ' ' || text[a] == '	')) ++a;
  while (b > a && (text[b - 1] == ' ' || text[b - 1] == '	')) --b;
  std::string t = text.substr(a, b - a);
  const std::string casts = Tx(T::engine_casts);  // "Casts " in English (the engine's word, dialog.tlk)
  if (!casts.empty() && t.compare(0, casts.size(), casts) == 0) {
    const size_t c = t.find(" : ");
    t = t.substr(casts.size(), c == std::string::npos ? std::string::npos : c - casts.size());
    if (cast) *cast = true;
  } else if (const size_t c = t.find(" : "); c != std::string::npos && c > 0 && c + 3 < t.size() && t[0] != '"' &&
                                             !std::strchr("+-0123456789", t[c + 3])) {
    t.resize(c);
    if (cast) *cast = true;
  }
  return t;
}

// A cast on oneself: the cast's line over the caster said the spell's name, so the buff that starts from it does not say
// it again. The effect may land a while after the cast (Shield 1.5 s); past this long the name is news again.
constexpr uint32_t kCtCastSaidMs = 6000;
// The other way round too: Black-Barbed Shield is on a moment before the cast's line comes, so that line stays away.
constexpr uint32_t kCtStatusSaidMs = 1500;
struct CastSaid {
  std::string name;
  uint32_t t0 = 0;
  bool Covers(const std::string& status, uint32_t now, uint32_t within = kCtCastSaidMs) const {
    return !name.empty() && name == status && now - t0 < within;
  }
};

// Opacity of a line (all its parts), 0..1.
inline double CtAlpha(uint32_t ms) {
  if (ms >= kCtLifeMs) return 0.0;
  if (ms < kCtFadeInMs) return static_cast<double>(ms) / kCtFadeInMs;
  if (ms >= kCtFadeOutMs) return static_cast<double>(kCtLifeMs - ms) / (kCtLifeMs - kCtFadeOutMs);
  return 1.0;
}
// How much of an ended status's name is struck through, 0..1.
inline double CtStrike(uint32_t ms) {
  if (ms <= kCtStrikeDelayMs) return 0.0;
  const uint32_t t = ms - kCtStrikeDelayMs;
  return t >= kCtStrikeMs ? 1.0 : static_cast<double>(t) / kCtStrikeMs;
}

struct CtSeg {
  std::string text;  // "@123" = TLK strref 123 (the UI fetches it)
  uint32_t color = kCtWhite;
  int value = -1;    // a damage/heal number (>= 0)
  bool weapon = false;  // a weapon hit's damage: weapon numbers of one colour close together add up (spells never)
  uint32_t t = 0;    // ms when it appeared (set by Add)
};
struct CtLine {
  int32_t id = -1;        // the creature it is about
  int ax = 0, ay = 0;     // world point of slot 0 (fixed when the creature's first line appeared); a number: its start
  int ex = 0, ey = 0;     // a number: where it glides to, from (ax, ay) (a random spot)
  int slot = 0;           // 0 just above the head; higher slots stack upward (kCtLinePx each)
  int w = 0;              // estimated width (CtLineWidth), world px at zoom 1
  uint32_t t0 = 0;        // ms when it appeared
  CtKind kind = CtKind::Text;
  std::vector<CtSeg> segs;
};

// A line's width as drawn (18 pt VOLLKORN text ~9 px a character, 26 pt numbers ~14 px a digit, 3 px between
// numbers; a TLK strref "@N" counts as 12 characters). An estimate: it only decides whether lines collide.
constexpr int kCtCharPx = 9, kCtDigitPx = 14, kCtNumGapPx = 3, kCtPadPx = 10;
inline int CtLineWidth(CtKind kind, const std::vector<CtSeg>& segs) {
  int w = 0;
  const bool num = kind == CtKind::Damage || kind == CtKind::Heal;
  for (size_t i = 0; i < segs.size(); ++i) {
    const std::string& t = segs[i].text;
    const int chars = !t.empty() && t[0] == '@' ? 12 : static_cast<int>(t.size());
    w += chars * (num ? kCtDigitPx : kCtCharPx) + (i > 0 ? kCtNumGapPx : 0);
  }
  return w;
}
// Two lines centred at ax with widths wa and bx, wb collide (with kCtPadPx air between them).
inline bool CtOverlapX(int ax, int wa, int bx, int wb) { return 2 * std::abs(ax - bx) < wa + wb + 2 * kCtPadPx; }

// The lines on screen. Pure: the module gives it times, ids and world points.
class CombatTextBook {
 public:
  // A new line over creature `id`: (x, y) is its head point now for text, the middle of its body for a damage/heal
  // number (AddNumber; Merged() says it was added to an earlier number). -> the line (or the number it joined).
  const CtLine& Add(int32_t id, int x, int y, CtKind kind, CtSeg seg, uint32_t now) {
    Expire(now);
    merged_ = false;
    seg.t = now;
    if (IsNumber(kind)) return AddNumber(id, x, y, kind, std::move(seg), now);
    CtLine l;
    l.id = id, l.kind = kind, l.t0 = now, l.ax = x, l.ay = y;
    l.segs.push_back(std::move(seg));
    l.w = CtLineWidth(kind, l.segs);
    bool own = false;
    for (const CtLine& o : lines_)
      if (o.id == id && !IsNumber(o.kind)) l.ax = o.ax, l.ay = o.ay, own = true;  // the creature's stack keeps its point
    // A neighbour's line close in height that the new line would run into: share its rows (its height), keep our
    // own x. Neighbours whose lines do not touch ours keep their own heights and slots.
    // (numbers glide on their own and take no slot)
    auto collides = [&](const CtLine& o) { return !IsNumber(o.kind) && o.ay == l.ay && CtOverlapX(o.ax, o.w, l.ax, l.w); };
    if (!own)
      for (const CtLine& o : lines_)
        if (!IsNumber(o.kind) && std::abs(o.ay - y) < kCtNearY && CtOverlapX(o.ax, o.w, l.ax, l.w)) {
          l.ay = o.ay;
          break;
        }
    uint32_t used = 0;
    for (const CtLine& o : lines_)
      if ((o.id == id && !IsNumber(o.kind)) || collides(o)) used |= 1u << o.slot;
    l.slot = FirstFree(used);
    if (l.slot < 0) {  // full: the oldest line of the rows gives way
      for (auto it = lines_.begin(); it != lines_.end(); ++it)
        if ((it->id == id && !IsNumber(it->kind)) || collides(*it)) {
          l.slot = it->slot;
          lines_.erase(it);
          break;
        }
    }
    if (static_cast<int>(lines_.size()) >= kCtLines) lines_.erase(lines_.begin());
    lines_.push_back(std::move(l));
    return lines_.back();
  }
  void Expire(uint32_t now) {
    for (auto it = lines_.begin(); it != lines_.end();)
      it = now - it->t0 >= kCtLifeMs ? lines_.erase(it) : it + 1;
  }
  void Clear() { lines_.clear(); }
  void Seed(uint32_t s) { rng_ = s | 1u; }  // the end spots differ from game to game
  const std::vector<CtLine>& Lines() const { return lines_; }
  bool Merged() const { return merged_; }  // the last Add added its number to an earlier one
  static bool IsNumber(CtKind k) { return k == CtKind::Damage || k == CtKind::Heal; }
  // Where a line is drawn at `now`, world px: a number glides from its start toward its end spot; a text line sits
  // at its stack point (the caller adds its slot).
  static void Position(const CtLine& l, uint32_t now, int* x, int* y) {
    const double d = IsNumber(l.kind) ? CtDrift(now - l.t0) : 0.0;
    *x = l.ax + static_cast<int>(l.ex * d + (l.ex >= 0 ? 0.5 : -0.5));
    *y = l.ay + static_cast<int>(l.ey * d + (l.ey >= 0 ? 0.5 : -0.5));
  }
  static int FirstFree(uint32_t used) {
    for (int s = 0; s < kCtSlots; ++s)
      if (!(used & (1u << s))) return s;
    return -1;
  }

 private:
  // A damage/heal number over creature `id` whose body middle is (x, y) now. A weapon hit's number of the same kind
  // and colour within kCtMergeMs adds to the earlier weapon number (a dagger's 6 + 1 shows 7); spell, script and heal
  // numbers never add up (each Magic Missile bolt shows its own). Otherwise it is a new line that
  // glides to a random spot that covers at most kCtCoverMax of another number's end (any creature's); in a crowd, the
  // one that covers least.
  const CtLine& AddNumber(int32_t id, int x, int y, CtKind kind, CtSeg seg, uint32_t now) {
    const bool heal = kind == CtKind::Heal;
    if (seg.weapon && seg.value >= 0)
      for (auto it = lines_.rbegin(); it != lines_.rend(); ++it) {
        if (it->id != id || it->kind != kind || it->segs.empty()) continue;
        CtSeg& s = it->segs[0];
        if (s.weapon && s.value >= 0 && s.color == seg.color && now - s.t < kCtMergeMs) {
          s.value += seg.value;
          s.text = heal ? HealText(s.value) : std::to_string(s.value);
          it->w = CtLineWidth(it->kind, it->segs);
          merged_ = true;
          return *it;
        }
      }
    if (heal && seg.value >= 0) seg.text = HealText(seg.value);
    CtLine l;
    l.id = id, l.kind = kind, l.t0 = now, l.ax = x, l.ay = y;
    l.segs.push_back(std::move(seg));
    l.w = CtLineWidth(kind, l.segs);
    double best = 1e9;
    for (int k = 0; k < kCtSpotTries && best > kCtCoverMax; ++k) {
      const int grow = k < kCtSpotTries / 2 ? 2 : 3;
      const int dx = Between(-kCtSpotX * grow / 2, kCtSpotX * grow / 2), dy = Between(-kCtSpotUp * grow / 2, kCtSpotDown);
      if (dx * dx + dy * dy < kCtMinGlide * kCtMinGlide) continue;
      double worst = 0;
      for (const CtLine& o : lines_)
        if (IsNumber(o.kind)) worst = std::max(worst, CtCover(o.ax + o.ex, o.ay + o.ey, o.w, x + dx, y + dy, l.w));
      if (worst < best) best = worst, l.ex = dx, l.ey = dy;
    }
    if (static_cast<int>(lines_.size()) >= kCtLines) lines_.erase(lines_.begin());
    lines_.push_back(std::move(l));
    return lines_.back();
  }

  int Between(int lo, int hi) {
    rng_ ^= rng_ << 13, rng_ ^= rng_ >> 17, rng_ ^= rng_ << 5;
    return lo + static_cast<int>(rng_ % static_cast<uint32_t>(hi - lo + 1));
  }

  std::vector<CtLine> lines_;  // oldest first
  uint32_t rng_ = 0x2545F491u;
  bool merged_ = false;
};

}  // namespace pstf::tbc
