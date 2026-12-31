// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/far_spells.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/log.h"
#include "core/patch.h"
#include "engine/combat.h"
#include "engine/net_link.h"
#include "engine/sprite_ptr.h"
#include "engine/symbols.h"

namespace pstf::engine {
namespace {

template <typename T>
T R(uint64_t a) { return *reinterpret_cast<const T*>(a); }
template <typename T>
void W(uint64_t a, T v) { *reinterpret_cast<T*>(a) = v; }
template <typename F>
F Virtual(uint64_t obj, uint32_t slot) { return reinterpret_cast<F>(R<uint64_t>(R<uint64_t>(obj) + slot)); }

struct Point {
  int32_t x, y;
};
using DecodeFn = uint64_t(__fastcall*)(uint16_t number, uint64_t caster, int16_t level, uint64_t spell);
using FireFn = void(__fastcall*)(uint64_t self, uint64_t area, int32_t source, int32_t target, uint64_t point, int32_t height, int16_t zero);
using ObjectFn = void(__fastcall*)(uint64_t self);
using DeleteFn = void(__fastcall*)(uint64_t self, int32_t flag);
using ApplyFn = int32_t(__fastcall*)(uint64_t effect, uint64_t sprite);
using AddObjectFn = uint64_t(__fastcall*)(uint64_t array, int32_t* id, uint64_t object, uint64_t wait);
using AddMessageFn = uint64_t(__fastcall*)(uint64_t handler, uint64_t message, int32_t local);
using AddEffectFn = uint64_t(__fastcall*)(uint64_t sprite, uint64_t effect, uint8_t list, int32_t no_save, int32_t now);
using AttachFn = uint64_t(__fastcall*)(uint64_t sprite, uint64_t object);
using AttachedUpdateFn = uint64_t(__fastcall*)(uint64_t object, uint64_t sprite);
using MultiFn = uint8_t(__fastcall*)(uint64_t pst, uint64_t target, uint32_t caster);
using DecodeEffectFn = uint64_t(__fastcall*)(const uint8_t* item, const Point* from, int32_t source, const Point* to, int32_t);

// What runs right now: a tag, and whether it is a copy of another PC's.
struct Scope {
  uint32_t tag = 0;
  bool ghost = false;
};
struct Tagged {
  uint32_t tag;
  bool ghost;
};

DecodeFn g_decode = nullptr;
AddObjectFn g_add_object = nullptr;
AddMessageFn g_add_message = nullptr;
AddEffectFn g_add_effect = nullptr;
AddEffectAddedFn g_added = nullptr;  // the turn clock's landing notifier (far_spells.h)
AttachFn g_attach = nullptr;
AttachedUpdateFn g_attached_update = nullptr;
MultiFn g_multi = nullptr;
std::map<uint64_t, FireFn> g_fire;    // vtable -> the class's Fire
std::map<uint64_t, ApplyFn> g_apply;  // effect vtable -> ApplyEffect
FarSpellEvents g_events;
FarSpellStats g_stats;
bool g_installed = false, g_on = true;
Scope g_scope;
uint32_t g_tag = 0;
std::unordered_map<int32_t, Tagged> g_objects;
int g_made = 0;               // objects made in the running scope
uint64_t g_attached = 0;      // the last object put on a creature in it
struct Pending {
  uint64_t projectile = 0;
  FarCast cast;
} g_pending;

uint64_t PstObject() {
  const uint64_t p = R<uint64_t>(sym::kVaPlanescape);
  return PlausiblePtr(p) ? p : 0;
}

// A scope, and the player's own cursor put back after a copy: Missile of Patience arms the target cursor.
class Running {
 public:
  explicit Running(const Scope& s) : before_(g_scope), made_(g_made), attached_(g_attached) {
    g_scope = s, g_made = 0, g_attached = 0;
    if (s.ghost && !before_.ghost && (game_ = GameObject()) != 0) std::memcpy(cursor_, reinterpret_cast<void*>(game_ + sym::kOffGameState), sizeof cursor_);
  }
  ~Running() {
    if (game_ && GameObject() == game_) std::memcpy(reinterpret_cast<void*>(game_ + sym::kOffGameState), cursor_, sizeof cursor_);
    g_scope = before_, g_made = made_, g_attached = attached_;
  }

