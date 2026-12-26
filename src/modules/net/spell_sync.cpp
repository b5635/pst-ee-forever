// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/net/spell_sync.h"

#include <map>
#include <utility>
#include <vector>

#include "core/log.h"
#include "core/tick.h"
#include "engine/far_spells.h"
#include "engine/lua.h"
#include "engine/party.h"
#include "engine/sprites.h"
#include "modules/dev/lua_bridge.h"
#include "modules/net/net_bus.h"
#include "platform/platform.h"

namespace pstf::net {
namespace {

struct Own {  // ours, by its tag = the number the others know it by
  bool cast = false;
  engine::FarVisual v;
  uint64_t attached = 0;
  uint32_t sent = 0;  // ms
};
struct Copy {
  CopyClock clock;
  uint32_t tag = 0;
  int32_t target = -1;
  uint64_t attached = 0;
  std::string what;
};
std::map<uint32_t, Own> g_own;
std::map<std::pair<int32_t, uint32_t>, Copy> g_copies;  // player, number
uint32_t g_faded = 0, g_removed = 0, g_missed = 0, g_logged = 0;

std::string Who(int32_t id) {
  char b[16];
  std::snprintf(b, sizeof b, " (%X)", static_cast<unsigned>(id));
  return engine::ScriptName(id) + b;
}
uint32_t Ms() { return plat::Ticks32() | 1u; }
bool Tell() { return g_logged++ < 400; }

std::string ResOf(const uint8_t* item) {
  char b[9] = {};
  std::memcpy(b, item + 20, 8);
  return b;
}
int OpOf(const uint8_t* item) { return item[0] | item[1] << 8; }

void OnOwnCast(const engine::FarCast& c, uint32_t tag) {
  if (!Online()) return;
  NetCast m;
  m.number = tag, m.caster = IdOf(c.caster), m.target = IdOf(c.target);
  m.projectile = c.projectile, m.multi = c.multi, m.level = c.level, m.x = c.x, m.y = c.y, m.height = c.height;
  Send(m.Pack());
  Own o;
  o.cast = true, o.sent = Ms();
  g_own[tag] = o;
  if (Tell()) Log("net: cast %u: %s, projectile %u%s at %d,%d told to the others", tag, Who(c.caster).c_str(), c.projectile,
                  c.multi ? (" of spell " + std::to_string(c.multi)).c_str() : "", c.x, c.y);
}

void SendPicture(uint32_t tag, const engine::FarVisual& v, bool again) {
  NetPicture m;
  m.number = tag, m.target = IdOf(v.target), m.source = IdOf(v.source), m.again = again;
  std::memcpy(m.item, v.item, sizeof m.item);
  m.left = v.left, m.kind = v.kind, m.points = v.points, m.flags = v.flags;
  m.sx = v.sx, m.sy = v.sy, m.tx = v.tx, m.ty = v.ty;
  Send(m.Pack());
}
void OnOwnPicture(const engine::FarVisual& v, uint32_t tag, uint64_t attached) {
  if (!Online()) return;
  SendPicture(tag, v, false);
  Own o;
  o.v = v, o.attached = attached, o.sent = Ms();
  g_own[tag] = o;
  if (Tell()) Log("net: picture %u: effect %d %s on %s told to the others (%d ticks left)", tag, OpOf(v.item), ResOf(v.item).c_str(),
                  Who(v.target).c_str(), v.left);
}

void HeardCast(int32_t from, NetReader& r) {
  NetCast m;
  if (!m.Read(r) || g_copies.count({from, m.number})) return;
  engine::FarCast c;
  c.caster = Local(m.caster), c.target = Local(m.target);
  c.projectile = static_cast<uint16_t>(m.projectile), c.multi = m.multi, c.level = m.level, c.x = m.x, c.y = m.y, c.height = m.height;
  Copy k;
  k.clock.cast = true, k.clock.heard = Ms(), k.tag = engine::NewFarTag();
  k.what = "projectile " + std::to_string(m.projectile);
  if (c.caster == -1 || Mine(c.caster) || !engine::PlayFarCast(c, k.tag)) {
    ++g_missed;
    if (Tell()) Log("net: player %d's cast %u (%s) not shown: its caster is not here", from, m.number, k.what.c_str());
    return;
  }
  if (Tell()) Log("net: player %d's cast %u: %s, %s shown (%d objects)", from, m.number, Who(c.caster).c_str(), k.what.c_str(),
                  engine::FarTagObjects(k.tag));
  g_copies[{from, m.number}] = k;
}

void HeardPicture(int32_t from, NetReader& r) {
  NetPicture m;
  if (!m.Read(r)) return;
  const bool alive = m.target.player == 0;  // a cloud of an earlier Cast is still there
  const int32_t target = Local(m.target);
  const auto it = g_copies.find({from, m.number});
  if (it != g_copies.end()) {
    it->second.clock.heard = Ms();
    // travelled or loaded since: the creature is a new object without it
    if (!m.again || it->second.clock.cast || it->second.clock.ended || engine::Wears(it->second.target, it->second.attached)) return;
  }
  if (alive) return;
  engine::FarVisual v;
  v.target = target, v.source = Local(m.source);
  std::memcpy(v.item, m.item, sizeof v.item);
  v.left = m.left, v.kind = m.kind, v.points = m.points, v.flags = m.flags;
  v.sx = m.sx, v.sy = m.sy, v.tx = m.tx, v.ty = m.ty;
  Copy k;
  k.clock.heard = Ms(), k.target = target, k.tag = engine::NewFarTag(), k.what = ResOf(m.item);
  if (target == -1 || Mine(target) || !engine::PlayFarVisual(v, k.tag, &k.attached)) {
    ++g_missed;
    return;
  }
  if (Tell()) Log("net: player %d's picture %u: effect %d %s on %s shown%s", from, m.number, OpOf(m.item), k.what.c_str(),
                  Who(target).c_str(), k.attached ? "" : " (not worn)");
  g_copies[{from, m.number}] = k;
}

void HeardEnd(int32_t from, NetReader& r) {
  NetPictureEnd m;
  if (!m.Read(r)) return;
  const auto it = g_copies.find({from, m.number});
  if (it != g_copies.end() && !it->second.clock.ended) it->second.clock.ended = Ms();
}

// Casting times. Ours are told as they change; another player's creature gets its owner's, and 0 until one came.
std::map<int32_t, int> g_times_told, g_times_heard;

void HeardCastTime(int32_t, NetReader& r) {
  const int32_t id = Local(r.Id());
  const int time = static_cast<int>(r.U16());
  if (r.Done() && id != -1 && !Mine(id)) g_times_heard[id] = time;
}
void CastTimes() {
  if (!engine::FarSpellsOn()) return;
  for (const engine::SpriteInfo& s : engine::AllSprites()) {
    if (!Mine(s.id)) {
      const auto it = g_times_heard.find(s.id);
      const int want = it == g_times_heard.end() ? 0 : it->second, is = engine::CastTime(s.id);
      if (is != want) {
        if (is > 20 && Tell()) Log("net: %s: casting time %d was never this creature's: %d from its player", Who(s.id).c_str(), is, want);
        engine::SetCastTime(s.id, want);
      }
      continue;
    }
    const int now = engine::CastTime(s.id);
    int& told = g_times_told[s.id];
    if (now == told || now < 0) continue;
    told = now;
    NetWriter w(NetMsg::CastTime);
    w.Id(IdOf(s.id)), w.U16(static_cast<uint32_t>(now));
    Send(w.Bytes());
  }
}

// Colour effects, looked at twice a second; all of them again every kRepeatMs for who came later.
std::map<int32_t, std::vector<NetColors::One>> g_colors_told, g_colors_heard;
uint32_t g_colors_at = 0, g_colors_all_at = 0;

void HeardColors(int32_t, NetReader& r) {
  NetColors n;
  if (!n.Read(r)) return;
  const int32_t id = Local(n.id);
  if (id != -1 && !Mine(id)) g_colors_heard[id] = std::move(n.list);
}
void Colors() {
  const uint32_t ms = plat::Ticks32();
  if (!engine::FarSpellsOn() || ms - g_colors_at < 500) return;
  g_colors_at = ms;
  const bool again = ms - g_colors_all_at >= kRepeatMs;
  if (again) g_colors_all_at = ms;
  for (const engine::SpriteInfo& s : engine::AllSprites()) {
    if (!Mine(s.id)) continue;
    NetColors n;
    n.id = IdOf(s.id);
    for (const engine::ColorEffectView& e : engine::ColorEffects(s.id))
      if (n.list.size() < NetColors::kMost) n.list.push_back({static_cast<uint32_t>(e.opcode), e.param1, e.param2, e.timing & 0xFFFF});
    std::vector<NetColors::One>& told = g_colors_told[s.id];
    if (told == n.list && !(again && !told.empty())) continue;
    told = n.list;
    Send(n.Pack());
  }
}

void Tick(uint64_t) {
  if (!Online()) return;
  CastTimes();
  Colors();
  const uint32_t now = Ms();
  for (auto it = g_own.begin(); it != g_own.end();) {
    Own& o = it->second;
    const bool worn = o.attached && engine::Wears(o.v.target, o.attached);
    if (!worn && engine::FarTagObjects(it->first) == 0) {
      NetPictureEnd e;
      e.number = it->first;
      Send(e.Pack());
      it = g_own.erase(it);
      continue;
    }
    if (now - o.sent >= kRepeatMs) {
      o.sent = now;
      if (worn) SendPicture(it->first, o.v, true);
      else {  // something that flies or lies there: only word that it still does (sent whole it would start again)
        NetPicture alive;
        alive.number = it->first, alive.again = true, alive.target = {0, 0};
        Send(alive.Pack());
      }
    }
    ++it;
  }
  for (auto it = g_copies.begin(); it != g_copies.end();) {
    Copy& c = it->second;
    CopyDo what = c.clock.At(now);
    if (!PeerHere(it->first.first)) what = CopyDo::Remove;
    const bool there = engine::Wears(c.target, c.attached) || engine::FarTagObjects(c.tag) > 0;
    if (what == CopyDo::Keep) {
      engine::KeepAttachedPicture(c.target, c.attached);
      ++it;
      continue;
    }
    if (!there) {
      ++g_faded;
      it = g_copies.erase(it);
      continue;
    }
    engine::EndAttachedPicture(c.target, c.attached, what == CopyDo::Remove);
    if (what == CopyDo::Remove) {
      engine::DropFarTag(c.tag);
      if (engine::FarTagObjects(c.tag) == 0) {
        ++g_removed;
        if (Tell()) Log("net: player %d's %s (%u) taken away: %s", it->first.first, c.what.c_str(), it->first.second,
                        c.clock.ended ? "its original has ended" : "not heard of any more");
        it = g_copies.erase(it);
        continue;
      }
    }
    ++it;
  }
}

void RoleChanged(NetRole) {
  for (auto& c : g_copies) {
    engine::EndAttachedPicture(c.second.target, c.second.attached, true);
    engine::DropFarTag(c.second.tag);
  }
  g_copies.clear();
  g_times_told.clear();
  g_times_heard.clear();
  g_colors_told.clear();
  g_colors_heard.clear();
  g_own.clear();
}

// PSTF_FarSpells([on]) -> "on=1 casts=N pictures=N shown=casts/pictures copies=N own=N faded=N removed=N missed=N ghosts=N kept=effects/messages
// engine=N": what we sent, what of the others' we show, how copies ended, and what copies were kept from doing.
int __cdecl LuaFarSpells(engine::LuaState* L) {
  const bool on = engine::FarSpellsOn(static_cast<int>(engine::LuaNumberArg(L, 1, -1)));
  const engine::FarSpellStats& s = engine::FarSpellCounters();
  const auto n = [](uint64_t v) { return std::to_string(v); };
  const std::string t = "on=" + n(on) + " casts=" + n(s.casts) + " pictures=" + n(s.visuals) + " shown=" + n(s.far_casts) + "/" + n(s.far_visuals) +
                        " copies=" + n(g_copies.size()) + " own=" + n(g_own.size()) + " faded=" + n(g_faded) + " removed=" + n(g_removed) + " missed=" +
                        n(g_missed) + " ghosts=" + n(s.ghosts) + " kept=" + n(s.effects) + "/" + n(s.messages) + " engine=" + n(s.local);
  Log("lua: PSTF_FarSpells -> %s", t.c_str());
  engine::LuaPushString(L, t.c_str());
  return 1;
}

// PSTF_Colors(id) -> "opcode:colour:timing;.." of the colour effects this PC knows of.
int __cdecl LuaColors(engine::LuaState* L) {
  std::string s;
  for (const engine::ColorEffectView& e : ColorsOf(static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1)))) {
    char b[48];
    std::snprintf(b, sizeof b, "%d:%08X:%u;", e.opcode, e.param1, e.timing);
    s += b;
  }
  engine::LuaPushString(L, s.c_str());
  return 1;
}
// PSTF_CastTime(id[, n]) -> the creature's casting time (n: written first, for the test: the leftover memory of a real case).
int __cdecl LuaCastTime(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  const int n = static_cast<int>(engine::LuaNumberArg(L, 2, -1));
  if (n >= 0) engine::SetCastTime(id, n);
  engine::LuaPushNumber(L, engine::CastTime(id));
  return 1;
}
// PSTF_FarTrace(1|0): engine messages sent and objects made, by class (vtable), in the log ("mp: trace: ..").
int __cdecl LuaFarTrace(engine::LuaState* L) {
  engine::FarSpellTrace(engine::LuaNumberArg(L, 1, 1) != 0);
  return 0;
}

}  // namespace

