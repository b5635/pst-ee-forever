// SPDX-License-Identifier: GPL-2.0-or-later
// Swarms (BG3's swarm AI; pure, unit-tested): weak foes of one kind that stand next to each other in the turn order take
// their turns at the same time. Everybody keeps the initiative it rolled; the Director groups neighbours as a turn
// starts (director.h FormSwarm), so anyone else between two rats (a party member, a thug, a rat mage) splits them.
//
// Who is a swarm creature comes from the creature itself, read once as it joins the fight (python -I tools/swarm_scan.py
// = the survey these limits were picked from):
//   - hostile (EA >= 200), not in the party, with a shown name. Kind = that name, so the two zombie animations and male
//     and female citizens count as one kind, while a named one (Many-as-One) never goes with the cranium rats;
//   - no mage or priest spells: a caster's turn is worth watching alone (SPELRAT is also called "Cranium Rat");
//   - weak beside this party: max HP at most `hp_percent` of the living and dead members' average. Vermin of
//     kSwarmVerminHp or less always pass. A thug is an enemy of his own in the Hive and part of a mob in Curst;
//   - worth little XP beside this party, the game's own estimate of how dangerous it is: at most kSwarmXpPerHp per point of
//     that average, never less than kSwarmXpFloor (shadows 420..1500) nor more than kSwarmXpCap. Curst guards (3250) are a
//     mob for a party of 65 HP and more; abishai (7000+) and gehreleths (14000) are never one.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace pstf::tbc {

constexpr int kSwarmMax = 4;          // [tbc] swarm_max default: this many act at once at most
constexpr int kSwarmMaxLimit = 8;
constexpr int kSwarmHpPercent = 60;   // [tbc] swarm_hp default
constexpr int kSwarmVerminHp = 10;
constexpr int kSwarmXpPerHp = 50;
constexpr int kSwarmXpFloor = 1500;
constexpr int kSwarmXpCap = 5000;
constexpr int kSwarmNearPx = 650;     // members stand this close to the first one, so that one view shows them all

struct SwarmView {
  std::string name;   // as shown (TLK), "" = unknown
  bool hostile = false;
  bool caster = false;
  int max_hp = 0;     // 0 = unreadable
  int xp = 0;         // < 0 = unreadable
};
enum class SwarmFit : uint8_t { Yes, NotHostile, NoName, Caster, Strong, Worth, Unknown };

constexpr int SwarmHpLimit(int party_avg_hp, int hp_percent) {
  const int share = party_avg_hp * hp_percent / 100;
  return share > kSwarmVerminHp ? share : kSwarmVerminHp;
}
constexpr int SwarmXpLimit(int party_avg_hp) {
  const int xp = party_avg_hp * kSwarmXpPerHp;
  return xp < kSwarmXpFloor ? kSwarmXpFloor : xp > kSwarmXpCap ? kSwarmXpCap : xp;
}
inline SwarmFit FitsSwarm(const SwarmView& v, int party_avg_hp, int hp_percent) {
  if (!v.hostile) return SwarmFit::NotHostile;
  if (v.name.empty()) return SwarmFit::NoName;
  if (v.max_hp <= 0 || v.xp < 0) return SwarmFit::Unknown;
  if (v.caster) return SwarmFit::Caster;
  if (v.max_hp > SwarmHpLimit(party_avg_hp, hp_percent)) return SwarmFit::Strong;
  return v.xp > SwarmXpLimit(party_avg_hp) ? SwarmFit::Worth : SwarmFit::Yes;
}
constexpr const char* SwarmFitName(SwarmFit f) {
  switch (f) {
    case SwarmFit::Yes: return "swarms";
    case SwarmFit::NotHostile: return "not hostile";
    case SwarmFit::NoName: return "no name";
    case SwarmFit::Caster: return "has spells";
    case SwarmFit::Strong: return "too many HP beside the party";
    case SwarmFit::Worth: return "worth too much XP";
    default: return "stats unreadable";
  }
}
// The kind as a number (FNV-1a of the name, ASCII case ignored); never 0, which means "acts alone".
inline int32_t SwarmKind(const std::string& name) {
  uint32_t h = 2166136261u;
  for (unsigned char c : name) h = (h ^ (c >= 'A' && c <= 'Z' ? c + 32u : c)) * 16777619u;
  h &= 0x7FFFFFFFu;
  return h ? static_cast<int32_t>(h) : 1;
}
inline int AverageHp(const std::vector<int>& max_hp) {
  long long sum = 0;
  int n = 0;
  for (int h : max_hp)
    if (h > 0) sum += h, ++n;
  return n ? static_cast<int>(sum / n) : 0;
}

}  // namespace pstf::tbc