 private:
  Scope before_;
  int made_;
  uint64_t attached_, game_ = 0;
  uint8_t cursor_[12] = {};  // the state word +0x78B0 .. the cursor mode +0x78B8
};

// Probe: each kind of message sent and object made while it runs, once with its count at the end.
struct Seen {
  uint32_t n = 0;
  int32_t a = 0, b = 0;
};
bool g_trace = false;
std::map<std::pair<char, uint64_t>, Seen> g_seen;
void Trace(char kind, uint64_t object, int32_t a, int32_t b) {
  if (!g_trace || !PlausiblePtr(object)) return;
  Seen& s = g_seen[{kind, R<uint64_t>(object)}];
  if (++s.n <= 3) Log("mp: trace: %c %llX %X %X ghost %d", kind, static_cast<unsigned long long>(R<uint64_t>(object)), static_cast<unsigned>(a), static_cast<unsigned>(b), g_scope.ghost);
}

bool Live() { return g_on && NetConnected(); }

void __fastcall FireDetour(uint64_t self, uint64_t area, int32_t source, int32_t target, uint64_t point, int32_t height, int16_t zero) {
  const auto it = g_fire.find(R<uint64_t>(self));
  if (it == g_fire.end()) return;  // cannot happen: only hooked vtables call here
  if (self != g_pending.projectile || g_scope.ghost) return it->second(self, area, source, target, point, height, zero);
  FarCast c = g_pending.cast;
  g_pending.projectile = 0;
  c.target = target, c.height = height;
  std::memcpy(&c.x, &point, 4);
  c.y = static_cast<int32_t>(point >> 32);
  const uint32_t tag = NewFarTag();
  {
    const Running r({tag, false});
    it->second(self, area, source, target, point, height, zero);
  }
  ++g_stats.casts;
  if (g_events.cast) g_events.cast(c, tag);
}

bool HookFire(uint64_t vtable) {
  if (g_fire.count(vtable)) return true;
  const uint64_t fn = R<uint64_t>(vtable + sym::kVtProjFire);
  const uint64_t mine = reinterpret_cast<uint64_t>(&FireDetour);
  if (!WriteBytesAt(static_cast<uint32_t>(vtable + sym::kVtProjFire - sym::kImageBase), reinterpret_cast<const uint8_t*>(&mine), 8)) return false;
  g_fire[vtable] = reinterpret_cast<FireFn>(fn);
  return true;
}

uint64_t __fastcall DecodeDetour(uint16_t number, uint64_t caster, int16_t level, uint64_t spell) {
  const uint64_t p = g_decode(number, caster, level, spell);
  g_pending.projectile = 0;
  if (!Live() || !PlausiblePtr(p) || !PlausiblePtr(caster) || g_scope.ghost) return p;
  const int32_t id = R<int32_t>(caster + sym::kOffSpriteId);
  if (!InControl(id) || !HookFire(R<uint64_t>(p))) return p;
  g_pending.projectile = p;
  g_pending.cast = {};
  g_pending.cast.caster = id, g_pending.cast.projectile = number, g_pending.cast.level = level;
  return p;
}

uint8_t __fastcall MultiDetour(uint64_t pst, uint64_t target, uint32_t caster) {
  const uint64_t who = Live() && !g_scope.ghost ? LookupSprite(static_cast<int32_t>(caster)) : 0;
  if (!who || !PlausiblePtr(target) || !InControl(static_cast<int32_t>(caster))) return g_multi(pst, target, caster);
  FarCast c;
  c.caster = static_cast<int32_t>(caster), c.target = R<int32_t>(target + sym::kOffSpriteId);
  c.multi = R<uint32_t>(who + sym::kOffSpriteMultiSpell);
  c.x = R<int32_t>(target + sym::kOffSpritePos), c.y = R<int32_t>(target + sym::kOffSpritePos + 4);
  const uint32_t tag = NewFarTag();
  uint8_t shot = 0;
  {
    const Running r({tag, false});
    shot = g_multi(pst, target, caster);
  }
  if (shot) {
    ++g_stats.casts;
    if (g_events.cast) g_events.cast(c, tag);
  }
  return shot;
}

uint64_t __fastcall AddObjectDetour(uint64_t array, int32_t* id, uint64_t object, uint64_t wait) {
  const uint64_t result = g_add_object(array, id, object, wait);
  if (id) Trace('o', object, *id, R<uint8_t>(object + 8));
  if (g_scope.tag && id) {
    ++g_made;
    g_objects[*id] = {g_scope.tag, g_scope.ghost};
    if (g_scope.ghost) ++g_stats.ghosts;
    WatchProjectile(*id);  // before its first tick
  }
  return result;
}

uint64_t __fastcall AddMessageDetour(uint64_t handler, uint64_t message, int32_t local) {
  Trace('m', message, PlausiblePtr(message) ? R<int32_t>(message + 8) : 0, PlausiblePtr(message) ? R<int32_t>(message + 16) : 0);
  if (!g_scope.ghost || !PlausiblePtr(message)) return g_add_message(handler, message, local);
  ++g_stats.messages;
  Virtual<DeleteFn>(message, sym::kVtblDelete)(message, 1);
  return 0;
}

uint64_t __fastcall AddEffectDetour(uint64_t sprite, uint64_t effect, uint8_t list, int32_t no_save, int32_t now) {
  if (g_scope.ghost && PlausiblePtr(effect)) {
    ++g_stats.effects;
    Virtual<DeleteFn>(effect, sym::kVtblDelete)(effect, 1);
    return 0;
  }
  if (PlausiblePtr(sprite)) NoteEffectAdding(sprite, effect);
  const uint64_t result = g_add_effect(sprite, effect, list, no_save, now);
  // After AddEffect: before it, the effect still has its item timing (type 0 or 4); the engine's own add turns a
  // lasting rule effect into the absolute 4096 the round clock steps.
  if (g_added && PlausiblePtr(sprite) && PlausiblePtr(effect)) g_added(sprite, effect);
  return result;
}

uint64_t __fastcall AttachDetour(uint64_t sprite, uint64_t object) {
  const uint64_t result = g_attach(sprite, object);
  if (g_scope.tag) g_attached = object;
  return result;
}

// Some worn objects do things on their own (an aura, Conflagration's burning): on another player's creature only the picture.
uint64_t __fastcall AttachedUpdateDetour(uint64_t object, uint64_t sprite) {
  if (!Live() || !PlausiblePtr(sprite) || InControl(R<int32_t>(sprite + sym::kOffSpriteId))) return g_attached_update(object, sprite);
  const Running r({g_scope.tag ? g_scope.tag : NewFarTag(), true});
  return g_attached_update(object, sprite);
}

// The tag's objects run their tick inside its scope (called by combat.cpp around each projectile's AIUpdate).
void ProjectileTick(int32_t id, void (*orig)(void*), void* object) {
  const auto it = g_objects.find(id);
  if (it == g_objects.end()) return orig(object);
  const Running r({it->second.tag, it->second.ghost});
  orig(object);
}

uint32_t Now() {
  const uint64_t g = GameObject();
  return g ? R<uint32_t>(g + 0x7820) : 0;
}

FarVisual Describe(uint64_t e, uint64_t sprite) {
  FarVisual v;
  uint8_t* f = v.item;
  const auto put = [&](int at, const void* p, size_t n) { std::memcpy(f + at, p, n); };
  const auto from = [&](int at, uint32_t off, size_t n) { put(at, reinterpret_cast<const void*>(e + off), n); };
  from(0, 0x10, 2), from(2, 0x14, 1), from(3, 0x18, 1), from(4, 0x1C, 4), from(8, 0x20, 4), from(12, 0x24, 2), from(14, 0x28, 4);
  from(18, 0x2C, 1), from(19, 0x2E, 1), from(20, 0x30, 8);
  from(28, 0x38, 4), from(32, 0x3C, 4), from(36, 0x40, 4), from(40, 0x44, 4), from(44, 0x48, 4);
  v.target = R<int32_t>(sprite + sym::kOffSpriteId), v.source = R<int32_t>(e + sym::kOffEffSourceId);
  v.left = static_cast<int32_t>(R<uint32_t>(e + 0x28) - Now());
  v.kind = R<int32_t>(e + sym::kOffEffKind), v.points = R<int32_t>(e + sym::kOffEffPoints), v.flags = R<int32_t>(e + sym::kOffEffFlags5C);
  v.sx = R<int32_t>(e + 0x80), v.sy = R<int32_t>(e + 0x84), v.tx = R<int32_t>(e + 0x88), v.ty = R<int32_t>(e + 0x8C);
  return v;
}

int32_t __fastcall ApplyDetour(uint64_t effect, uint64_t sprite) {
  const auto it = g_apply.find(R<uint64_t>(effect));
  if (it == g_apply.end()) return 1;  // cannot happen
  if (!Live() || !PlausiblePtr(sprite) || g_scope.ghost) return it->second(effect, sprite);
  const int32_t id = R<int32_t>(sprite + sym::kOffSpriteId);
  if (!InControl(id)) {
    // The engine sends a creature's whole effect list now and then; the times in it mean nothing here, and a picture made
    // from them never ended. The owner's PC tells us about each picture instead.
    if (g_stats.local++ < 20) Log("mp: effect %d's picture on another player's creature %d left to its owner's PC", R<int32_t>(effect + 0x10), id);
    W<int32_t>(effect + sym::kOffEffDone, 1);
    return 1;
  }
  const FarVisual v = Describe(effect, sprite);
  const bool first = R<int32_t>(effect + sym::kOffEffFirst) != 0;
  const uint32_t tag = NewFarTag();
  int32_t result = 0;
  int made = 0;
  uint64_t attached = 0;
  {
    const Running r({tag, false});
    result = it->second(effect, sprite);
    made = g_made, attached = g_attached;
  }
  const bool tint = R<uint64_t>(effect) + sym::kVtEffApply == sym::kImageBase + sym::kRvaVtTintScreen;
  if (made > 0 || attached || (tint && first)) {
    ++g_stats.visuals;
    if (g_events.visual) g_events.visual(v, tag, attached);
  }
  return result;
}

const sym::Symbol* Checked(uint32_t rva) {
  for (const auto& s : sym::kAll)
    if (s.rva == rva) return CheckSymbol(s) ? &s : nullptr;
  for (const auto& s : sym::kData)  // the effects' vtable slots
    if (s.rva == rva) return CheckSymbol(s) ? &s : nullptr;
  return nullptr;
}

}  // namespace

bool InstallAddEffectNotifier(AddEffectAddedFn fn) {
  g_added = fn;
  return EnsureAddEffectHook();
}

bool EnsureAddEffectHook() {
  if (g_add_effect) return true;
  if (!Checked(sym::kRvaFarAddEffect)) {
    Log("combat: effect landing notifier: CGameSprite::AddEffect differs");
    return false;
  }
  g_add_effect = reinterpret_cast<AddEffectFn>(InlineHook(*Checked(sym::kRvaFarAddEffect), 10, reinterpret_cast<void*>(&AddEffectDetour)));
  if (!g_add_effect) {
    Log("combat: effect landing notifier: the hook did not go in");
    return false;
  }
  Log("combat: effect landing notifier installed (CGameSprite::AddEffect)");
  return true;
}

bool InstallFarSpells(const FarSpellEvents& e) {
  if (g_installed) return true;
  const uint32_t decode[] = {sym::kRvaDecodeSpellPST, sym::kRvaDecodeSpellPointPST, sym::kRvaDecodeForceSpellPST, sym::kRvaDecodeForceSpellPointPST};
  const uint32_t apply[] = {sym::kRvaVtGenericAnimationEffect, sym::kRvaVtSpecial, sym::kRvaVtAddAttachedObject,
                            sym::kRvaVtLuminocityAnimationEffect, sym::kRvaVtPSTSpriteAttachedObjectVFX, sym::kRvaVtTintScreen};
  bool ok = EffectsAvailable();
  for (uint32_t r : decode) ok = ok && Checked(r);
  for (uint32_t r : apply) ok = ok && Checked(r);
  for (uint32_t r : {sym::kRvaFarAddObject, sym::kRvaFarAddMessage, sym::kRvaFarAddEffect, sym::kRvaFarAddAttached, sym::kRvaAttachedUpdateCall,
                     sym::kRvaMultiFire, sym::kRvaMultiFireSpell, sym::kRvaGameStateStore, sym::kRvaFreezeOwnerCmp})
    ok = ok && Checked(r);
  if (!ok) {
    Log("mp: spells on the other players' screens: not installed (the engine's code differs)");
    return false;
  }
  g_events = e;
  g_add_object = reinterpret_cast<AddObjectFn>(InlineHook(*Checked(sym::kRvaFarAddObject), 7, reinterpret_cast<void*>(&AddObjectDetour)));
  g_add_message = reinterpret_cast<AddMessageFn>(InlineHook(*Checked(sym::kRvaFarAddMessage), 10, reinterpret_cast<void*>(&AddMessageDetour)));
  if (!g_add_effect)  // the turn clock's landing notifier may have hooked it first
    g_add_effect = reinterpret_cast<AddEffectFn>(InlineHook(*Checked(sym::kRvaFarAddEffect), 10, reinterpret_cast<void*>(&AddEffectDetour)));
  g_attach = reinterpret_cast<AttachFn>(InlineHook(*Checked(sym::kRvaFarAddAttached), 10, reinterpret_cast<void*>(&AttachDetour)));
  g_multi = reinterpret_cast<MultiFn>(InlineHook(*Checked(sym::kRvaMultiFire), 11, reinterpret_cast<void*>(&MultiDetour)));
  g_attached_update = reinterpret_cast<AttachedUpdateFn>(RedirectCall(*Checked(sym::kRvaAttachedUpdateCall), reinterpret_cast<void*>(&AttachedUpdateDetour)));
  if (!g_add_object || !g_add_message || !g_add_effect || !g_attach || !g_multi || !g_attached_update) {
    g_on = false;
    Log("mp: spells on the other players' screens: a hook did not go in");
    return false;
  }
  for (uint32_t r : apply) {
    const uint64_t old = ReplacePointer(*Checked(r), reinterpret_cast<void*>(&ApplyDetour));
    if (old) g_apply[sym::kImageBase + r - sym::kVtEffApply] = reinterpret_cast<ApplyFn>(old);
  }
  for (uint32_t r : decode)
    if (const uint64_t old = RedirectCall(*Checked(r), reinterpret_cast<void*>(&DecodeDetour))) g_decode = reinterpret_cast<DecodeFn>(old);
  SetProjectileScope(&ProjectileTick);
  g_installed = true;
  Log("mp: spells and their pictures on the other players' screens installed");
  return true;
}

bool FarSpellsOn(int set) {
  if (set >= 0) g_on = set != 0;
  return g_installed && g_on;
}
uint32_t NewFarTag() { return ++g_tag ? g_tag : ++g_tag; }

bool PlayFarCast(const FarCast& c, uint32_t tag) {
  const uint64_t who = FarSpellsOn() ? LookupSprite(c.caster) : 0;
  const uint64_t area = who ? R<uint64_t>(who + sym::kOffSpriteArea) : 0;
  if (!PlausiblePtr(area)) return false;
  const Running r({tag, true});
  if (c.multi) {
    const uint64_t target = LookupSprite(c.target), pst = PstObject();
    if (!target || !pst) return false;
    // Two left, so that its last shot does not put the player's own cursor away; the field itself is read on the owner's PC only.
    if (c.multi != 2113) W<int32_t>(who + sym::kOffSpriteMultiLeft, 2);
    else if (!R<int32_t>(who + sym::kOffSpriteMultiLeft)) W<int32_t>(who + sym::kOffSpriteMultiLeft, 1);
    W<uint32_t>(who + sym::kOffSpriteMultiSpell, c.multi);
    if (!g_multi(pst, target, static_cast<uint32_t>(c.caster))) return false;
  } else {
    const uint64_t p = reinterpret_cast<DecodeFn>(g_decode)(c.projectile, who, static_cast<int16_t>(c.level), 0);
    if (!PlausiblePtr(p)) return false;
    const uint64_t point = static_cast<uint32_t>(c.x) | (static_cast<uint64_t>(static_cast<uint32_t>(c.y)) << 32);
    Virtual<FireFn>(p, sym::kVtProjFire)(p, area, c.caster, c.target, point, c.height, 0);
  }
  ++g_stats.far_casts;
  return true;
}

bool PlayFarVisual(const FarVisual& v, uint32_t tag, uint64_t* attached) {
  const uint64_t who = FarSpellsOn() ? LookupSprite(v.target) : 0;
  if (!who || !PlausiblePtr(R<uint64_t>(who + sym::kOffSpriteArea))) return false;
  const Point from{v.sx, v.sy}, to{v.tx, v.ty};
  // Op 374 fires a projectile from the source at the target (effect +0x110, +0x150) and reads both creatures without a check.
  const int32_t source = LookupSprite(v.source) ? v.source : v.target;
  const uint64_t e = reinterpret_cast<DecodeEffectFn>(sym::kImageBase + sym::kRvaDecodeEffect)(v.item, &from, source, &to, v.target);
  if (!PlausiblePtr(e)) return false;
  const auto it = g_apply.find(R<uint64_t>(e));
  bool ok = it != g_apply.end();
  if (ok) {
    W<uint32_t>(e + 0x28, Now() + static_cast<uint32_t>(std::max(v.left, 0)));
    W<int32_t>(e + sym::kOffEffKind, v.kind), W<int32_t>(e + sym::kOffEffPoints, v.points), W<int32_t>(e + sym::kOffEffFlags5C, v.flags);
    const Running r({tag, true});
    it->second(e, who);
    *attached = g_attached;
    ++g_stats.far_visuals;
  }
  Virtual<DeleteFn>(e, sym::kVtblDelete)(e, 1);
  return ok;
}

int FarTagObjects(uint32_t tag) {
  int n = 0;
  for (auto it = g_objects.begin(); it != g_objects.end();) {
    if (!LookupObject(it->first)) {
      it = g_objects.erase(it);
      continue;
    }
    n += it->second.tag == tag;
    ++it;
  }
  return n;
}
void DropFarTag(uint32_t tag) {
  std::vector<int32_t> ids;
  for (const auto& o : g_objects)
    if (o.second.tag == tag && o.second.ghost) ids.push_back(o.first);
  const int32_t freezer = GameFreezeOwner();
  for (int32_t id : ids) {
    const uint64_t p = id == freezer ? 0 : LookupObject(id);
    if (!p || R<uint8_t>(p + 8) != 0) continue;
    const Running r({tag, true});
    Virtual<ObjectFn>(p, sym::kVtProjRemove)(p);
  }
}

bool Wears(int32_t sprite, uint64_t attached) {
  const uint64_t p = attached ? LookupSprite(sprite) : 0;
  if (!p) return false;
  const int n = std::min<int>(R<uint8_t>(p + sym::kOffSpriteAttachedCount), sym::kMaxAttached);
  for (int i = 0; i < n; ++i)
    if (R<uint64_t>(p + sym::kOffSpriteAttached + 8ull * i) == attached) return true;
  return false;
}
void EndAttachedPicture(int32_t sprite, uint64_t attached, bool now) {
  if (!Wears(sprite, attached)) return;
  if (now) W<int32_t>(attached + sym::kOffAttachedGone, 1);
  else if (R<uint32_t>(attached + sym::kOffAttachedEnd)) W<uint32_t>(attached + sym::kOffAttachedEnd, Now() + 1);
}
void KeepAttachedPicture(int32_t sprite, uint64_t attached) {
  if (!Wears(sprite, attached)) return;
  const uint32_t end = R<uint32_t>(attached + sym::kOffAttachedEnd);
  if (end && static_cast<int32_t>(end - Now()) < 30) W<uint32_t>(attached + sym::kOffAttachedEnd, Now() + 60);
}

int CastTime(int32_t sprite) {
  const uint64_t p = LookupSprite(sprite);
  return p ? R<int16_t>(p + sym::kOffSpriteCastTime) : -1;
}
void SetCastTime(int32_t sprite, int time) {
  if (const uint64_t p = LookupSprite(sprite)) W<int16_t>(p + sym::kOffSpriteCastTime, static_cast<int16_t>(time));
}

void FarSpellTrace(bool on) {
  g_trace = on;
  for (const auto& s : g_seen) Log("mp: trace: total %c %llX x%u", s.first.first, static_cast<unsigned long long>(s.first.second), s.second.n);
  g_seen.clear();
}

const FarSpellStats& FarSpellCounters() { return g_stats; }

}  // namespace pstf::engine
