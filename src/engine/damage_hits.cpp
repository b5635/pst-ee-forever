// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/damage_hits.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <utility>
#include <vector>

#include "core/log.h"
#include "core/patch.h"
#include "engine/sprite_ptr.h"
#include "engine/symbols.h"

namespace pstf::engine {
namespace {
template <class T>
T R(uint64_t va) {
  return *reinterpret_cast<const volatile T*>(va);
}
template <class T>
T W(uint64_t at, T v) {
  return *reinterpret_cast<volatile T*>(at) = v;
}
// CGameSprite's current VVC container id (AddVVC: win 0x4c24, lin 0x4c0c).
#ifdef PSTF_LINUX_GAME
constexpr uint32_t kOffSpriteVvc = 0x4c0c;
#else
constexpr uint32_t kOffSpriteVvc = 0x4c24;
#endif
// CVisualEffect's CPtrList of VEF cells (AddVVC adds to +0x220).
constexpr uint32_t kOffVvcChildren = 0x220;
// CGameArea::Render walks its y-sorted object list (win 14019EA16 `r14+0C18h`, lin 1BB560 `this+0xC18`):
// CPtrList at +0xC18, head +8. In the PST object model (game kind 3) type 0x31 objects are deferred and drawn after
// the immediate ones, so a sprite is drawn after statics; a VEF cell (type 0) is immediate and therefore behind its
// owner. During the world pass we give the VEF cell the sprite's type 0x31 and its list entry sits right after its
// owner's, so it is deferred with the owner (over it) and before any sprite further down the list (in front).
constexpr uint32_t kOffAreaObjectList = 3088;
constexpr uint32_t kOffListHead = 8, kOffListTail = 16;
constexpr uint32_t kOffNodeNext = 0, kOffNodePrev = 8, kOffNodeId = 16;
constexpr uint8_t kTypeSprite = 0x31;

struct Tracker {
  int32_t owner = -1;
  std::vector<int32_t> baseline, children;  // VEF cell ids before the hit and the ones this hit added
  int age = 0;
  bool had_children = false;
};
std::vector<Tracker> g_trackers;
std::vector<std::pair<int32_t, int32_t>> g_logged;      // (owner, child) whose placement was already logged
std::vector<std::pair<int32_t, uint8_t>> g_type_swaps;  // child id and its type before the world pass
uint64_t g_anchored = 0, g_moved = 0;
int g_last_gap = -1;
int g_deferred = 0;

bool In(const std::vector<int32_t>& v, int32_t x) { return std::find(v.begin(), v.end(), x) != v.end(); }

// The VEF cell ids of a sprite's current VVC container. False = no container yet / already gone.
bool VvcChildren(uint64_t sprite, std::vector<int32_t>* out) {
  out->clear();
  const int32_t vvc = R<int32_t>(sprite + kOffSpriteVvc);
  if (vvc == -1 || vvc == 0) return false;
  const uint64_t c = LookupObject(vvc);
  if (!PlausiblePtr(c)) return false;
  uint64_t n = R<uint64_t>(c + kOffVvcChildren + kOffListHead);
  for (int guard = 0; guard < 128 && PlausiblePtr(n); ++guard) {
    out->push_back(R<int32_t>(n + kOffNodeId));
    n = R<uint64_t>(n + kOffNodeNext);
  }
  return true;
}

// A node carrying `id` in the C++ list at `list`, or 0. `index` = its position from the head.
uint64_t FindNode(uint64_t list, int32_t id, int* index = nullptr) {
  uint64_t n = R<uint64_t>(list + kOffListHead);
  for (int i = 0; i < 4096 && PlausiblePtr(n); ++i) {
    if (R<int32_t>(n + kOffNodeId) == id) {
      if (index) *index = i;
      return n;
    }
    n = R<uint64_t>(n + kOffNodeNext);
  }
  return 0;
}

// Move `node` to directly after `after` in the list. Both must already be in it. True = it changed the order.
bool MoveAfter(uint64_t list, uint64_t node, uint64_t after) {
  if (!node || !after || node == after) return false;
  if (R<uint64_t>(after + kOffNodeNext) == node) return false;
  const uint64_t prev = R<uint64_t>(node + kOffNodePrev), next = R<uint64_t>(node + kOffNodeNext);
  if (prev)
    W<uint64_t>(prev + kOffNodeNext, next);
  else
    W<uint64_t>(list + kOffListHead, next);
  if (next)
    W<uint64_t>(next + kOffNodePrev, prev);
  else
    W<uint64_t>(list + kOffListTail, prev);
  const uint64_t an = R<uint64_t>(after + kOffNodeNext);
  W<uint64_t>(node + kOffNodeNext, an);
  W<uint64_t>(node + kOffNodePrev, after);
  W<uint64_t>(after + kOffNodeNext, node);
  if (an)
    W<uint64_t>(an + kOffNodePrev, node);
  else
    W<uint64_t>(list + kOffListTail, node);
  return true;
}

void LogPlacement(int32_t owner, int32_t child, bool anchored) {
  const std::pair<int32_t, int32_t> k{owner, child};
  if (std::find(g_logged.begin(), g_logged.end(), k) != g_logged.end()) return;
  g_logged.push_back(k);
  if (g_logged.size() > 256) g_logged.erase(g_logged.begin());
  if (anchored)
    Log("statusfx: %X Icewind hit VVC %X drawn over the creature (its own list entry is right after the creature's)",
        static_cast<unsigned>(owner), static_cast<unsigned>(child));
  else
    Log("statusfx: %X Icewind hit VVC %X is not in the area object list; left where it is", static_cast<unsigned>(owner),
        static_cast<unsigned>(child));
}

bool RowOk(int row) { return row >= 0 && row < kDamageRows; }

uint64_t Array(int which, int row) {
  const uint64_t chitin = R<uint64_t>(sym::kVaBaldurChitin);
  const uint64_t game = chitin ? R<uint64_t>(chitin + sym::kOffChitinGame) : 0;
  if (!PlausiblePtr(game)) return 0;
  const uint32_t off = (which == 1 ? sym::kOffGameDamageAnim1 : sym::kOffGameDamageAnim2) + uint32_t(row * 8);
  return game + off;
}

void Put(uint64_t at, const char* name) {
  char buf[8] = {};
  if (name)
    for (int i = 0; i < 8 && name[i] != '\0'; ++i) buf[i] = name[i];
  std::memcpy(reinterpret_cast<void*>(at), buf, sizeof buf);
}

void Get(uint64_t at, char out[9]) {
  const char* p = reinterpret_cast<const char*>(at);
  for (int i = 0; i < 8; ++i) out[i] = p[i] ? p[i] : '\0';
  out[8] = '\0';
}
}  // namespace

bool DamageHitArtAvailable() {
  static const bool ok = CheckAll({sym::kRvaStartSpriteEffect});
  return ok;
}

bool ReadDamageAnimations(int row, char first[9], char second[9]) {
  if (!RowOk(row) || !first || !second) return false;
  const uint64_t a1 = Array(1, row), a2 = Array(2, row);
  if (!a1 || !a2) return false;
  Get(a1, first);
  Get(a2, second);
  return true;
}

bool WriteDamageAnimations(int row, const char* first, const char* second) {
  if (!RowOk(row) || !first) return false;
  const uint64_t a1 = Array(1, row), a2 = Array(2, row);
  if (!a1 || !a2) return false;
  Put(a1, first);
  Put(a2, second ? second : "");
  return true;
}

bool PlayDamageHitEffect(int32_t id, uint8_t effect, uint8_t intensity, uint8_t duration) {
  if (!DamageHitArtAvailable()) return false;
  const uint64_t sprite = LookupSprite(id);
  if (!sprite) return false;
  SnapshotHitVvc(id);  // before the engine adds this hit's VVC: remember which VEF cells it already had
  using Fn = uint64_t(__fastcall*)(uint64_t, uint8_t, uint8_t, uint8_t);
  reinterpret_cast<Fn>(Va(sym::kRvaStartSpriteEffect))(sprite, effect, intensity, duration);
  return true;
}

void SnapshotHitVvc(int32_t owner) {
  Tracker* t = nullptr;
  for (Tracker& x : g_trackers)
    if (x.owner == owner) t = &x;
  if (!t) {
    g_trackers.push_back(Tracker{});
    t = &g_trackers.back();
    t->owner = owner;
  }
  t->baseline.clear();
  const uint64_t sprite = LookupSprite(owner);
  if (sprite) VvcChildren(sprite, &t->baseline);
  t->age = 0;
}

void RestoreHitVvcTypes() {
  for (const auto& [id, type] : g_type_swaps) {
    const uint64_t o = LookupObject(id);
    if (PlausiblePtr(o)) W<uint8_t>(o + 8, type);
  }
  g_type_swaps.clear();
}

// The VVC's own sort y is its VEF anchor, often above the owner's feet, so the engine sorts it before the body.
// The object list is a plain doubly linked list of {next, prev, ..., id}; put the VVC's entry right after its owner's
// and, for this world pass only, give the VEF cell the sprite object type so CGameArea::Render defers it with the
// owner (win 14019EA16 loop: type 0x31 goes into the list drawn after the immediate objects). Later SortLists calls
// rebuild the list; this runs every drawn frame before CGameArea::Render, so the fix stays put.
void AnchorHitVvcs(uint64_t area) {
  g_anchored = 0;
  g_deferred = 0;
  g_last_gap = -1;
  RestoreHitVvcTypes();  // a frame that skipped the post-draw hook (fault, menu) must not carry the type over
  for (size_t i = 0; i < g_trackers.size();) {
    Tracker& t = g_trackers[i];
    const uint64_t sprite = LookupSprite(t.owner);
    if (!sprite) {
      g_trackers.erase(g_trackers.begin() + static_cast<ptrdiff_t>(i));
      continue;
    }
    if (R<uint64_t>(sprite + 24) != area) {  // another area: leave it for that pass
      ++i;
      continue;
    }
    std::vector<int32_t> cur;
    const bool has = VvcChildren(sprite, &cur);
    if (!has) {
      if (t.had_children || ++t.age > 180) {
        g_trackers.erase(g_trackers.begin() + static_cast<ptrdiff_t>(i));
        continue;
      }
      ++i;
      continue;
    }
    t.children.erase(std::remove_if(t.children.begin(), t.children.end(), [&](int32_t id) { return !In(cur, id); }),
                     t.children.end());
    for (int32_t id : cur)
      if (!In(t.baseline, id) && !In(t.children, id)) t.children.push_back(id);
    if (t.children.empty()) {
      if (++t.age > 180) {
        g_trackers.erase(g_trackers.begin() + static_cast<ptrdiff_t>(i));
        continue;
      }
      ++i;
      continue;
    }
    t.had_children = true;
    const uint64_t rl = area + kOffAreaObjectList;
    for (int32_t child : t.children) {
      const uint64_t obj = LookupObject(child);
      if (PlausiblePtr(obj) && R<uint8_t>(obj + 8) != kTypeSprite) {
        g_type_swaps.push_back({child, R<uint8_t>(obj + 8)});
        W<uint8_t>(obj + 8, kTypeSprite);
        ++g_deferred;
      }
      int oi = -1, ci = -1;
      uint64_t onode = FindNode(rl, t.owner, &oi);
      uint64_t cnode = FindNode(rl, child, &ci);
      if (!onode || !cnode) {
        LogPlacement(t.owner, child, false);
        continue;
      }
      if (MoveAfter(rl, cnode, onode)) ++g_moved;
      ++g_anchored;
      if (FindNode(rl, t.owner, &oi) && FindNode(rl, child, &ci)) g_last_gap = ci - oi;
      LogPlacement(t.owner, child, true);
    }
    ++i;
  }
}

void ClearHitVvcs() {
  RestoreHitVvcTypes();
  g_trackers.clear();
  g_logged.clear();
  g_anchored = g_moved = 0;
  g_last_gap = -1;
  g_deferred = 0;
}

void HitVvcAnchorStats(int* tracked, uint64_t* moved, int* last_gap, int* deferred) {
  if (tracked) *tracked = static_cast<int>(g_anchored);
  if (moved) *moved = g_moved;
  if (last_gap) *last_gap = g_last_gap;
  if (deferred) *deferred = g_deferred;
}

}  // namespace pstf::engine