void InstallSpellSync(const IniMap& ini) {
  if (!IniBool(ini, "mp.enabled", false)) return;  // as mp_module.cpp
  engine::FarSpellEvents e;
  e.cast = &OnOwnCast, e.visual = &OnOwnPicture;
  if (!engine::InstallFarSpells(e) || !AddTickHandler(&Tick, "spell sync")) return;
  On(NetMsg::Cast, &HeardCast);
  On(NetMsg::Picture, &HeardPicture);
  On(NetMsg::PictureEnd, &HeardEnd);
  On(NetMsg::CastTime, &HeardCastTime);
  On(NetMsg::Colors, &HeardColors);
  OnRole(&RoleChanged);
  dev::AddLuaFunction("PSTF_FarSpells", &LuaFarSpells);
  dev::AddLuaFunction("PSTF_Colors", &LuaColors);
  dev::AddLuaFunction("PSTF_CastTime", &LuaCastTime);
  dev::AddLuaFunction("PSTF_FarTrace", &LuaFarTrace);
}

std::vector<engine::ColorEffectView> ColorsOf(int32_t id) {
  if (!Online() || Mine(id) || !engine::FarSpellsOn()) return engine::ColorEffects(id);
  std::vector<engine::ColorEffectView> out;
  const auto it = g_colors_heard.find(id);
  if (it == g_colors_heard.end()) return out;
  for (size_t i = 0; i < it->second.size(); ++i) {
    const NetColors::One& o = it->second[i];
    engine::ColorEffectView v;
    v.opcode = static_cast<int>(o.opcode), v.param1 = o.param1, v.param2 = o.param2, v.timing = o.timing;
    v.key = (uint64_t{static_cast<uint32_t>(id)} << 32) ^ (uint64_t{o.param1} << 8) ^ (o.opcode * 131u + static_cast<uint32_t>(i));
    out.push_back(v);
  }
  return out;
}

}  // namespace pstf::net
