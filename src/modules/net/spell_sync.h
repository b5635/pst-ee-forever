// SPDX-License-Identifier: GPL-2.0-or-later
// Spells and effect pictures on the other players' screens (multiplayer): the messages and their clock (pure). The engine side,
// and why the engine shows nothing by itself, is in engine/far_spells.h.
//
// The PC that runs a creature sends Cast when it casts, Picture when an effect puts something on it (a shield, a casting aura,
// the acid of Adder's Kiss) and PictureEnd when that is gone, each under a number of its own. A picture that stays is sent
// again every kRepeatMs, so a player who joins or comes back to the area sees it, and a copy nobody has spoken for in
// kSilentMs goes away: nothing can stay for good.
#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "core/ini.h"
#include "core/net_msg.h"
#include "engine/combat.h"

namespace pstf::net {

void InstallSpellSync(const IniMap& ini);

constexpr uint32_t kRepeatMs = 4000;
constexpr uint32_t kSilentMs = 13000;    // three repeats lost
constexpr uint32_t kCastGraceMs = 3000;  // a copy started later than the original and may still be on its way
constexpr uint32_t kPictureGraceMs = 1500;

struct NetCast {
  uint32_t number = 0;
  NetId caster, target;
  uint32_t projectile = 0, multi = 0;
  int32_t level = 1, x = 0, y = 0, height = 0;
  std::string Pack() const {
    NetWriter w(NetMsg::Cast);
    w.U32(number), w.Id(caster), w.Id(target), w.U16(projectile), w.U16(multi), w.U8(static_cast<uint32_t>(level));
    w.I32(x), w.I32(y), w.I32(height);
    return w.Bytes();
  }
  bool Read(NetReader& r) {
    number = r.U32(), caster = r.Id(), target = r.Id(), projectile = r.U16(), multi = r.U16(), level = static_cast<int32_t>(r.U8());
    x = r.I32(), y = r.I32(), height = r.I32();
    return r.Done() && number != 0 && caster.object != -1;
  }
};

struct NetPicture {
  uint32_t number = 0;
  NetId target, source;
  uint8_t item[48] = {};
  int32_t left = 0, kind = 0, points = 0, flags = 0, sx = 0, sy = 0, tx = 0, ty = 0;
  bool again = false;  // a repeat: only for those who do not have it
  std::string Pack() const {
    NetWriter w(NetMsg::Picture);
    w.U32(number), w.U8(again), w.Id(target), w.Id(source);
    for (uint8_t b : item) w.U8(b);
    for (int32_t v : {left, kind, points, flags, sx, sy, tx, ty}) w.I32(v);
    return w.Bytes();
  }
  bool Read(NetReader& r) {
    number = r.U32(), again = r.U8() != 0, target = r.Id(), source = r.Id();
    for (uint8_t& b : item) b = static_cast<uint8_t>(r.U8());
    for (int32_t* v : {&left, &kind, &points, &flags, &sx, &sy, &tx, &ty}) *v = r.I32();
    return r.Done() && number != 0 && target.object != -1;
  }
};

// The colour effects on a creature (a glowing weapon, a shield's pulse): effects live on the owner's PC only.
struct NetColors {
  struct One {
    uint32_t opcode = 0, param1 = 0, param2 = 0, timing = 0;
    bool operator==(const One& o) const {
      return opcode == o.opcode && param1 == o.param1 && param2 == o.param2 && timing == o.timing;
    }
  };
  static constexpr size_t kMost = 16;
  NetId id;
  std::vector<One> list;
  std::string Pack() const {
    NetWriter w(NetMsg::Colors);
    w.Id(id), w.U8(static_cast<uint32_t>(list.size() < kMost ? list.size() : kMost));
    for (size_t i = 0; i < list.size() && i < kMost; ++i) w.U16(list[i].opcode), w.U32(list[i].param1), w.U32(list[i].param2), w.U16(list[i].timing);
    return w.Bytes();
  }
  bool Read(NetReader& r) {
    id = r.Id();
    const uint32_t n = r.U8();
    if (n > kMost) return false;
    list.resize(n);
    for (One& o : list) o.opcode = r.U16(), o.param1 = r.U32(), o.param2 = r.U32(), o.timing = r.U16();
    return r.Done() && id.object != -1;
  }
};
// engine::ColorEffects, for a creature another PC runs as that PC says.
std::vector<engine::ColorEffectView> ColorsOf(int32_t id);

struct NetPictureEnd {
  uint32_t number = 0;
  std::string Pack() const {
    NetWriter w(NetMsg::PictureEnd);
    w.U32(number);
    return w.Bytes();
  }
  bool Read(NetReader& r) {
    number = r.U32();
    return r.Done() && number != 0;
  }
};

// What to do with a copy of a cast or of a picture now.
enum class CopyDo : uint8_t {
  Keep,    // the original is there: do not let the copy run out before it
  FadeOut, // the original has ended: the copy ends its own way
  Remove,  // it had the time for that
};
struct CopyClock {
  bool cast = false;
  uint32_t heard = 0;  // ms of the last word about it
  uint32_t ended = 0;  // ms of its end, 0 = not yet
  CopyDo At(uint32_t now) const {
    if (ended) return now - ended >= (cast ? kCastGraceMs : kPictureGraceMs) ? CopyDo::Remove : CopyDo::FadeOut;
    return now - heard >= kSilentMs ? CopyDo::Remove : CopyDo::Keep;
  }
};

}  // namespace pstf::net
