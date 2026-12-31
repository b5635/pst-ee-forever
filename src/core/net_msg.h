// SPDX-License-Identifier: GPL-2.0-or-later
// What the copies of the mod tell each other in a multiplayer game: bytes, names, who is who (pure). The engine side is
// engine/net_link.*, who sends and who listens is modules/net/net_bus.*, the messages are next to the modules they are of.
//
// The engine runs every creature on one PC only, its owner's. Creatures are named by the engine's network id (owner +
// object number there), the same on every PC, never by the local object id.
//
// A packet travels as an engine chat packet ([len][name][len][text], CBaldurMessage::OnChatMessage) whose name is ours: a
// copy of the game without the mod shows one empty chat line at worst. Our bytes follow the empty text.
#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace pstf::net {

constexpr uint8_t kNetVersion = 1;
constexpr char kNetName[] = "pstf-net";
constexpr size_t kNetMaxText = 200;   // bytes of one text

struct NetId {
  int32_t player = 0, object = -1;
  bool operator==(const NetId& o) const { return player == o.player && object == o.object; }
  bool operator<(const NetId& o) const { return std::tie(player, object) < std::tie(o.player, o.object); }
};

enum class NetMsg : uint8_t {
  Hello = 1, Rules,
  // turn-based fights (modules/tbc/turn_sync.h)
  Snapshot, EndTurn, Budget, Stance, React, ReactDone, Trip, Text, Roll, Fx, Sound, Status,
  // the roll panel, dialogue and lock rolls (modules/rolls/roll_sync.h)
  RollRows, RollOpen, RollThrow, RollClose, LockFail,
  // what an effect shows on its owner's PC only (gore, statusfx and sound modules)
  Damage, Blood, Chant, Resist,
  Mode,      // a guest asks the host for turn-based (1) or real time (0)
  Chargen,   // a made character or its new look: a guest's ask, the host's announcement (modules/chargen/chargen_cre.h has the line)
  // spells and effect pictures of a creature, for the PCs that do not run it (modules/net/spell_sync.h)
  Cast, Picture, PictureEnd, CastTime,
  Colors,    // the colour effects on a creature (their light: modules/lighting)
  Cutscene,  // the host's cutscene mode went on (1) or stays off (0) (modules/mp/story_rules.h)
  Weather,   // the host's rain and how wet the ground is (modules/atmosphere)
  RollSkip,  // the player who rolls skipped to the result (modules/rolls)
  GhoulTouch,  // a ghoul's hit asks for a save: the victim's PC rolls it (modules/gameplay)
  Shot,      // an attack, spell or item use begins: who, at whom or where (the camera shows both: modules/tbc)
  WeaponAct,  // what a weapon action does to its target, whose PC applies it (modules/tbc/weapon_actions.inl)
  TurnUndead,  // a priest's turning took: the undead's PC makes it run or destroys it (modules/tbc)
  Death,     // how a creature died, for the look of its body (modules/deaths)
  Count
};

// --- bytes ---------------------------------------------------------------------------------------------
class NetWriter {
 public:
  explicit NetWriter(NetMsg m) {
    b_ += static_cast<char>(sizeof kNetName - 1);
    b_ += kNetName;
    b_ += '\0';  // the chat line's text: empty
    U8(kNetVersion);
    U8(static_cast<uint8_t>(m));
  }
  void U8(uint32_t v) { b_ += static_cast<char>(v & 0xFF); }
  void U16(uint32_t v) { U8(v), U8(v >> 8); }
  void U32(uint32_t v) { U16(v), U16(v >> 16); }
  void I32(int32_t v) { U32(static_cast<uint32_t>(v)); }
  void Id(const NetId& i) { I32(i.player), I32(i.object); }
  void Str(const std::string& s) {
    size_t n = s.size() < kNetMaxText ? s.size() : kNetMaxText;
    while (n > 0 && n < s.size() && (static_cast<uint8_t>(s[n]) & 0xC0) == 0x80) --n;  // never half a UTF-8 letter
    U8(static_cast<uint32_t>(n));
    b_.append(s, 0, n);
  }
  const std::string& Bytes() const { return b_; }

 private:
  std::string b_;
};

