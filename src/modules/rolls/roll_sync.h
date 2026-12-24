// SPDX-License-Identifier: GPL-2.0-or-later
// Dialogue and lock rolls in a multiplayer game: the PC that rolls tells the others, who watch the same panel (pure:
// messages and what the panel says). A dialogue runs on one PC and so does an attempt at a lock; only that PC rolls.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "core/net_msg.h"

namespace pstf::rolls {

using net::NetId;
using net::NetMsg;
using net::NetReader;
using net::NetWriter;

enum class RollKind : uint8_t { Ability = 0, Pick, BashDoor, BashLock, Count };

// A panel opened: enough for each PC to write it in its own language.
struct NetRollOpen {
  RollKind kind = RollKind::Ability;
  uint32_t stat = 0;  // Ability: STATS.IDS number
  int32_t mod = 0, dc = 10;
  std::string Pack() const {
    NetWriter w(NetMsg::RollOpen);
    w.U8(static_cast<uint32_t>(kind)), w.U8(stat), w.I32(mod), w.I32(dc);
    return w.Bytes();
  }
  bool Read(NetReader& r) {
    const uint32_t k = r.U8();
    kind = static_cast<RollKind>(k), stat = r.U8(), mod = r.I32(), dc = r.I32();
    return r.Done() && k < static_cast<uint32_t>(RollKind::Count);
  }
};
struct NetRollThrow {
  int32_t natural = 0, total = 0;
  uint32_t outcome = 0;  // rolls::Outcome
  std::string Pack() const {
    NetWriter w(NetMsg::RollThrow);
    w.I32(natural), w.I32(total), w.U8(outcome);
    return w.Bytes();
  }
  bool Read(NetReader& r) {
    natural = r.I32(), total = r.I32(), outcome = r.U8();
    return r.Done() && natural >= 1 && natural <= 20 && outcome < 4;
  }
};

// The replies of the node on screen where a roll row is or was among them: the others' lists follow. None = no roll rows.
struct NetRollRows {
  struct Row {
    int32_t strref = -1;
    uint32_t number = 0;  // the engine's reply number; 0 = a roll row
    uint32_t stat = 0;    // of a roll row, or the ability that won this reply (0 = neither)
    bool failed = false;
  };
  static constexpr size_t kMax = 40;
  std::vector<Row> rows;
  std::string Pack() const {
    NetWriter w(NetMsg::RollRows);
    const size_t n = rows.size() < kMax ? rows.size() : kMax;
    w.U8(static_cast<uint32_t>(n));
    for (size_t i = 0; i < n; ++i) w.I32(rows[i].strref), w.U8(rows[i].number), w.U8(rows[i].stat), w.U8(rows[i].failed);
    return w.Bytes();
  }
  bool Read(NetReader& r) {
    rows.assign(r.U8(), {});
    for (Row& x : rows) x.strref = r.I32(), x.number = r.U8(), x.stat = r.U8(), x.failed = r.U8() != 0;
    return r.Done();
  }
};

// A lock was tried: a failure blocks the same creature's next try on every PC (it may change hands), a success forgets it.
struct NetLockFail {
  uint32_t act = 0;
  NetId actor, target;
  bool failed = true;
  std::string Pack() const {
    NetWriter w(NetMsg::LockFail);
    w.U8(act), w.Id(actor), w.Id(target), w.U8(failed);
    return w.Bytes();
  }
  bool Read(NetReader& r) {
    act = r.U8(), actor = r.Id(), target = r.Id(), failed = r.U8() != 0;
    return r.Done() && act < 2;
  }
};

}  // namespace pstf::rolls