// Every read past the end gives 0 and Ok() is false from then on: a short or foreign packet is never half used.
class NetReader {
 public:
  explicit NetReader(const std::string& b) : b_(b) {
    const size_t n = sizeof kNetName - 1;
    ours_ = b.size() >= n + 4 && static_cast<uint8_t>(b[0]) == n && b.compare(1, n, kNetName) == 0 && b[n + 1] == '\0';
    at_ = n + 2;
    if (!ours_) {
      ok_ = false;
      return;
    }
    version = static_cast<uint8_t>(U8());
    type = static_cast<NetMsg>(U8());
  }
  bool Ours() const { return ours_; }
  bool Ok() const { return ok_; }
  bool Done() const { return ok_ && at_ == b_.size(); }
  uint32_t U8() {
    if (!ok_ || at_ >= b_.size()) {
      ok_ = false;
      return 0;
    }
    return static_cast<uint8_t>(b_[at_++]);
  }
  uint32_t U16() {
    const uint32_t a = U8();
    return a | (U8() << 8);
  }
  uint32_t U32() {
    const uint32_t a = U16();
    return a | (U16() << 16);
  }
  int32_t I32() { return static_cast<int32_t>(U32()); }
  NetId Id() {
    NetId i;
    i.player = I32();
    i.object = I32();
    return i;
  }
  std::string Str() {
    const size_t n = U8();
    if (!ok_ || n > b_.size() - at_) {
      ok_ = false;
      return "";
    }
    at_ += n;
    return b_.substr(at_ - n, n);
  }
  uint8_t version = 0;
  NetMsg type = NetMsg::Hello;

 private:
  const std::string b_;  // its own copy: NetReader r(m.Pack()) hands it a temporary
  size_t at_ = 0;
  bool ok_ = true, ours_ = false;
};

// A text longer than one Str: pieces (a UTF-8 letter is never cut in two).
inline std::string PackLong(NetMsg m, std::string s) {
  std::vector<std::string> parts;
  while (!s.empty()) {
    size_t n = s.size() < kNetMaxText ? s.size() : kNetMaxText;
    while (n > 1 && n < s.size() && (static_cast<uint8_t>(s[n]) & 0xC0) == 0x80) --n;
    parts.push_back(s.substr(0, n));
    s.erase(0, n);
  }
  NetWriter w(m);
  w.U8(static_cast<uint32_t>(parts.size()));
  for (const auto& p : parts) w.Str(p);
  return w.Bytes();
}
inline bool ReadLong(NetReader& r, std::string* s) {
  s->clear();
  for (uint32_t n = r.U8(); n > 0 && r.Ok(); --n) *s += r.Str();
  return r.Done();
}

inline bool IsNetPacket(const uint8_t* p, size_t n) {
  const size_t k = sizeof kNetName - 1;
  return p && n >= k + 4 && p[0] == k && std::memcmp(p + 1, kNetName, k) == 0 && p[k + 1] == 0;
}

// Everyone to everyone, every kHelloMs: "my game has the mod", with what must be the same on every PC.
struct NetHello {
  int32_t player = 0;
  uint32_t tick_ms = 0;  // length of a world tick (Maximum Frame Rate): rounds are counted in ticks
  std::string version;
  std::string Pack() const {
    NetWriter w(NetMsg::Hello);
    w.I32(player), w.U16(tick_ms), w.Str(version);
    return w.Bytes();
  }
  bool Read(NetReader& r) {
    player = r.I32(), tick_ms = r.U16(), version = r.Str();
    return r.Done();
  }
};

constexpr uint32_t kHelloMs = 2000;
constexpr uint32_t kPeerSilentMs = 15000;  // a player's game says nothing for this long: it is not waited for

// Players whose games have been heard from, on the host.
struct NetPeers {
  std::vector<std::pair<int32_t, uint32_t>> seen;  // player, ms of the last Hello
  void Heard(int32_t player, uint32_t now) {
    for (auto& s : seen)
      if (s.first == player) {
        s.second = now;
        return;
      }
    seen.push_back({player, now});
  }
  bool Here(int32_t player, uint32_t now) const {
    for (const auto& s : seen)
      if (s.first == player) return now - s.second < kPeerSilentMs;
    return false;
  }
};

// The engine names a packet's sender by its place in the session's list (0 = the host, 1, ..), everything else by player
// number (1 = the host, 2, ..; 0 while joining): the Hello says which is which.
struct NetSenders {
  std::vector<std::pair<int32_t, int32_t>> of;  // place, player
  void Hello(int32_t place, int32_t player) {
    if (player <= 0) return;
    for (auto& p : of)
      if (p.first == place) {
        p.second = player;
        return;
      }
    of.push_back({place, player});
  }
  int32_t Player(int32_t place) const {  // 0: not known yet
    for (const auto& p : of)
      if (p.first == place) return p.second;
    return 0;
  }
};

enum class NetRole : uint8_t { Alone, Host, Guest };
inline NetRole RoleOf(bool connected, bool hosting) {
  return !connected ? NetRole::Alone : hosting ? NetRole::Host : NetRole::Guest;
}

}  // namespace pstf::net
