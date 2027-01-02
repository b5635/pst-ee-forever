// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/save_rolls.h"
#include "engine/combat.h"

#include <cstdio>
#include <algorithm>
#include <cctype>
#include <climits>
#include <cstring>
#include <map>
#include <unordered_map>
#include <vector>

#include "platform/platform.h"

#include "core/crashlog.h"
#include "core/log.h"
#include "core/patch.h"
#include "core/perf.h"
#include "engine/far_spells.h"
#include "engine/reach.h"
#include "engine/sprite_ptr.h"
#include "engine/sprites.h"
#include "engine/symbols.h"
#include "modules/tbc/round_rules.h"

namespace pstf::engine {
namespace {

template <class T>
T R(uint64_t va) {
  return *reinterpret_cast<const volatile T*>(va);
}
template <class T>
void W(uint64_t va, T v) {
  *reinterpret_cast<volatile T*>(va) = v;
}

const sym::Symbol* Find(uint32_t rva) {
  for (const auto& s : sym::kAll)
    if (s.rva == rva) return &s;
  for (const auto& s : sym::kData)
    if (s.rva == rva) return &s;
  return nullptr;
}
bool AllOk(std::initializer_list<uint32_t> rvas) {
  for (uint32_t r : rvas) {
    const sym::Symbol* s = Find(r);
    if (!s || !CheckSymbol(*s)) return false;
  }
  return true;
}

// Derived stats in use (sprite +0x4BBC selects the temporary set during effect evaluation).
uint64_t Stats(uint64_t p) {
  return p + (R<int32_t>(p + sym::kOffSpriteStatsSel) ? sym::kOffSpriteStatsA : sym::kOffSpriteStatsB);
}

// --- round clock ---------------------------------------------------------------------------------
FrozenFn g_frozen = nullptr;
OnsetFn g_onset = nullptr;
OnsetSyncFn g_onset_sync = nullptr;
// Delayed effect -> its OnsetFn kind (classified once). Keyed by the effect's address, so an entry lives only while
// that effect is still pending on its owner: the engine frees effects and reuses their memory, and a stale entry gave
// a new effect the old one's kind (Submerge the Will's 29-tick shield round-clocked to its caster's next turn).
tbc::OnsetBook g_onsets;  // round_rules.h
tbc::MomentBook g_moments;  // round_rules.h: pictures and glows shorter than a round, on world time
EffectGraceFn g_effect_grace = nullptr;  // tbc: in the fight and not acting
struct EffectGrace {
  int32_t target = -1;
  int32_t opcode = 0;
};
std::map<uint64_t, EffectGrace> g_grace;  // effects that still owe their first turn start (plan D1)
struct EffectSeen {  // a CGameEffect pointer can be reused by the engine; the raw values identify the object
  uint32_t type;
  int32_t op;
  int32_t source;
  int32_t original;
  uint32_t tick;
};
bool SameSeen(const EffectSeen& a, const EffectSeen& b) {
  return a.type == b.type && a.op == b.op && a.source == b.source && a.original == b.original;
}
EffectSeen SeenOf(uint64_t eff) {
  return {R<uint32_t>(eff + sym::kOffEffType), R<int32_t>(eff + sym::kOffEffOpcode),
          R<int32_t>(eff + sym::kOffEffSourceId),
          static_cast<int32_t>(R<uint32_t>(eff + sym::kOffEffDurationTemp)),
          R<uint32_t>(eff + sym::kOffEffTick)};
}
std::unordered_map<uint64_t, EffectSeen> g_landed_seen;  // effects the D1 landing check already handled
struct Bystander {  // an effect the notifier saw land on a creature that was not waiting for a turn
  int32_t target = -1;
  int32_t opcode = 0;
  uint32_t landed = 0;  // world tick
};
std::map<uint64_t, Bystander> g_bystander;
bool g_turn_step = false;                 // inside StepEffectClock's turn-start shift (not the world-time one)
bool g_clock = false;
ResistFn g_resist_fn = nullptr;  // statusfx: a spell resisted by magic resistance

extern "C" bool __cdecl PstfPersistFrozen(void* sprite) {
  if (!g_frozen || !sprite) return false;
  return g_frozen(R<int32_t>(reinterpret_cast<uint64_t>(sprite) + sym::kOffSpriteId));
}

bool ClockSymbolsOk() {
  static const int ok = AllOk({sym::kRvaProcessEffectList, sym::kRvaAiTickRead, sym::kRvaPersistGate, sym::kRvaHandlePersist, sym::kRvaRegenStamp,
                               sym::kRvaEffListTimed, sym::kRvaEffListEquip, sym::kRvaForceEffects,
                               sym::kRvaEffTypeStore})
                            ? 1
                            : 0;
  return ok != 0;
}

bool ClockedType(uint32_t t) { return t == 4096 || t == 6 || t == 7 || t == 8; }

template <class Fn>
void ForEachEffect(uint64_t sprite, Fn fn) {
  for (uint32_t off : {sym::kOffSpriteEffTimed, sym::kOffSpriteEffEquip}) {
    uint64_t node = R<uint64_t>(sprite + off + 8);
    for (int guard = 0; node && guard < 4096; ++guard) {
      if (!PlausiblePtr(node)) break;
      const uint64_t eff = R<uint64_t>(node + 0x10);
      if (PlausiblePtr(eff)) fn(eff);
      node = R<uint64_t>(node);
    }
  }
}

}  // namespace

bool InstallEffectClock(FrozenFn frozen) {
  if (g_clock) {
    g_frozen = frozen;
    return true;
  }
  if (!ClockSymbolsOk()) {
    Log("combat: effect clock symbols differ; effects keep real time");
    return false;
  }
  // Stub called in place of `cmp byte [rcx+7824h],0`; leaves ZF=1 (skip) when the timer is stopped
  // or the sprite (rsi) is frozen. Saves the volatile registers the C call may change.
#ifdef PSTF_LINUX_GAME
  // The Linux site is `cmp byte [rax+7824h],0` with the sprite in rbx; nine registers may change there.
  uint8_t code[] = {
      0x80, 0xB8, 0x24, 0x78, 0x00, 0x00, 0x00,  // cmp byte [rax+7824h], 0
      0x74, 0x2B,                                // je done
      0x50, 0x51, 0x52, 0x56, 0x57, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,  // push rax, rcx, rdx, rsi, rdi, r8..r11
      0x48, 0x89, 0xDF,                          // mov rdi, rbx
      0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0,        // mov rax, PstfPersistFrozen
      0xFF, 0xD0,                                // call rax (the stack is 16-aligned here: 9 registers + our return address)
      0x3C, 0x01,                                // cmp al, 1  (ZF=1: frozen)
      0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58, 0x5F, 0x5E, 0x5A, 0x59, 0x58,  // pop r11..rax
      0xC3,                                      // done: ret
  };
  constexpr size_t kFnAt = 27;
  static_assert(sizeof(code) == 53, "stub layout");
#else
  uint8_t code[] = {
      0x80, 0xB9, 0x24, 0x78, 0x00, 0x00, 0x00,  // cmp byte [rcx+7824h], 0
      0x74, 0x2F,                                // je done
      0x50, 0x51, 0x52, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,  // push rax..r11
      0x48, 0x89, 0xF1,                          // mov rcx, rsi
      0x48, 0x83, 0xEC, 0x20,                    // sub rsp, 20h
      0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0,        // mov rax, PstfPersistFrozen
      0xFF, 0xD0,                                // call rax
      0x48, 0x83, 0xC4, 0x20,                    // add rsp, 20h
      0x3C, 0x01,                                // cmp al, 1  (ZF=1: frozen)
      0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58, 0x5A, 0x59, 0x58,  // pop r11..rax
      0xC3,                                      // done: ret
  };
  constexpr size_t kFnAt = 29;
  static_assert(sizeof(code) == 57, "stub layout");
#endif
  const uint64_t fn = reinterpret_cast<uint64_t>(&PstfPersistFrozen);
  std::memcpy(code + kFnAt, &fn, 8);
  uint8_t* stub = AllocCode(sizeof code);
  if (!stub) return false;
  std::memcpy(stub, code, sizeof code);
  const uint64_t site = sym::kImageBase + sym::kRvaPersistGate;
  const int64_t rel = static_cast<int64_t>(reinterpret_cast<uint64_t>(stub)) - static_cast<int64_t>(site + 5);
  if (rel < INT32_MIN || rel > INT32_MAX) return false;
  uint8_t insn[7] = {0xE8, 0, 0, 0, 0, 0x66, 0x90};
  const int32_t r32 = static_cast<int32_t>(rel);
  std::memcpy(insn + 1, &r32, 4);
  g_frozen = frozen;
  if (!PatchCode(*Find(sym::kRvaPersistGate), insn, sizeof insn)) return false;
  g_clock = true;
  Log("combat: effect round clock installed at %llX", static_cast<unsigned long long>(site));
  if (!InstallAddEffectNotifier(&NoteEffectAdded))
    Log("combat: effect landing notifier not installed: effects keep the old N-1 turn count");
  return true;
}

bool EffectClockInstalled() { return g_clock; }

void SetEffectGraceFn(EffectGraceFn fn) { g_effect_grace = fn; }

void NoteEffectAdded(uint64_t sprite, uint64_t effect) {
  if (!g_effect_grace || !PlausiblePtr(sprite) || !PlausiblePtr(effect)) return;
  const int32_t id = SpriteIdOf(reinterpret_cast<const void*>(sprite));
  if (id == -1) return;
  g_grace.erase(effect);  // the engine reuses the memory of effects: what an older one at this address owed is gone
  g_landed_seen[effect] = SeenOf(effect);  // the notifier saw it: the fallbacks must not reconsider it
  const uint32_t type = R<uint32_t>(effect + sym::kOffEffType);
  const int32_t op = R<int32_t>(effect + sym::kOffEffOpcode);
  const uint64_t g = GameObject();
  const uint32_t now = g ? R<uint32_t>(g + 0x7820) : 0;
  const int32_t left = static_cast<int32_t>(R<uint32_t>(effect + sym::kOffEffTick) - now);
  g_bystander.erase(effect);
  if (!tbc::EffectCoversFirstTurn(g_effect_grace(id), type, left, tbc::IsPresentationOpcode(op))) {
    // a delayed effect (Confusion's op 128) turns into a timed one at its tick: it lands then
    const bool delayed = type >= 6 && type <= 8;
    if (tbc::EffectCoversFirstTurn(true, delayed ? 4096 : type, left, tbc::IsPresentationOpcode(op)))
      g_bystander[effect] = {id, op, delayed ? now + static_cast<uint32_t>(left) : now};
    return;
  }
  g_grace[effect] = EffectGrace{id, op};
  Log("combat: %X effect %llX (op %d, %d ticks left) lands outside its turn: it covers its first turn too",
      static_cast<unsigned>(id), static_cast<unsigned long long>(effect), op, left);
}

void HeldEffectsTick(void* sprite) {
  if (!g_clock || !sprite) return;
  const uint64_t p = reinterpret_cast<uint64_t>(sprite);
  W<int32_t>(p + sym::kOffSpriteAiTick, R<int32_t>(p + sym::kOffSpriteAiTick) + 1);
  using PelFn = int64_t(__fastcall*)(uint64_t, int);
  reinterpret_cast<PelFn>(Va(sym::kRvaProcessEffectList))(p, 1);
}

void SetOnsetRule(OnsetFn resolves_now) { g_onset = resolves_now; }
void SetOnsetSync(OnsetSyncFn sync) { g_onset_sync = sync; }
namespace {
std::map<uint64_t, EffectGrace> g_periodic;  // periodic effects that had D1's extra turn
// The pulse counters of `id`'s effects that ran out at this turn start with D1's extra turn go before they pulse again.
void DropSpentPeriodic(int32_t id, uint64_t sprite, uint32_t now, int32_t ticks) {
  std::vector<uint64_t> live;
  ForEachEffect(sprite, [&](uint64_t eff) {
    const auto it = g_periodic.find(eff);
    if (it == g_periodic.end() || it->second.target != id || it->second.opcode != R<int32_t>(eff + sym::kOffEffOpcode)) return;
    const EffectSeen e = SeenOf(eff);
    const int32_t left = static_cast<int32_t>(e.tick - now);
    if (!tbc::PeriodicEndsUnpulsed(true, left)) return live.push_back(eff);
    std::string seen;
    bool found = false;
    // the persistent effects, and the ones the engine makes anew with every effect pass (a poison), as PersistentCount
    for (uint64_t list : {sprite + sym::kOffSpritePersist, sprite + 0x18D8 + 8}) {
      uint64_t node = R<uint64_t>(list);
      for (int n = 0; node && n < 4096 && PlausiblePtr(node) && !found; node = R<uint64_t>(node), ++n) {
        const uint64_t o = R<uint64_t>(node + 0x10);
        if (!PlausiblePtr(o)) continue;
        const int32_t src = R<int32_t>(o + sym::kOffPersistSource), has = R<int32_t>(o + sym::kOffPersistLeft);
        seen += " " + std::to_string(src) + ":" + std::to_string(has);
        if (src != e.source || std::abs(has - (left + ticks)) > 4) continue;
        found = true;
        W<int32_t>(o + sym::kOffPersistGone, 1);
        Log("combat: %X: op %d is over at this turn start: its pulses go with it", static_cast<unsigned>(id), e.op);
      }
    }
    if (!found)
      Log("combat: %X: op %d (source %d, %d ticks) is over at this turn start, no pulse counter of its own:%s",
          static_cast<unsigned>(id), e.op, e.source, left + ticks, seen.c_str());
  });
  for (auto it = g_periodic.begin(); it != g_periodic.end();)
    it = it->second.target == id && std::find(live.begin(), live.end(), it->first) == live.end() ? g_periodic.erase(it) : std::next(it);
}
tbc::AttachedGrace g_attached;  // D1 for the attached spell objects (shields, Conflagration's flames, pictures)
std::vector<uint64_t> AttachedList(uint64_t sprite) {
  std::vector<uint64_t> v;
  if (!AllOk({sym::kRvaAttachedCount, sym::kRvaAttachedList, sym::kRvaAttachedEnd})) return v;
  const int n = std::min<int>(R<uint8_t>(sprite + sym::kOffSpriteAttachedCount), sym::kMaxAttached);
  for (int i = 0; i < n; ++i) {
    const uint64_t o = R<uint64_t>(sprite + sym::kOffSpriteAttached + 8ull * i);
    if (PlausiblePtr(o)) v.push_back(o);
  }
  return v;
}
}  // namespace

void ForgetOnsets() { g_onsets.Clear(), g_moments.Clear(), g_grace.clear(), g_landed_seen.clear(), g_attached.Clear(), g_periodic.clear(), g_bystander.clear(); }

void SeedEffectGrace(const std::vector<int32_t>& ids, bool joining) {
  const uint64_t g = GameObject();
  const uint32_t now = g ? R<uint32_t>(g + 0x7820) : 0;
  for (int32_t id : ids) {
    const uint64_t p = LookupSprite(id);
    if (!p) continue;
    struct Drew {
      int32_t left, back;
    };
    std::vector<Drew> graced;  // what drew it in: ticks left, ticks given back
    ForEachEffect(p, [&](uint64_t eff) {
      const EffectSeen e = SeenOf(eff);
      g_landed_seen[eff] = e;
      const auto it = g_bystander.find(eff);
      if (!joining || it == g_bystander.end() || it->second.target != id || it->second.opcode != e.op) return;
      const int32_t left = static_cast<int32_t>(e.tick - now);
      if (e.type != 4096 || !tbc::LandedWithTheJoin(it->second.landed, now) || left <= 0) return;
      g_grace[eff] = EffectGrace{id, e.op};
      const int32_t back = tbc::TimeGivenBack(left, static_cast<int32_t>(now - it->second.landed), tbc::IsPeriodicOpcode(e.op));
      graced.push_back({left, back});
      if (back) {
        W<uint32_t>(eff + sym::kOffEffTick, e.tick + static_cast<uint32_t>(back));
        g_landed_seen[eff] = SeenOf(eff);
      }
      Log("combat: %X effect %llX (op %d, %d ticks left, %d given back) landed as it joined the fight: it covers its first turn too",
          static_cast<unsigned>(id), static_cast<unsigned long long>(eff), e.op, left, back);
    });
    // the spell's own pictures and shields on it end with those effects (D4)
    std::vector<uint64_t> had, with;
    for (uint64_t o : AttachedList(p)) {
      const int32_t left = static_cast<int32_t>(R<uint32_t>(o + sym::kOffAttachedEnd) - now);
      const auto drew = std::find_if(graced.begin(), graced.end(), [&](const Drew& d) { return std::abs(d.left - left) <= 4; });
      if (drew != graced.end() && drew->back) W<uint32_t>(o + sym::kOffAttachedEnd, now + static_cast<uint32_t>(left + drew->back));
      (drew != graced.end() ? with : had).push_back(o);
    }
    g_attached.See(id, had, false);
    had.insert(had.end(), with.begin(), with.end());
    g_attached.See(id, had, true);  // only the new ones: those of `with`
  }
}

int ResolvingOnsets(int32_t id) {
  const uint64_t p = g_clock ? LookupSprite(id) : 0;
  if (!p) return 0;
  int n = 0;
  ForEachEffect(p, [&](uint64_t eff) {
    const uint32_t type = R<uint32_t>(eff + sym::kOffEffType);
    if (type < 6 || type > 8) return;
    if (g_onsets.Kind(eff) == 1) ++n;
  });
  return n;
}

void ShiftEffectClock(int32_t id, int32_t ticks) {
  const uint64_t p = g_clock && ticks ? LookupSprite(id) : 0;
  if (!p) return;
  const uint64_t g = GameObject();
  const uint32_t now = g ? R<uint32_t>(g + 0x7820) : 0;
  if (g_effect_grace && ticks > 0) {
    // Some spell effects (Halo's op 0/9 timer, added by the projectile) do not come through the AddEffect
    // hook. The first world-time pass that sees a new timed effect is still before its owner's first turn:
    // mark it for D1 there, and seed the fight's existing buffs via SeedEffectGrace so they are not re-timed.
    ForEachEffect(p, [&](uint64_t eff) {
      const EffectSeen seen = SeenOf(eff);
      const auto sit = g_landed_seen.find(eff);
      if (sit != g_landed_seen.end() && SameSeen(sit->second, seen)) return;
      g_landed_seen[eff] = seen;
      const uint32_t type = seen.type;
      if (type != 4096) return;
      const int32_t left = static_cast<int32_t>(seen.tick - now);
      const int32_t op = seen.op;
      if (!tbc::EffectCoversFirstTurn(g_effect_grace(id), type, left, tbc::IsPresentationOpcode(op))) return;
      g_grace[eff] = EffectGrace{id, op};
      Log("combat: %X effect %llX (op %d, %d ticks left) seen first in a world-time pass: it landed outside "
          "its turn and covers its first turn too", id, static_cast<unsigned long long>(eff), op, left);
    });
  }
  if (g_onset && ticks > 0) {  // classify the delayed effects new since the last pass, together
    std::vector<uint64_t> effs;
    std::vector<int32_t> lefts;
    std::vector<int> ops, kinds;
    std::vector<uint64_t> srcs;
    std::vector<uint64_t> pending;  // this creature's delayed effects now
    ForEachEffect(p, [&](uint64_t eff) {
      const uint32_t type = R<uint32_t>(eff + sym::kOffEffType);
      if (!ClockedType(type) || type < 6 || type > 8) return;
      pending.push_back(eff);
      const int op = R<int32_t>(eff + sym::kOffEffOpcode);
      const uint64_t src = R<uint64_t>(eff + sym::kOffEffParentRes);
      if (g_onsets.Known(eff, id, op, src)) return;
      const int32_t left = static_cast<int32_t>(R<uint32_t>(eff + sym::kOffEffTick) - now);
      effs.push_back(eff), lefts.push_back(left), ops.push_back(op), kinds.push_back(g_onset(left, op));
      srcs.push_back(src);
    });
    // entries of this creature whose effect is no longer pending (it ran, or was removed) go
    g_onsets.Prune(id, pending.data(), static_cast<int>(pending.size()));
    const int n = static_cast<int>(effs.size());
    std::vector<int> before = kinds;
    if (n && g_onset_sync) g_onset_sync(lefts.data(), ops.data(), srcs.data(), kinds.data(), n);
    for (int i = 0; i < n; ++i) {
      g_onsets.Add(effs[i], kinds[i], id, ops[i], srcs[i]);
      if (kinds[i])
        Log("combat: %X: onset in %d ticks %s (opcode %d)%s", static_cast<unsigned>(id), lefts[i],
            kinds[i] == 1 ? "resolves now" : "plays now (presentation)", ops[i],
            kinds[i] != before[i] ? ", with its spell's visuals" : "");
    }
  }
  std::vector<uint64_t> pictures;  // this creature's timed pictures now (MomentBook)
  ForEachEffect(p, [&](uint64_t eff) {
    const uint32_t type = R<uint32_t>(eff + sym::kOffEffType);
    if (!ClockedType(type)) return;
    if (g_turn_step && ticks < 0) {
      const auto gi = g_grace.find(eff);
      if (gi != g_grace.end()) {
        const EffectGrace g = gi->second;
        g_grace.erase(gi);
        if (g.target == id && type == 4096 && g.opcode == R<int32_t>(eff + sym::kOffEffOpcode)) {
          // D1: the first turn start after it landed takes no round off.
          if (tbc::IsPeriodicOpcode(g.opcode)) g_periodic[eff] = g;
          return;
        }
      }
    }
    const uint32_t t = R<uint32_t>(eff + sym::kOffEffTick);
    if (type >= 6 && type <= 8 && g_onset && ticks > 0) {
      if (g_onsets.Kind(eff) > 0) {  // the spell resolving: world time, and its list is checked every tick
        W<int32_t>(p + sym::kOffSpriteForceEffects, 1);
        return;
      }
    }
    if (t >= 0xF0000000u) return;  // "forever" style values stay
    if (type == 4096 && tbc::IsPresentationOpcode(R<int32_t>(eff + sym::kOffEffOpcode))) {
      const int32_t left = static_cast<int32_t>(t - now);
      pictures.push_back(eff);
      if (g_moments.Moment(eff, id, t, left)) {
        if (left <= 1) W<int32_t>(p + sym::kOffSpriteForceEffects, 1);  // a held creature's list is looked at when it is over
        return;
      }
    }
    W<uint32_t>(eff + sym::kOffEffTick, t + static_cast<uint32_t>(ticks));
  });
  W<uint32_t>(p + sym::kOffSpriteRegenStamp, R<uint32_t>(p + sym::kOffSpriteRegenStamp) + static_cast<uint32_t>(ticks));
  // PST attached spell objects (Submerge the Will, shields) end on their own world-time stamp.
  if (g_effect_grace && ticks > 0) {
    for (uint64_t o : g_attached.See(id, AttachedList(p), g_effect_grace(id)))
      Log("combat: %X: attached object %llX landed outside its turn and covers its first turn too", static_cast<unsigned>(id),
          static_cast<unsigned long long>(o));
  }
  static const int att_ok = AllOk({sym::kRvaAttachedCount, sym::kRvaAttachedList, sym::kRvaAttachedEnd}) ? 1 : 0;
  if (att_ok) {
    const int n = std::min<int>(R<uint8_t>(p + sym::kOffSpriteAttachedCount), sym::kMaxAttached);
    for (int i = 0; i < n; ++i) {
      const uint64_t o = R<uint64_t>(p + sym::kOffSpriteAttached + 8ull * i);
      if (!PlausiblePtr(o)) continue;
      // its pulse countdown is on the round clock too (round_rules.h PulseAfterShift): frozen with its owner, a round
      // off it at the owner's turn start, so Conflagration burns once per victim round, not every 51 world ticks
      static const int pulse_ok = AllOk({sym::kRvaAttachedKind, sym::kRvaAttachedPulse}) ? 1 : 0;
      const uint8_t kind = R<uint8_t>(o + sym::kOffAttachedKind);
      if (pulse_ok && (kind == 8 || kind == 0xD))
        W<uint16_t>(o + sym::kOffAttachedPulse, tbc::PulseAfterShift(R<uint16_t>(o + sym::kOffAttachedPulse), ticks));
      const uint32_t end = R<uint32_t>(o + sym::kOffAttachedEnd);
      static const int count_ok = AllOk({sym::kRvaAttachedCountdown}) ? 1 : 0;
      if (const int32_t count = count_ok ? R<int32_t>(o + sym::kOffAttachedCountdown) : 0; count > 1) {
        if (!(g_turn_step && ticks < 0 && g_attached.TakeFirstTurn(o)))
          W<int32_t>(o + sym::kOffAttachedCountdown, tbc::CountAfterShift(count, ticks));
      }
      if (end == 0 || end >= 0xF0000000u) continue;
      if (pulse_ok && kind == sym::kAttachedPicture) {  // a plain picture (op 369..373), no spell object
        const int32_t left = static_cast<int32_t>(end - now);
        bool fresh = false;
        pictures.push_back(o);
        const bool moment = g_moments.Moment(o, id, end, left, &fresh);
        if (fresh) Log("combat: %X: attached picture, %d ticks: %s", static_cast<unsigned>(id), left, moment ? "world time" : "round clock");
        if (moment) continue;
      }
      // D1, as for the effects: the flames burn at that turn's start (the pulse above), their time only counts from the next
      if (g_turn_step && ticks < 0 && g_attached.TakeFirstTurn(o)) continue;
      W<uint32_t>(o + sym::kOffAttachedEnd, end + static_cast<uint32_t>(ticks));
    }
  }
  g_moments.Prune(id, pictures);
}

int AttachedLeft(int32_t id, std::vector<int32_t>* out) {
  const uint64_t p = LookupSprite(id);
  const uint64_t g = GameObject();
  if (!p || !g || !AllOk({sym::kRvaAttachedCount, sym::kRvaAttachedList, sym::kRvaAttachedEnd})) return 0;
  const uint32_t now = R<uint32_t>(g + 0x7820);
  const int n = std::min<int>(R<uint8_t>(p + sym::kOffSpriteAttachedCount), sym::kMaxAttached);
  for (int i = 0; i < n; ++i) {
    const uint64_t o = R<uint64_t>(p + sym::kOffSpriteAttached + 8ull * i);
    if (!PlausiblePtr(o)) continue;
    const uint32_t end = R<uint32_t>(o + sym::kOffAttachedEnd);
    if (out) out->push_back(end ? static_cast<int32_t>(end - now) : 0);
    if (AllOk({sym::kRvaAttachedKind, sym::kRvaAttachedPulse}))
      Log("combat: %X attached %d: kind %u pulse %u, %d ticks left", static_cast<unsigned>(id), i,
          R<uint8_t>(o + sym::kOffAttachedKind), R<uint16_t>(o + sym::kOffAttachedPulse),
          end ? static_cast<int32_t>(end - now) : 0);
  }
  return n;
}

std::vector<uint16_t> ActionQueue(int32_t id) {
  std::vector<uint16_t> out;
  static const int ok = AllOk({sym::kRvaQueueList, sym::kRvaQueueCount, sym::kRvaClearAICurAction}) ? 1 : 0;
  const uint64_t p = ok ? LookupSprite(id) : 0;
  if (!p) return out;
  out.push_back(R<uint16_t>(p + sym::kOffSpriteCurAction));
  const int n = R<int32_t>(p + sym::kOffSpriteQueueCount);
  uint64_t node = R<uint64_t>(p + sym::kOffSpriteQueueHead);
  for (int i = 0; node && i < n && i < 64; ++i) {
    const uint64_t a = R<uint64_t>(node + 0x10);
    out.push_back(a ? R<uint16_t>(a) : 0);
    node = R<uint64_t>(node);
  }
  return out;
}

// CGameSprite::ClearAI(0) without its ClearActions: the queue's CPtrList {head +8, tail +16, count +24, free +32,
// blocks +40} (CPtrList::RemoveAll win 14048E660) is taken out of the sprite before the call and put back after, with
// the running response's markers (CGameAIBase words +0x3E0/+0x3E2/+0x3E4: InsertResponse lin 1849E0 compares
// +0x3E2/+0x3E4 with the firing response's and does not re-queue the same block; ClearActions sets them -1).
bool ClearAIKeepQueue(int32_t id) {
  static const int ok = AllOk({sym::kRvaQueueList, sym::kRvaQueueCount, sym::kRvaClearAICurAction, sym::kRvaSetNullAction}) ? 1 : 0;
  const uint64_t p = ok ? LookupSprite(id) : 0;
  if (!p) return false;
  const uint64_t list = p + sym::kOffSpriteQueueHead - 8;
  uint64_t saved[5];
  for (int i = 0; i < 5; ++i) saved[i] = R<uint64_t>(list + 8 + 8 * i);
  const uint32_t mark = R<uint32_t>(p + 0x3E0);
  const uint16_t mark2 = R<uint16_t>(p + 0x3E4);
  for (int i = 0; i < 5; ++i) W<uint64_t>(list + 8 + 8 * i, 0);
  ClearAI(id);
  if (R<uint64_t>(list + 8) != 0 || R<int32_t>(list + 24) != 0) return false;  // something queued during ClearAI: keep it
  for (int i = 0; i < 5; ++i) W<uint64_t>(list + 8 + 8 * i, saved[i]);
  W<uint32_t>(p + 0x3E0, mark);
  W<uint16_t>(p + 0x3E4, mark2);
  return true;
}

// CGameSprite::SetCurrAction(NULL_ACTION) only (ClearAI's third call, vtable +0x120 at win 140404BC0): the running
// action ends, the queue stays; the engine takes the next one with GetNextAction on the creature's next AI update.
bool EndCurrentAction(int32_t id) {
  static const int ok = AllOk({sym::kRvaSetNullAction}) ? 1 : 0;
  const uint64_t p = ok ? LookupSprite(id) : 0;
  if (!p) return false;
  const uint64_t vt = R<uint64_t>(p);
  const uint64_t fn = R<uint64_t>(vt + sym::kVtSetCurrAction);
  if (!PlausiblePtr(fn)) return false;
  reinterpret_cast<void(__fastcall*)(uint64_t, uint64_t)>(fn)(p, sym::kVaNullAction);
  return true;
}

bool StashQueue(int32_t id, QueueStash* out) {
  static const int ok = AllOk({sym::kRvaQueueList, sym::kRvaQueueCount}) ? 1 : 0;
  const uint64_t p = ok ? LookupSprite(id) : 0;
  if (!p || !out) return false;
  const uint64_t list = p + sym::kOffSpriteQueueHead - 8;
  for (int i = 0; i < 5; ++i) out->list[i] = R<uint64_t>(list + 8 + 8 * i), W<uint64_t>(list + 8 + 8 * i, 0);
  out->mark = R<uint32_t>(p + 0x3E0);
  out->mark2 = R<uint16_t>(p + 0x3E4);
  out->id = id;
  out->held = true;
  return true;
}

bool RestoreQueue(QueueStash* st) {
  if (!st || !st->held) return false;
  st->held = false;
  const uint64_t p = LookupSprite(st->id);
  if (!p) return false;  // gone: its nodes are lost with it (a few bytes)
  const uint64_t list = p + sym::kOffSpriteQueueHead - 8;
  if (R<uint64_t>(list + 8) != 0 || R<int32_t>(list + 24) != 0) ClearAI(st->id);  // the reaction's own leftovers
  if (R<uint64_t>(list + 8) != 0 || R<int32_t>(list + 24) != 0) return false;
  for (int i = 0; i < 5; ++i) W<uint64_t>(list + 8 + 8 * i, st->list[i]);
  W<uint32_t>(p + 0x3E0, st->mark);
  W<uint16_t>(p + 0x3E4, st->mark2);
  return true;
}

bool StepScriptTimers(int32_t id, int seconds) {
  static const int ok = AllOk({sym::kRvaCheckTimers, sym::kRvaTimerList}) ? 1 : 0;
  const uint64_t p = ok && seconds > 0 ? LookupSprite(id) : 0;
  if (!p) return false;
  reinterpret_cast<void(__fastcall*)(uint64_t, int)>(Va(sym::kRvaCheckTimers))(p, seconds);
  return true;
}

int CurrentActionDone(int32_t id) {
  static const int ok = AllOk({sym::kRvaActionDone}) ? 1 : 0;
  const uint64_t p = ok ? LookupSprite(id) : 0;
  if (!p) return -1;
  return R<int32_t>(p + sym::kOffSpriteActionDone) != 0 ? 1 : 0;
}

std::vector<std::pair<int, int>> ScriptTimers(int32_t id) {
  std::vector<std::pair<int, int>> out;
  static const int ok = AllOk({sym::kRvaTimerList}) ? 1 : 0;
  const uint64_t p = ok ? LookupSprite(id) : 0;
  if (!p) return out;
  uint64_t node = R<uint64_t>(p + sym::kOffSpriteTimerHead);
  for (int i = 0; node && i < 64; ++i) {
    const uint64_t t = R<uint64_t>(node + 0x10);
    if (t) out.emplace_back(R<uint8_t>(t + 4), R<int32_t>(t));
    node = R<uint64_t>(node);
  }
  return out;
}

std::string AttachedText(int32_t id) {
  const uint64_t p = LookupSprite(id);
  const uint64_t g = GameObject();
  if (!p || !g || !AllOk({sym::kRvaAttachedKind, sym::kRvaAttachedCountdown})) return "";
  std::string t;
  for (uint64_t o : AttachedList(p)) {
    const uint32_t end = R<uint32_t>(o + sym::kOffAttachedEnd);
    const int32_t left = end ? static_cast<int32_t>(end - R<uint32_t>(g + 0x7820)) : R<int32_t>(o + sym::kOffAttachedCountdown);
    t += std::to_string(R<uint8_t>(o + sym::kOffAttachedKind)) + ":" + std::to_string(left) + ";";
  }
  return t;
}

std::vector<AttachedView> AttachedObjects(int32_t id) {
  std::vector<AttachedView> out;
  const uint64_t p = LookupSprite(id);
  const uint64_t g = GameObject();
  if (!p || !g || !AllOk({sym::kRvaAttachedCount, sym::kRvaAttachedList, sym::kRvaAttachedEnd})) return out;
  const uint32_t now = R<uint32_t>(g + 0x7820);
  const int n = std::min<int>(R<uint8_t>(p + sym::kOffSpriteAttachedCount), sym::kMaxAttached);
  for (int i = 0; i < n; ++i) {
    const uint64_t o = R<uint64_t>(p + sym::kOffSpriteAttached + 8ull * i);
    if (!PlausiblePtr(o)) continue;
    const uint32_t end = R<uint32_t>(o + sym::kOffAttachedEnd);
    const int32_t left = end ? static_cast<int32_t>(end - now) : 0;
    // the key carries its kind: a new object at a freed one's address (Balance in All Things, kind 16, where Infernal
    // Shield's kind 14 was, with the same 100 s) is another effect to the icons (status.h OrphanMap)
    static const int kind_ok = AllOk({sym::kRvaAttachedKind}) ? 1 : 0;
    const uint64_t kind = kind_ok ? R<uint8_t>(o + sym::kOffAttachedKind) : 0;
    if (left > 0) out.push_back({o | (kind << 56), left});
  }
  return out;
}

int UnapplySpell(int32_t id, const char* res) {
  const uint64_t p = LookupSprite(id);
  if (!p || !res || !AllOk({sym::kRvaUnapplySpell})) return -1;
  char ref[8] = {};  // CResRef: 8 bytes, upper case, compared as one qword (effect +0x94)
  for (int i = 0; i < 8 && res[i]; ++i) ref[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(res[i])));
  const size_t before = TimedEffects(id).size();
  reinterpret_cast<void(__fastcall*)(uint64_t, const char*)>(Va(sym::kRvaUnapplySpell))(p, ref);
  W<int32_t>(p + sym::kOffSpriteForceEffects, 1);  // else its states and stats stay until something else has them worked out again
  const size_t after = TimedEffects(id).size();
  return static_cast<int>(before - after);
}

int EndAttached(int32_t id) {
  const uint64_t p = LookupSprite(id);
  const uint64_t g = GameObject();
  if (!p || !g || !AllOk({sym::kRvaAttachedCount, sym::kRvaAttachedList, sym::kRvaAttachedEnd})) return 0;
  const uint32_t now = R<uint32_t>(g + 0x7820);
  const int n = std::min<int>(R<uint8_t>(p + sym::kOffSpriteAttachedCount), sym::kMaxAttached);
  int ended = 0;
  for (int i = 0; i < n; ++i) {
    const uint64_t o = R<uint64_t>(p + sym::kOffSpriteAttached + 8ull * i);
    if (!PlausiblePtr(o)) continue;
    W<uint32_t>(o + sym::kOffAttachedEnd, now + 1);  // the object ends itself on its stamp
    if (AllOk({sym::kRvaAttachedCountdown}) && R<int32_t>(o + sym::kOffAttachedCountdown) > 1)
      W<int32_t>(o + sym::kOffAttachedCountdown, 1);  // or on its count
    ++ended;
  }
  return ended;
}

int ExpireOrphans(int32_t id) {
  const uint64_t p = ClockSymbolsOk() ? LookupSprite(id) : 0;
  const uint64_t g = GameObject();
  if (!p || !g) return 0;
  const uint32_t now = R<uint32_t>(g + 0x7820);
  int n = 0;
  ForEachEffect(p, [&](uint64_t eff) {
    if (!ClockedType(R<uint32_t>(eff + sym::kOffEffType)) || R<uint64_t>(eff + sym::kOffEffParentRes) != 0) return;
    if (static_cast<int32_t>(R<uint32_t>(eff + sym::kOffEffTick) - now) <= 1) return;
    W<uint32_t>(eff + sym::kOffEffTick, now + 1);
    ++n;
  });
  if (n) W<int32_t>(p + sym::kOffSpriteForceEffects, 1);
  return n;
}

namespace {
// One persistent update with no time passing, for the 5 s auras. A poison's or disease's own count stands still in it: 76
// calls a round gave 20 s of poison a 21st pulse now and then.
void PersistZeroTicks(uint64_t sprite) {
  using HandleFn = int64_t(__fastcall*)(uint64_t, uint32_t);
  const uint32_t count = R<uint32_t>(sprite + sym::kOffPersistRegenCount);
  W<uint32_t>(sprite + sym::kOffPersistRegenCount, 0);  // the call after a pulse: never a 15th
  reinterpret_cast<HandleFn>(Va(sym::kRvaHandlePersist))(sprite, 0);
  W<uint32_t>(sprite + sym::kOffPersistRegenCount, count);
}
}  // namespace
void StepEffectClock(int32_t id, uint32_t ticks) {
  const uint64_t p = g_clock ? LookupSprite(id) : 0;
  if (!p) return;
  const uint64_t g = GameObject();
  const uint32_t now = g ? R<uint32_t>(g + 0x7820) : 0;
  if (g_effect_grace) {
    // The host's world-time pass does not run for a creature that is not net::Mine (a foe on a client,
    // or a local creature only stepped at its turn). A timed effect added by a path without the AddEffect
    // hook (Halo's op 0/9 timer) is first seen here, at its owner's turn start: mark it for D1 before the
    // step below, unless it is a self-cast effect (the notifier's own case).
    ForEachEffect(p, [&](uint64_t eff) {
      const EffectSeen seen = SeenOf(eff);
      const auto sit = g_landed_seen.find(eff);
      if (sit != g_landed_seen.end() && SameSeen(sit->second, seen)) return;
      g_landed_seen[eff] = seen;
      const uint32_t type = seen.type;
      if (type != 4096) return;
      const int32_t left = static_cast<int32_t>(seen.tick - now);
      const int32_t op = seen.op;
      const int32_t source = seen.source;
      if (source == id) return;
      if (!tbc::EffectCoversFirstTurn(true, type, left, tbc::IsPresentationOpcode(op))) return;
      g_grace[eff] = EffectGrace{id, op};
      Log("combat: %X effect %llX (op %d, %d ticks left, source %X) first seen at its own turn: it landed "
          "outside its turn and covers its first turn too", id, static_cast<unsigned long long>(eff), op, left,
          static_cast<unsigned>(source));
    });
  }
  const uint32_t stamp0 = R<uint32_t>(p + sym::kOffSpriteRegenStamp);
  const bool turnStep = ticks > 0;
  if (turnStep) g_turn_step = true;
  ShiftEffectClock(id, -static_cast<int32_t>(ticks));
  if (turnStep) {
    g_turn_step = false;
    for (auto it = g_grace.begin(); it != g_grace.end();) {
      if (it->second.target == id) it = g_grace.erase(it);
      else ++it;
    }
  }
  // Less than a round but more than nothing left is a whole round (the next turn start ends it):
  // never a tick or two that world time could use up during someone else's turn.
  ForEachEffect(p, [&](uint64_t eff) {
    if (!ClockedType(R<uint32_t>(eff + sym::kOffEffType))) return;
    const int32_t left = static_cast<int32_t>(R<uint32_t>(eff + sym::kOffEffTick) - now);
    if (left > 0 && left < 4) W<uint32_t>(eff + sym::kOffEffTick, now + 4);
  });
  Log("combat: step %X: now %u regen stamp %u -> %u (elapsed %d), flags %X con %d hp %d", static_cast<unsigned>(id), now,
      stamp0, R<uint32_t>(p + sym::kOffSpriteRegenStamp),
      static_cast<int>(now - R<uint32_t>(p + sym::kOffSpriteRegenStamp)), R<uint32_t>(p + 0x560), R<int16_t>(p + 4160),
      R<int16_t>(p + sym::kOffSpriteHp));
  if (turnStep) DropSpentPeriodic(id, p, now, static_cast<int32_t>(ticks));
  // One call per tick, as ProcessEffectList makes them in real time (lin 4E21F0 L1635: HandlePersistantEffects(this,
  // 1) each tick the timer runs): a persistent effect's period counter counts calls, not ticks (Prayer's pulse,
  // CPersistantEffectPrayer::AIUpdate lin 214660: word +32 counts down by one per call, reset to its period 75),
  // so one call with 75 ticks ran its pulses 75 times too slowly. Durations (+40) take the ticks either way.
  using HandleFn = int64_t(__fastcall*)(uint64_t, uint32_t);
  for (uint32_t i = 0; i < ticks; ++i) reinterpret_cast<HandleFn>(Va(sym::kRvaHandlePersist))(p, 1);
  // ... plus one 0-tick call (counters step, no duration passes): a period counter fires on the call AFTER it
  // reaches 0 (CPersistantEffectPrayer::AIUpdate lin 214660 l.42-49: decrement while non-zero, else pulse and reset to
  // 75), so a 5 s pulse is 76 calls apart. With 75 per round the pulse came due at the end of the owner's turn start
  // and fired only if a world tick ran in its turn: the round after Prayer's cast its 6 s curse ran out on the foe
  // (spell_follow.lua, 2026-11-25). Now a 5 s aura pulses once per owner round, at its turn start.
  if (ticks > 0) PersistZeroTicks(p);
  W<int32_t>(p + sym::kOffSpriteForceEffects, 1);
}

void PulsePersistent(int32_t id) {
  const uint64_t p = g_clock ? LookupSprite(id) : 0;
  if (!p) return;
  PersistZeroTicks(p);  // 0 ticks: no duration passes, counters step once
  W<int32_t>(p + sym::kOffSpriteForceEffects, 1);
}

void SetNoInterrupt(int32_t id) {
  static const int ok = AllOk({sym::kRvaNoInterrupt}) ? 1 : 0;
  const uint64_t p = ok ? LookupSprite(id) : 0;
  if (p) W<uint32_t>(p + sym::kOffSpriteFlags, R<uint32_t>(p + sym::kOffSpriteFlags) | sym::kFlagNoInterrupt);
}

std::vector<EffectView> TimedEffects(int32_t id) {
  std::vector<EffectView> out;
  const uint64_t p = ClockSymbolsOk() ? LookupSprite(id) : 0;
  const uint64_t g = GameObject();
  if (!p || !g) return out;
  const uint32_t now = R<uint32_t>(g + 0x7820);
  ForEachEffect(p, [&](uint64_t eff) {
    EffectView v;
    v.opcode = R<int32_t>(eff + sym::kOffEffOpcode);
    v.type = R<uint32_t>(eff + sym::kOffEffType);
    v.param1 = R<int32_t>(eff + sym::kOffEffParam1);
    if (ClockedType(v.type)) v.left = static_cast<int32_t>(R<uint32_t>(eff + sym::kOffEffTick) - now);
    out.push_back(v);
  });
  return out;
}

std::vector<ParentEffectView> ParentEffects(int32_t id) {
  std::vector<ParentEffectView> out;
  const uint64_t p = ClockSymbolsOk() ? LookupSprite(id) : 0;
  const uint64_t g = GameObject();
  if (!p || !g) return out;
  const uint32_t now = R<uint32_t>(g + 0x7820);
  ForEachEffect(p, [&](uint64_t eff) {
    ParentEffectView v;
    const uint32_t type = R<uint32_t>(eff + sym::kOffEffType);
    v.timed = type == 4096;  // absolute: running now (delayed types have not started)
    v.delayed = type >= 6 && type <= 8;
    if (!v.timed && !v.delayed) return;
    v.key = eff;
    v.opcode = static_cast<int>(R<uint32_t>(eff + sym::kOffEffOpcode));
    v.left = static_cast<int32_t>(R<uint32_t>(eff + sym::kOffEffTick) - now);
    v.parent_type = R<uint32_t>(eff + sym::kOffEffParentType);
    v.parent_flags = R<uint32_t>(eff + sym::kOffEffParentFlags);
    for (int i = 0; i < 8; ++i) {
      const char c = R<char>(eff + sym::kOffEffParentRes + i);
      if (!c) break;
      v.parent[i] = c;
    }
    out.push_back(v);
  });
  return out;
}

std::vector<ColorEffectView> ColorEffects(int32_t id) {
  std::vector<ColorEffectView> out;
  const uint64_t p = ClockSymbolsOk() ? LookupSprite(id) : 0;
  if (!p) return out;
  ForEachEffect(p, [&](uint64_t eff) {
    const int op = R<int32_t>(eff + sym::kOffEffOpcode);
    if (op != 8 && op != 9 && op != 52 && op != 61 && op != 353) return;
    ColorEffectView v;
    v.opcode = op;
    v.param1 = R<uint32_t>(eff + sym::kOffEffParam1);
    v.param2 = R<uint32_t>(eff + sym::kOffEffParam2);
    v.timing = R<uint32_t>(eff + sym::kOffEffType);
    v.key = eff;
    out.push_back(v);
  });
  return out;
}

// --- status visuals (statusfx) ----------------------------------------------------------------------
std::vector<EffectEntry> EffectEntries(int32_t id) {
  std::vector<EffectEntry> out;
  static const int ok = AllOk({sym::kRvaEffResLea}) ? 1 : 0;
  const uint64_t p = ok && ClockSymbolsOk() ? LookupSprite(id) : 0;
  if (!p) return out;
  const uint64_t g = GameObject();
  for (uint32_t off : {sym::kOffSpriteEffTimed, sym::kOffSpriteEffEquip}) {
    uint64_t node = R<uint64_t>(p + off + 8);
    for (int guard = 0; node && guard < 4096 && PlausiblePtr(node); ++guard) {
      const uint64_t eff = R<uint64_t>(node + 0x10);
      node = R<uint64_t>(node);
      if (!PlausiblePtr(eff)) continue;
      EffectEntry e;
      e.key = eff;
      e.opcode = R<int32_t>(eff + sym::kOffEffOpcode);
      e.type = R<uint32_t>(eff + sym::kOffEffType);
      e.equipped = off == sym::kOffSpriteEffEquip;
      e.param1 = R<uint32_t>(eff + sym::kOffEffParam1);
      if (g && e.type == 4096) e.left = static_cast<int32_t>(R<uint32_t>(eff + sym::kOffEffTick) - R<uint32_t>(g + 0x7820));
      for (int i = 0; i < 8; ++i) {
        const char c = R<char>(eff + sym::kOffEffParentRes + i), r = R<char>(eff + sym::kOffEffRes + i);
        e.parent[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        e.res[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(r)));
      }
      out.push_back(e);
    }
  }
  return out;
}

namespace {
uint64_t FindEffect(uint64_t p, uint64_t key) {
  uint64_t found = 0;
  ForEachEffect(p, [&](uint64_t eff) {
    if (eff == key) found = eff;
  });
  return found;
}
}  // namespace

bool ExpireEffectNow(int32_t id, uint64_t key) {
  const uint64_t p = ClockSymbolsOk() ? LookupSprite(id) : 0;
  const uint64_t g = GameObject();
  if (!p || !g || !FindEffect(p, key)) return false;
  if (R<uint32_t>(key + sym::kOffEffType) != 4096) return false;  // running timed effects only (a delayed one would start)
  const uint32_t now = R<uint32_t>(g + 0x7820);
  if (static_cast<int32_t>(R<uint32_t>(key + sym::kOffEffTick) - now) <= 1) return true;
  W<uint32_t>(key + sym::kOffEffTick, now + 1);
  W<int32_t>(p + sym::kOffSpriteForceEffects, 1);
  return true;
}

bool QuietColorEffect(int32_t id, uint64_t key) {
  static const int ok = AllOk({sym::kRvaColorRefresh}) ? 1 : 0;
  const uint64_t p = ok && ClockSymbolsOk() ? LookupSprite(id) : 0;
  if (!p || !FindEffect(p, key)) return false;
  const int op = R<int32_t>(key + sym::kOffEffOpcode);
  // Pulse/glow/light add their colour (type 1/2 entries): 0 adds nothing. Tint multiplies (type 0): white.
  uint32_t neutral;
  if (op == 8 || op == 9 || op == 52) neutral = 0;
  else if (op == 51) neutral = 0xFFFFFF00u;
  else return false;
  if (R<uint32_t>(key + sym::kOffEffParam1) == neutral) return false;
  W<uint32_t>(key + sym::kOffEffParam1, neutral);
  W<int32_t>(p + sym::kOffSpriteColorRefresh, 1);
  W<int32_t>(p + sym::kOffSpriteForceEffects, 1);
  return true;
}

bool SetEffectResource(int32_t id, uint64_t key, const char* res) {
  static const int ok = AllOk({sym::kRvaEffResLea}) ? 1 : 0;
  const uint64_t p = ok && ClockSymbolsOk() ? LookupSprite(id) : 0;
  if (!p || !FindEffect(p, key)) return false;
  for (int i = 0; i < 8; ++i) W<char>(key + sym::kOffEffRes + i, res && *res ? *res++ : 0);
  return true;
}

int SpriteTextHeight(int32_t id) {
  static const int ok = AllOk({sym::kRvaFxRectCall}) ? 1 : 0;
  const uint64_t p = ok ? LookupSprite(id) : 0;
  if (!p) return -1;
  const uint64_t anim = R<uint64_t>(p + sym::kOffSpriteAnim);
  if (!PlausiblePtr(anim)) return -1;
  const uint64_t vt = R<uint64_t>(anim);
  if (!PlausiblePtr(vt)) return -1;
  using FxRectFn = void(__fastcall*)(uint64_t anim, int32_t* rect, int32_t* ref, int z);
  const auto fn = reinterpret_cast<FxRectFn>(R<uint64_t>(vt + sym::kSlotCalcFxRect));
  int32_t rect[4] = {}, ref[2] = {};
  const int z = R<int32_t>(p + sym::kOffSpriteZ);
  fn(anim, rect, ref, z);
  const int h = ref[1] + z;
  return h > 0 && h < 1000 ? h : -1;
}

void SetResistListener(ResistFn fn) {
  if (fn && !AllOk({sym::kRvaResistMark})) {
    Log("combat: CheckSave resist mark differs; no resist events");
    return;
  }
  g_resist_fn = fn;
}

int PersistentCount(int32_t id) {
  const uint64_t p = ClockSymbolsOk() ? LookupSprite(id) : 0;
  if (!p) return 0;
  int n = 0;
  uint64_t node = R<uint64_t>(p + sym::kOffSpritePersist);
  for (; node && n < 4096 && PlausiblePtr(node); node = R<uint64_t>(node)) ++n;
  uint64_t node2 = R<uint64_t>(p + 0x18D8 + 8);
  for (; node2 && n < 8192 && PlausiblePtr(node2); node2 = R<uint64_t>(node2)) ++n;
  return n;
}

// --- projectiles held with their caster ------------------------------------------------------------
namespace {
ProjGateFn g_proj_gate = nullptr;
using ObjFn = void(__fastcall*)(void*);
std::map<uint64_t, ObjFn> g_proj_orig;  // vtable -> original AIUpdate
ProjTickFn g_proj_tick = nullptr;

using plat::InGameImage;

bool LingerOk() {
  static const int ok =
      AllOk({sym::kRvaAreaAI, sym::kRvaSwarmAI, sym::kRvaAreaArrived, sym::kRvaSwarmArrived}) ? 1 : 0;
  return ok != 0;
}

// A landed cloud/swarm (its "arrived" flag), or a globe (always): it pulses where it is instead of flying.
// Conflagration's object is not one of them: its AIUpdate (win 14026DC30, stages 0..7) is only the spell's cinematic, from
// the camera swing to the movie and the flames. Counted as a cloud it had a round's 75 ticks, then stood still in the dark
// with the game frozen until its caster's next turn. The burning after it is an attached object on the victim (ShiftEffectClock).
bool LingeringFn(uint64_t fn, uint64_t o) {
  if (!LingerOk()) return false;
  if (fn == sym::kImageBase + sym::kRvaGlobeAI) {
    static const int ok = AllOk({sym::kRvaGlobeAI}) ? 1 : 0;
    return ok != 0;
  }
  return (fn == sym::kImageBase + sym::kRvaAreaAI || fn == sym::kImageBase + sym::kRvaSwarmAI) &&
         R<int32_t>(o + sym::kOffProjArrived) != 0;
}

MissedKnifeFn g_knife_tick = nullptr;
KnifeGoneFn g_knife_gone = nullptr;

bool KnifeMissed(uint64_t fn, uint64_t o) {
  return g_knife_tick && fn == sym::kImageBase + sym::kRvaIceKnifeAI && R<int32_t>(o + sym::kOffIceKnifeTarget) == -1 &&
         R<uint32_t>(o + sym::kOffIceKnifeMelt) != 0;
}

// True: the update of a missed knife is done here.
bool MissedKnifeUpdate(void* obj, uint64_t o, ObjFn orig) {
  const uint64_t g = GameObject();
  if (!g || !KnifeMissed(reinterpret_cast<uint64_t>(orig), o)) return false;
  const uint32_t now = R<uint32_t>(g + 0x7820);
  MissedKnife k;
  k.id = R<int32_t>(o + sym::kOffSpriteId), k.caster = R<int32_t>(o + sym::kOffProjSource);
  k.on_ground = R<int32_t>(o + sym::kOffIceKnifeZ) == 0;
  k.x = R<int32_t>(o + sym::kOffSpritePosX), k.y = R<int32_t>(o + sym::kOffSpritePosY);
  k.left = static_cast<int32_t>(R<uint32_t>(o + sym::kOffIceKnifeMelt) - now);
  if (!g_knife_tick(&k)) return false;
  W<uint32_t>(o + sym::kOffIceKnifeMelt, now + static_cast<uint32_t>(std::max(k.left, 0)));
  g_proj_tick ? g_proj_tick(k.id, orig, obj) : orig(obj);  // may delete the knife: only its id is used from here on
  if (!LookupObject(k.id) && g_knife_gone) g_knife_gone(k.id);
  return true;
}

void __fastcall HookProjAI(void* obj) {
  const uint64_t o = reinterpret_cast<uint64_t>(obj);
  const auto it = g_proj_orig.find(R<uint64_t>(o));
  if (it == g_proj_orig.end()) return;  // cannot happen: only hooked vtables call here
  if (MissedKnifeUpdate(obj, o, it->second)) return;
  if (g_proj_gate) {
    const uint64_t fn = reinterpret_cast<uint64_t>(it->second);
    const bool lingers = LingeringFn(fn, o);
    if (!g_proj_gate(R<int32_t>(o + sym::kOffProjSource), R<int32_t>(o + sym::kOffSpriteId), lingers)) return;
  }
  if (g_proj_tick) return g_proj_tick(R<int32_t>(o + sym::kOffSpriteId), it->second, obj);
  it->second(obj);
}

bool HookVtable(uint64_t vtbl) {
  if (g_proj_orig.count(vtbl)) return true;
  static const int ok = AllOk({sym::kRvaGetObjectType}) ? 1 : 0;
  if (!ok || !InGameImage(vtbl, false)) return false;
  if (R<uint64_t>(vtbl + sym::kVtblObjGetType) != sym::kImageBase + sym::kRvaGetObjectType) return false;
  const uint64_t slot = vtbl + sym::kVtblObjAIUpdate, fn = R<uint64_t>(slot);
  if (!InGameImage(fn, true)) return false;
  const uint64_t mine = reinterpret_cast<uint64_t>(&HookProjAI);
  g_proj_orig[vtbl] = reinterpret_cast<ObjFn>(fn);
  if (!plat::WriteProtected(reinterpret_cast<void*>(slot), &mine, 8)) {
    g_proj_orig.erase(vtbl);
    return false;
  }
  Log("combat: projectile vtable %llX hooked (AIUpdate %llX)", static_cast<unsigned long long>(vtbl),
      static_cast<unsigned long long>(fn));
  return true;
}
}  // namespace

void SetProjectileGate(ProjGateFn run) { g_proj_gate = run; }
void SetProjectileScope(ProjTickFn tick) { g_proj_tick = tick; }
bool WatchProjectile(int32_t id) {
  const uint64_t p = LookupObject(id);
  return p && R<uint8_t>(p + 8) == 0 && HookVtable(R<uint64_t>(p));
}

bool InstallMissedKnives(MissedKnifeFn tick, KnifeGoneFn gone) {
  if (!AllOk({sym::kRvaIceKnifeAI, sym::kRvaIceKnifeMiss, sym::kRvaIceKnifeMeltSet, sym::kRvaIceKnifeMeltRead})) return false;
  // Its class is hooked here, not when the first one flies: real time never calls WatchProjectiles.
  if (!g_proj_orig.count(sym::kVaIceKnifeVtbl) &&
      R<uint64_t>(sym::kVaIceKnifeVtbl + sym::kVtblObjAIUpdate) != sym::kImageBase + sym::kRvaIceKnifeAI)
    return false;
  if (!HookVtable(sym::kVaIceKnifeVtbl)) return false;
  g_knife_tick = tick, g_knife_gone = gone;
  return true;
}

bool KnifeOnGround(int32_t projectile) {
  const uint64_t p = LookupObject(projectile);
  if (!p || R<uint64_t>(p) != sym::kVaIceKnifeVtbl) return false;
  return KnifeMissed(sym::kImageBase + sym::kRvaIceKnifeAI, p) && R<int32_t>(p + sym::kOffIceKnifeZ) == 0;
}

bool ProjectileLingers(int32_t projectile) {
  const uint64_t p = LookupObject(projectile);
  if (!p || R<uint8_t>(p + 8) != 0) return false;
  const auto it = g_proj_orig.find(R<uint64_t>(p));
  if (it == g_proj_orig.end()) return false;
  return LingeringFn(reinterpret_cast<uint64_t>(it->second), p);
}

namespace {
// The object of a landed Swarm Curse, 0 for anything else.
uint64_t LandedSwarm(int32_t projectile) {
  const uint64_t p = LookupObject(projectile);
  if (!p || R<uint8_t>(p + 8) != 0) return 0;
  const auto it = g_proj_orig.find(R<uint64_t>(p));
  if (it == g_proj_orig.end() || reinterpret_cast<uint64_t>(it->second) != sym::kImageBase + sym::kRvaSwarmAI) return 0;
  return LingerOk() && R<int32_t>(p + sym::kOffProjArrived) != 0 ? p : 0;
}
// The list node of one victim (0 = not one of its victims); `all` collects every id.
uint64_t SwarmNode(uint64_t swarm, int32_t victim, std::vector<int32_t>* all) {
  uint64_t node = R<uint64_t>(swarm + sym::kOffSwarmVictims);
  for (int guard = 0; PlausiblePtr(node) && guard < 256; ++guard) {
    const int32_t id = R<int32_t>(node + 0x10);
    if (all) all->push_back(id);
    else if (id == victim) return node;
    node = R<uint64_t>(node);
  }
  return 0;
}
}  // namespace

int SwarmTicks(int32_t projectile) {
  const uint64_t p = LandedSwarm(projectile);
  return p ? std::max<int>(R<int16_t>(p + sym::kOffSwarmLeft), 0) : -1;
}

std::vector<int32_t> SwarmVictims(int32_t projectile) {
  std::vector<int32_t> ids;
  if (const uint64_t p = LandedSwarm(projectile)) SwarmNode(p, -1, &ids);
  return ids;
}

void SwarmSetTicks(int32_t projectile, int ticks) {
  if (const uint64_t p = LandedSwarm(projectile)) W<int16_t>(p + sym::kOffSwarmLeft, static_cast<int16_t>(ticks));
}

// The engine bites everybody in the list at once, so for this one update the list is the one victim: 76 -> 75 is a bite. The
// list, the counter and the delay are put back after it. The swarm can't go away in it: it does that at 0 only.
bool SwarmBite(int32_t projectile, int32_t victim) {
  const uint64_t p = LandedSwarm(projectile);
  const uint64_t node = p ? SwarmNode(p, victim, nullptr) : 0;
  if (!node) return false;
  const uint64_t head = R<uint64_t>(p + sym::kOffSwarmVictims), next = R<uint64_t>(node);
  const int16_t left = R<int16_t>(p + sym::kOffSwarmLeft), delay = R<int16_t>(p + sym::kOffSwarmDelay);
  const ObjFn update = g_proj_orig.find(R<uint64_t>(p))->second;
  W<uint64_t>(p + sym::kOffSwarmVictims, node);
  W<uint64_t>(node, 0);
  W<int16_t>(p + sym::kOffSwarmLeft, 76);
  W<int16_t>(p + sym::kOffSwarmDelay, 0);
  if (g_proj_tick) g_proj_tick(projectile, update, reinterpret_cast<void*>(p));
  else update(reinterpret_cast<void*>(p));
  if (LandedSwarm(projectile) != p) return true;  // cannot happen; then nothing of it may be written
  W<uint64_t>(node, next);
  W<uint64_t>(p + sym::kOffSwarmVictims, head);
  W<int16_t>(p + sym::kOffSwarmLeft, left);
  W<int16_t>(p + sym::kOffSwarmDelay, delay);
  return true;
}

namespace {
uint64_t GlobeObject(int32_t projectile) {
  const uint64_t p = LookupObject(projectile);
  if (!p || R<uint8_t>(p + 8) != 0) return 0;
  const auto it = g_proj_orig.find(R<uint64_t>(p));
  if (it == g_proj_orig.end() || reinterpret_cast<uint64_t>(it->second) != sym::kImageBase + sym::kRvaGlobeAI) return 0;
  return LingerOk() && AllOk({sym::kRvaGlobeAI}) && GameObject() ? p : 0;
}
}  // namespace

int32_t GlobeTicks(int32_t projectile) {
  const uint64_t p = GlobeObject(projectile);
  if (!p) return -1;
  return std::max(static_cast<int32_t>(R<uint32_t>(p + sym::kOffGlobeEnd) - R<uint32_t>(GameObject() + 0x7820)), 0);
}

void GlobeHold(int32_t projectile, int32_t left, bool protect) {
  const uint64_t p = GlobeObject(projectile);
  if (!p) return;
  W<uint32_t>(p + sym::kOffGlobeEnd, R<uint32_t>(GameObject() + 0x7820) + static_cast<uint32_t>(std::max(left, 0)));
  W<int16_t>(p + sym::kOffGlobePulse, protect ? 0 : 75);
}

bool GlobeProtect(int32_t projectile, int32_t left) {
  const uint64_t p = left > 0 ? GlobeObject(projectile) : 0;
  if (!p) return false;
  GlobeHold(projectile, left, true);
  const ObjFn update = g_proj_orig.find(R<uint64_t>(p))->second;
  if (g_proj_tick) g_proj_tick(projectile, update, reinterpret_cast<void*>(p));
  else update(reinterpret_cast<void*>(p));
  return true;
}

int32_t GameFreezeOwner() {
  static const int ok = AllOk({sym::kRvaFreezeOwnerCmp}) ? 1 : 0;
  const uint64_t pst = ok ? R<uint64_t>(sym::kVaPlanescape) : 0;
  return pst ? R<int32_t>(pst + sym::kOffPstFreezeOwner) : -1;
}

// Probe: the PST "cinematic" spell projectiles (Celestial Host win 140268EA0 and kin) run their stage machine only
// while game +0xCE90 <= 0 and their +0x224 equals game +0xB8A4, and leave stage 0 once g_PST +0x674 (the game freeze
// owner, sub_14025AB10) is theirs, or game +0xB8A4 == 1, or game +0xB558 == 65902.
std::string CinematicProbe(int32_t projectile) {
  const uint64_t p = LookupObject(projectile);
  const uint64_t g = GameObject();
  const uint64_t pst = R<uint64_t>(sym::kVaPlanescape);
  if (!p || !g || !pst) return "?";
  char b[200];
  std::snprintf(b, sizeof b, "stage %u, own %d vs game %d, game+CE90 %d, freeze owner %X (me %X), game+B558 %d",
                R<uint8_t>(p + 504), R<int32_t>(p + 548), R<int32_t>(g + 47268), R<int32_t>(g + 52880),
                static_cast<unsigned>(R<int32_t>(pst + 1652)), static_cast<unsigned>(R<int32_t>(p + 72)), R<int32_t>(g + 46424));
  return b;
}

uint64_t ProjectileUpdateFn(int32_t projectile) {
  const uint64_t p = LookupObject(projectile);
  if (!p || R<uint8_t>(p + 8) != 0) return 0;
  const uint64_t vt = R<uint64_t>(p);
  const auto it = g_proj_orig.find(vt);
  return it != g_proj_orig.end() ? reinterpret_cast<uint64_t>(it->second) : R<uint64_t>(vt + sym::kVtblObjAIUpdate);
}

void WatchProjectiles() {
  if (!g_proj_gate) return;
  const int max = R<int16_t>(sym::kVaObjMax);
  for (int i = 0; i <= max; ++i) {
    const uint64_t e = sym::kVaObjArray + 16ull * i;
    const uint64_t p = R<uint64_t>(e + 8);
    if (!PlausiblePtr(p) || R<uint8_t>(p + 8) != 0) continue;
    if (R<int32_t>(p + sym::kOffSpriteId) != ((i << 16) | R<uint16_t>(e))) continue;
    if (R<int32_t>(p + sym::kOffProjSource) == -1) continue;
    HookVtable(R<uint64_t>(p));
  }
}

// --- pacing --------------------------------------------------------------------------------------
namespace {
bool RunOk() {
  static const int ok = AllOk({sym::kRvaSetRunning, sym::kRvaRunScale, sym::kRvaSlotSetRunning}) ? 1 : 0;
  return ok != 0;
}
uint64_t AnimOf(uint64_t p) {
  const uint64_t a = R<uint64_t>(p + sym::kOffSpriteAnim);
  return PlausiblePtr(a) ? a : 0;
}
}  // namespace

void ForceRun(int32_t id, bool run, uint8_t run_scale_other) {
  const uint64_t p = RunOk() ? LookupSprite(id) : 0;
  const uint64_t a = p ? AnimOf(p) : 0;
  if (!a) return;
  if (R<uint64_t>(a) == sym::kVaAnimPstVtable) {
    const bool running = R<int32_t>(a + sym::kOffAnimRunFlag) == 1;
    // The run scale may be 0 for animations without a run sequence: then the walk scale doubles.
    const double rs = R<double>(a + sym::kOffAnimRunScale), ws = R<double>(a + sym::kOffAnimWalkScale);
    using SetRunningFn = int64_t(__fastcall*)(uint64_t, int, int);
    const auto set_running = reinterpret_cast<SetRunningFn>(R<uint64_t>(R<uint64_t>(a) + sym::kVtblAnimSetRunning));
    if (rs >= 1.0) {
      if (run != running) {
        set_running(a, run ? 1 : 0, 0);
        // The walk/run cycle is picked by the animation's SetSequence only (symbols.h AnimPst.vtbl.SetSequence):
        // mid-walk, set the walk sequence again so the frames match the new speed (Withdraw walks).
        // Only when the cycle changes (4 run, 5 walk): an AI chasing its target (Attack) has the engine turn
        // running off again every tick, and setting the sequence each time restarts the cycle at frame 0 (the
        // creature glides on one frame).
        static const int seq_ok = AllOk({sym::kRvaSlotAnimSetSeq}) ? 1 : 0;
        const int16_t want = run ? sym::kAnimCycleRun : sym::kAnimCycleWalk;
        // An animation without run frames stays on the walk cycle when running: remembered, not re-set every tick.
        static std::unordered_map<uint64_t, int16_t> no_cycle;  // anim -> the cycle it could not take
        const auto nc = no_cycle.find(a);
        if (seq_ok && R<uint16_t>(p + sym::kOffSpriteSequence) == sym::kSeqWalk && R<int16_t>(a + sym::kOffAnimCycle) != want &&
            (nc == no_cycle.end() || nc->second != want)) {
          using SetSeqFn = int64_t(__fastcall*)(uint64_t, int16_t);
          reinterpret_cast<SetSeqFn>(R<uint64_t>(R<uint64_t>(a) + sym::kVtblAnimSetSeq))(a, static_cast<int16_t>(sym::kSeqWalk));
          if (R<int16_t>(a + sym::kOffAnimCycle) != want) no_cycle[a] = want;
        }
      }
      return;
    }
    // No run sequence: walk frames, run speed.
    if (run && ws >= 1.0 && R<uint8_t>(a + sym::kOffAnimMoveScale) < run_scale_other)
      W<uint8_t>(a + sym::kOffAnimMoveScale, run_scale_other);
    else if (!run && R<uint8_t>(a + sym::kOffAnimMoveScale) == run_scale_other)
      W<uint8_t>(a + sym::kOffAnimMoveScale, static_cast<uint8_t>(ws + 0.5));
    return;
  }
  // Other animations have no run sequence: keep the walk frames at the run speed.
  const uint8_t def = R<uint8_t>(a + sym::kOffAnimMoveScale + 1);
  if (run) {
    if (R<uint8_t>(a + sym::kOffAnimMoveScale) < run_scale_other) W<uint8_t>(a + sym::kOffAnimMoveScale, run_scale_other);
  } else if (R<uint8_t>(a + sym::kOffAnimMoveScale) == run_scale_other && def) {
    W<uint8_t>(a + sym::kOffAnimMoveScale, def);
  }
}

uint8_t MoveScale(int32_t id) {
  const uint64_t p = RunOk() ? LookupSprite(id) : 0;
  const uint64_t a = p ? AnimOf(p) : 0;
  return a ? R<uint8_t>(a + sym::kOffAnimMoveScale) : 0;
}

void KeepBattleMusic(int32_t id, int ticks) {
  static const int ok = AllOk({sym::kRvaBattleCounter}) ? 1 : 0;
  const uint64_t p = ok ? LookupSprite(id) : 0;
  if (!p) return;
  const uint64_t area = R<uint64_t>(p + sym::kOffSpriteArea);
  if (!PlausiblePtr(area)) return;
  if (R<int32_t>(area + sym::kOffAreaBattleCounter) < ticks) W<int32_t>(area + sym::kOffAreaBattleCounter, ticks);
}

namespace {
uint64_t ViewArea() {
  const uint64_t g = GameObject();
  if (!g) return 0;
  const uint64_t a = R<uint64_t>(g + sym::kOffGameAreas + 8ull * R<uint8_t>(g + sym::kOffGameVisibleIdx));
  return PlausiblePtr(a) ? a : 0;
}
}  // namespace

uint64_t VisibleAreaKey() { return ViewArea(); }

int VisibleBattleCounter() {
  static const int ok = AllOk({sym::kRvaBattleCounter}) ? 1 : 0;
  const uint64_t a = ok ? ViewArea() : 0;
  return a ? R<int32_t>(a + sym::kOffAreaBattleCounter) : -1;
}

namespace {
bool CameraOk() {
  static const int ok = AllOk({sym::kRvaSetViewPos, sym::kRvaCenterLeaderJmp, sym::kRvaVisibleArea}) ? 1 : 0;
  return ok != 0;
}
}  // namespace

namespace {
uint64_t g_reveal_area = 0;  // compare only
std::vector<int32_t> g_revealed;
}  // namespace

void RevealCombatants(int32_t anchor, const std::vector<int32_t>& ids, int radius) {
  static const int ok = AllOk({sym::kRvaVisMapLea, sym::kRvaVisMasks}) ? 1 : 0;
  if (!ok) return;
  // The area the party stands in now; marks from another area are forgotten, never written (that
  // area may be gone).
  const uint64_t ap = LookupSprite(anchor);
  const uint64_t area = ap ? R<uint64_t>(ap + sym::kOffSpriteArea) : 0;
  if (area != g_reveal_area) g_revealed.clear();
  g_reveal_area = area;
  if (!area || !PlausiblePtr(area)) return;
  const uint64_t tiles = R<uint64_t>(area + sym::kOffAreaVisMap);
  const int w = R<int16_t>(area + sym::kOffAreaVisMap + 8);
  const int h = (R<int32_t>(area + sym::kOffAreaHeightPx) + sym::kVisTile - 1) / sym::kVisTile;
  if (!PlausiblePtr(tiles) || w <= 0 || h <= 0 || w > 4096 || h > 4096) return;
  std::vector<int32_t> now;
  const int r = radius / sym::kVisTile;
  for (int32_t id : ids) {
    const uint64_t p = LookupSprite(id);
    if (!p || R<uint64_t>(p + sym::kOffSpriteArea) != area) continue;
    const int tx = R<int32_t>(p + sym::kOffSpritePos) / sym::kVisTile;
    const int ty = R<int32_t>(p + sym::kOffSpritePos + 4) / sym::kVisTile;
    for (int dy = -r; dy <= r; ++dy)
      for (int dx = -r; dx <= r; ++dx) {
        const int x = tx + dx, y = ty + dy;
        if (dx * dx + dy * dy > r * r + r || x < 0 || y < 0 || x >= w || y >= h) continue;
        now.push_back(y * w + x);
      }
  }
  std::sort(now.begin(), now.end());
  now.erase(std::unique(now.begin(), now.end()), now.end());
  for (int32_t t : g_revealed)
    if (!std::binary_search(now.begin(), now.end(), t))
      W<uint16_t>(tiles + 2ull * t, static_cast<uint16_t>(R<uint16_t>(tiles + 2ull * t) & ~sym::kVisCombat));
  for (int32_t t : now)
    W<uint16_t>(tiles + 2ull * t, static_cast<uint16_t>(R<uint16_t>(tiles + 2ull * t) | sym::kVisCombat | sym::kVisExplored));
  g_revealed.swap(now);
}

bool Fog(int32_t anchor, int how, FogState* out) {
  static const int ok = AllOk({sym::kRvaVisMapLea, sym::kRvaVisMasks}) ? 1 : 0;
  const uint64_t p = ok ? LookupSprite(anchor) : 0;
  const uint64_t area = p ? R<uint64_t>(p + sym::kOffSpriteArea) : 0;
  if (!area || !PlausiblePtr(area)) return false;
  const uint64_t tiles = R<uint64_t>(area + sym::kOffAreaVisMap);
  const int w = R<int16_t>(area + sym::kOffAreaVisMap + 8);
  const int h = (R<int32_t>(area + sym::kOffAreaHeightPx) + sym::kVisTile - 1) / sym::kVisTile;
  if (!PlausiblePtr(tiles) || w <= 0 || h <= 0 || w > 4096 || h > 4096) return false;
  FogState f;
  f.w = w, f.h = h, f.cells = w * h;
  f.seen.resize(size_t(f.cells));
  for (int i = 0; i < f.cells; ++i) {
    uint16_t v = R<uint16_t>(tiles + 2ull * i);
    if (how == 0 && !(v & 0x7FFF)) W<uint16_t>(tiles + 2ull * i, v = 0);
    if (how == 1) W<uint16_t>(tiles + 2ull * i, v = uint16_t(v | sym::kVisExplored));
    f.seen[size_t(i)] = (v & sym::kVisExplored) != 0;
    f.explored += f.seen[size_t(i)];
  }
  *out = std::move(f);
  return true;
}

int PartyVisBits(int32_t id) {
  static const int ok = AllOk({sym::kRvaVisMapLea, sym::kRvaVisMasks}) ? 1 : 0;
  if (!ok) return -1;
  const uint64_t p = LookupSprite(id);
  const uint64_t area = p ? R<uint64_t>(p + sym::kOffSpriteArea) : 0;
  if (!area || !PlausiblePtr(area)) return -1;
  const uint64_t tiles = R<uint64_t>(area + sym::kOffAreaVisMap);
  const int w = R<int16_t>(area + sym::kOffAreaVisMap + 8);
  const int h = (R<int32_t>(area + sym::kOffAreaHeightPx) + sym::kVisTile - 1) / sym::kVisTile;
  if (!PlausiblePtr(tiles) || w <= 0 || h <= 0 || w > 4096 || h > 4096) return -1;
  const int tx = R<int32_t>(p + sym::kOffSpritePos) / sym::kVisTile;
  const int ty = R<int32_t>(p + sym::kOffSpritePos + 4) / sym::kVisTile;
  if (tx < 0 || ty < 0 || tx >= w || ty >= h) return -1;
  return R<uint16_t>(tiles + 2ull * (ty * w + tx)) & 0x7FFF & ~sym::kVisCombat;
}

namespace {
using UseItemFn = int64_t(__fastcall*)(void*, void*);
using UseItemPointFn = int64_t(__fastcall*)(void*);
UseItemFn g_use_item = nullptr;
UseItemPointFn g_use_item_point = nullptr;
std::vector<int32_t> g_item_users;
void NoteItemUser(void* sprite) {
  const int32_t id = sprite ? R<int32_t>(reinterpret_cast<uint64_t>(sprite) + sym::kOffSpriteId) : -1;
  if (id != -1 && g_item_users.size() < 64 &&
      std::find(g_item_users.begin(), g_item_users.end(), id) == g_item_users.end())
    g_item_users.push_back(id);
}
std::vector<ItemUseFn> g_item_listeners;
void TellItemUse(const ItemUse& u) {
  if (u.id == -1 || u.res.empty()) return;
  for (size_t i = 0; i < g_item_listeners.size(); ++i) g_item_listeners[i](u);
}
// Asked before the engine's handler runs: the last one of a stack is gone from its slot afterwards.
ItemUse ItemUseBefore(void* sprite) {
  ItemUse u;
  if (g_item_listeners.empty() || !sprite) return u;
  u.id = R<int32_t>(reinterpret_cast<uint64_t>(sprite) + sym::kOffSpriteId);
  const Carried c = OrderedItem(u.id);
  u.res = c.res, u.identified = (c.flags & sym::kItemIdentified) != 0;
  return u;
}
// The handler runs on every tick the order is current, also while its creature walks up to the target: the item is used
// only when it says ACTION_DONE (-1; -2 = it could not, 0 and 1 = not yet).
int64_t __fastcall HookUseItem(void* self, void* target) {
  const ItemUse u = ItemUseBefore(self);
  const int64_t r = g_use_item(self, target);
  if (static_cast<int16_t>(r) == -1) NoteItemUser(self), TellItemUse(u);
  return r;
}
int64_t __fastcall HookUseItemPoint(void* self) {
  const ItemUse u = ItemUseBefore(self);
  const int64_t r = g_use_item_point(self);
  if (static_cast<int16_t>(r) == -1) NoteItemUser(self), TellItemUse(u);
  return r;
}
using InvApplyFn = uint64_t(__fastcall*)(void*, int16_t, int32_t, void*, void*, void*);
InvApplyFn g_inv_apply = nullptr;
InventoryUseGate g_inv_gate = nullptr;
uint64_t __fastcall HookInvApply(void* screen, int16_t slot, int32_t sprite, void* ability, void* type, void* item) {
  if (g_inv_gate && !g_inv_gate(sprite)) return 0;  // refused: nothing applied, no charge used
  ItemUse u;
  const uint64_t it = reinterpret_cast<uint64_t>(item), ab = reinterpret_cast<uint64_t>(ability);
  // an empty item that has charges only gets the engine's error line (lin 3F82B0: ability +0x24 == 3, no uses, +0x22 set)
  const bool empty = it && ab && R<uint16_t>(ab + sym::kOffAbilityWhenEmpty) == 3 && !R<uint16_t>(it + sym::kOffItemUses) &&
                     R<uint16_t>(ab + sym::kOffAbilityCharges);
  if (!g_item_listeners.empty() && it && !empty) {
    const Carried c = ItemFactsAt(it);
    u.id = sprite, u.res = c.res, u.identified = (c.flags & sym::kItemIdentified) != 0, u.inventory = true;
  }
  const uint64_t r = g_inv_apply(screen, slot, sprite, ability, type, item);
  TellItemUse(u);
  return r;
}

bool InventoryHook() {
  if (g_inv_apply) return true;
  if (!AllOk({sym::kRvaInvApplyItem})) return false;
  // push rbp; push rbx; push rsi; push r12 = 6 bytes of whole instructions
  const uint64_t a = InlineHook(*Find(sym::kRvaInvApplyItem), 6, reinterpret_cast<void*>(&HookInvApply));
  if (!a) return false;
  g_inv_apply = reinterpret_cast<InvApplyFn>(a);
  Log("combat: inventory potion hook installed (CScreenInventory::ApplyItemOnSprite)");
  return true;
}
}  // namespace

bool InstallInventoryUseHook(InventoryUseGate gate) {
  g_inv_gate = gate;
  return InventoryHook();
}

bool AddItemUseListener(ItemUseFn fn) {
  if (std::find(g_item_listeners.begin(), g_item_listeners.end(), fn) != g_item_listeners.end()) return true;
  if (g_item_listeners.size() >= 4 || !ReachAvailable() || !InstallItemUseHooks()) return false;
  if (!InventoryHook()) Log("combat: inventory potion hook differs: items drunk on the inventory screen are not told");
  g_item_listeners.push_back(fn);
  return true;
}

bool InstallItemUseHooks() {
  if (g_use_item) return true;
  if (!AllOk({sym::kRvaUseItem, sym::kRvaUseItemPoint})) return false;
  const uint64_t a = InlineHook(*Find(sym::kRvaUseItem), 5, reinterpret_cast<void*>(&HookUseItem));
  if (!a) return false;
  g_use_item = reinterpret_cast<UseItemFn>(a);
  const uint64_t b = InlineHook(*Find(sym::kRvaUseItemPoint), 5, reinterpret_cast<void*>(&HookUseItemPoint));
  if (!b) return false;
  g_use_item_point = reinterpret_cast<UseItemPointFn>(b);
  Log("combat: item use hooks installed");
  return true;
}

bool TookItemAction(int32_t id) {
  const auto it = std::find(g_item_users.begin(), g_item_users.end(), id);
  if (it == g_item_users.end()) return false;
  g_item_users.erase(it);
  return true;
}
void ForgetItemActions() { g_item_users.clear(); }

int GameCursorState() {
  static const int ok = AllOk({sym::kRvaGameStateStore}) ? 1 : 0;
  const uint64_t g = ok ? GameObject() : 0;
  return g ? R<int16_t>(g + sym::kOffGameState) : 0;
}

bool ViewCenter(int* x, int* y) {
  const uint64_t area = CameraOk() ? ViewArea() : 0;
  if (!area) return false;
  const uint64_t inf = area + sym::kOffAreaInfinity;
  const int w = R<int32_t>(inf + sym::kOffInfRect + 8) - R<int32_t>(inf + sym::kOffInfRect);
  const int h = R<int32_t>(inf + sym::kOffInfRect + 12) - R<int32_t>(inf + sym::kOffInfRect + 4);
  *x = R<int32_t>(inf + sym::kOffInfView) + w / 2;
  *y = R<int32_t>(inf + sym::kOffInfView + 4) + h / 2;
  return true;
}

bool CinematicCamera() {
  static const bool ok = AllOk({sym::kRvaCineCamera});
  const uint64_t area = ok && CameraOk() ? ViewArea() : 0;
  return area && R<int32_t>(area + sym::kOffAreaInfinity + sym::kOffInfCineCamera) != 0;
}

void CenterView(int x, int y) {
  const uint64_t area = CameraOk() ? ViewArea() : 0;
  if (!area) return;
  const uint64_t inf = area + sym::kOffAreaInfinity;
  const int w = R<int32_t>(inf + sym::kOffInfRect + 8) - R<int32_t>(inf + sym::kOffInfRect);
  const int h = R<int32_t>(inf + sym::kOffInfRect + 12) - R<int32_t>(inf + sym::kOffInfRect + 4);
  using SetViewFn = int64_t(__fastcall*)(uint64_t, int, int, uint8_t);
  reinterpret_cast<SetViewFn>(Va(sym::kRvaSetViewPos))(inf, x - w / 2, y - h / 2, 1);
}

// --- rolls ---------------------------------------------------------------------------------------
namespace {
using HitFn = uint8_t(__fastcall*)(void*, void*, void*, int, int*, int);
using FeedBackFn = void(__fastcall*)(void*, uint32_t, int, int, uint32_t, int, int, void*);
using CheckSaveFn = int64_t(__fastcall*)(void*, void*, uint8_t*, uint8_t*, uint8_t*, uint8_t*, uint8_t*, uint8_t*);
HitFn g_hit = nullptr;
FeedBackFn g_feedback = nullptr;
CheckSaveFn g_check_save = nullptr;
int32_t g_hit_target = -1;
uint8_t g_hit_site = 0;
std::vector<RollEvent> g_rolls;

int32_t IdOf(void* sprite) {
  return sprite ? R<int32_t>(reinterpret_cast<uint64_t>(sprite) + sym::kOffSpriteId) : -1;
}

// --- dry run of Hit (symbols.h kRvaHitRand) ---
using RandFn = int64_t(__fastcall*)(int64_t, int64_t);
using CriticalsFn = void(__fastcall*)(void*, void*, int, int, int, int);
bool g_dry_ok = false, g_dry = false;
int g_dry_roll = 0;  // natural d20
RandFn g_hit_rand = nullptr;
CriticalsFn g_criticals = nullptr;

int64_t __fastcall HitRand(int64_t range, int64_t mod) { return g_dry ? g_dry_roll - 1 : g_hit_rand(range, mod); }
void __fastcall HitCriticals(void* self, void* target, int a, int b, int c, int d) {
  if (!g_dry) g_criticals(self, target, a, b, c, d);
}
struct DryCall {
  void *self, *target, *item;
  int ability, left, crit, roll;
  uint8_t hit;
};
void DryHit(uint64_t p) {
  DryCall& d = *reinterpret_cast<DryCall*>(p);
  g_dry_roll = d.roll;
  d.hit = g_hit(d.self, d.target, d.item, d.ability, &d.crit, d.left);
}
// 1..20, 0 = failed. Higher rolls never hit less, a natural 20 always hits: five calls at most.
int DryNeeds(void* self, void* target, void* item, int ability, int left) {
  if (!g_dry_ok || g_dry || !self || !target || !item) return 0;
  const uint64_t game = GameObject();
  if (!game) return 0;
  const int32_t verbose = R<int32_t>(game + sym::kOffGameVerboseRolls);
  W<int32_t>(game + sym::kOffGameVerboseRolls, 0);
  g_dry = true;
  bool ok = true;
  int lo = 1, hi = 20;  // the answer is in [lo, hi]
  while (ok && lo < hi) {
    DryCall d{self, target, item, ability, left, 0, (lo + hi) / 2, 0};
    ok = GuardedCall(&DryHit, reinterpret_cast<uint64_t>(&d));
    if (d.hit) hi = d.roll;
    else lo = d.roll + 1;
  }
  g_dry = false;
  W<int32_t>(game + sym::kOffGameVerboseRolls, verbose);
  if (!ok) {
    g_dry_ok = false;
    Log("combat: the dry run of CGameSprite::Hit faulted; hit chances fall back to THAC0 - AC");
    return 0;
  }
  return lo;
}

uint8_t HookHit(uint8_t site, void* self, void* target, void* item, int ability, int* crit, int a6) {
  const int32_t prev = g_hit_target;
  const uint8_t prev_site = g_hit_site;
  g_hit_target = IdOf(target);
  g_hit_site = site;
  const int natural = DryNeeds(self, target, item, ability, a6);  // with the same arguments, right before the real roll
  const size_t n0 = g_rolls.size();
  const uint8_t r = g_hit(self, target, item, ability, crit, a6);
  if (g_rolls.size() > n0 && g_rolls.back().actor == IdOf(self)) {
    RollEvent& e = g_rolls.back();
    if (r && crit && *crit) e.crit = true;
    e.natural = natural;
    e.foreseen = !natural || (e.roll >= natural) == (r != 0);
  } else if (g_rolls.size() == n0 && r && self && target && g_rolls.size() < 64) {
    RollEvent e;
    e.actor = IdOf(self);
    e.target = IdOf(target);
    e.success = e.sure = true;
    e.helpless = (R<uint32_t>(Stats(reinterpret_cast<uint64_t>(target))) & 0x20) != 0;
    e.site = site;
    g_rolls.push_back(e);
  }
  g_hit_target = prev;
  g_hit_site = prev_site;
  return r;
}

HitThac0Fn g_hit_thac0 = nullptr;
HitOutcomeFn g_hit_outcome = nullptr;
bool g_extra_hit = false;  // inside ExtraHit
// Swing's Hit calls: a maneuver's or weapon action's THAC0 for this one roll, then blocked or tripping hits do no damage
// (Swing goes down its miss branch, lin 4EAC10 L560-561).
uint8_t HookHitFiltered(uint8_t site, void* self, void* target, void* item, int ability, int* crit, int a6) {
  if (!g_hit_thac0 && !g_hit_outcome) return HookHit(site, self, target, item, ability, crit, a6);
  const int32_t a = IdOf(self), t = IdOf(target);
  const uint64_t p = reinterpret_cast<uint64_t>(self);
  const int add = g_hit_thac0 && p ? g_hit_thac0(a, t) : 0;
  uint64_t thac0 = 0;
  int16_t before = 0;
  if (add && PlausiblePtr(p)) {
    thac0 = Stats(p) + sym::kOffStatThac0;
    before = R<int16_t>(thac0);
    W<int16_t>(thac0, static_cast<int16_t>(before + add));
  }
  const size_t n0 = g_rolls.size();
  uint8_t r = HookHit(site, self, target, item, ability, crit, a6);
  if (thac0) W<int16_t>(thac0, before);
  RollEvent* e = g_rolls.size() > n0 ? &g_rolls.back() : nullptr;
  HitRoll h;
  h.hit = r != 0;
  h.roll = e && e->actor == a ? e->roll : 0;
  h.crit = r && crit && *crit;
  h.ranged = !((sym::kMeleeHitSites >> site) & 1);
  h.extra = g_extra_hit;
  const uint8_t out = g_hit_outcome ? g_hit_outcome(a, t, h) : 0;
  if (out && r) {
    r = 0;
    if (crit) *crit = 0;
    if (e && e->actor == a) e->success = false, e->crit = false, e->outcome = out;
  }
  return r;
}
MeleeHitFn g_melee_hit = nullptr;
uint8_t HookHitSite(uint8_t site, void* self, void* target, void* item, int ability, int* crit, int a6) {
  const uint8_t r = HookHitFiltered(site, self, target, item, ability, crit, a6);
  if (r && g_melee_hit && ((sym::kMeleeHitSites >> site) & 1)) g_melee_hit(IdOf(self), IdOf(target));
  return r;
}
uint8_t __fastcall HookHit1(void* s, void* t, void* i, int ab, int* c, int a6) { return HookHitSite(1, s, t, i, ab, c, a6); }
uint8_t __fastcall HookHit2(void* s, void* t, void* i, int ab, int* c, int a6) { return HookHitSite(2, s, t, i, ab, c, a6); }
uint8_t __fastcall HookHit3(void* s, void* t, void* i, int ab, int* c, int a6) { return HookHitSite(3, s, t, i, ab, c, a6); }

void __fastcall HookFeedBack4(void* self, uint32_t type, int total, int hit, uint32_t roll, int a6, int a7, void* str) {
  if (g_dry) return;
  if (type == 4 && g_rolls.size() < 64) {
    RollEvent e;
    e.kind = RollEvent::Attack;
    e.actor = IdOf(self);
    e.target = g_hit_target;
    e.roll = static_cast<int>(roll);
    e.total = static_cast<int16_t>(total);
    e.success = hit != 0;
    e.site = g_hit_site;
    CombatStats a, t;
    if (GetCombatStats(e.actor, &a) && GetCombatStats(e.target, &t)) e.needs = a.thac0 - t.ac;
    g_rolls.push_back(e);
  }
  g_feedback(self, type, total, hit, roll, a6, a7, str);
}

// Argument order = the engine's (save_rolls.h has the evidence).
int64_t __fastcall HookCheckSave(void* eff, void* sprite, uint8_t* death, uint8_t* wands, uint8_t* poly, uint8_t* breath,
                                 uint8_t* spell, uint8_t* resist) {
  const uint32_t flags = eff ? R<uint32_t>(reinterpret_cast<uint64_t>(eff) + sym::kOffEffSaveFlags) & 0x1F : 0;
  uint8_t* const args[kSaveRolls] = {death, wands, poly, breath, spell};
  uint8_t before[kSaveRolls] = {}, after[kSaveRolls] = {};
  for (int i = 0; i < kSaveRolls; ++i) before[i] = args[i] ? *args[i] : 0;
  const uint8_t resist_before = resist ? *resist : 0x80;
  const int64_t r = g_check_save(eff, sprite, death, wands, poly, breath, spell, resist);
  // symbols.h kRvaResistMark: the engine marks the roll when it prints "Spell resisted" (once per spell).
  if (g_resist_fn && resist && !(resist_before & 0x80) && (*resist & 0x80) && r == 0) g_resist_fn(IdOf(sprite));
  if (flags && g_rolls.size() < 64) {
    for (int i = 0; i < kSaveRolls; ++i) after[i] = args[i] ? *args[i] : 0;
    const SaveRollRead read = ReadSaveRoll(flags, before, after);
    RollEvent e;
    e.kind = RollEvent::Save;
    e.actor = IdOf(sprite);
    e.success = r == 0;
    e.save_type = read.bit;
    e.save_arg = read.arg;
    e.roll = read.roll;
    e.total = e.roll + static_cast<int32_t>(R<int32_t>(reinterpret_cast<uint64_t>(eff) + sym::kOffEffSaveBonus));
    g_rolls.push_back(e);
  }
  return r;
}
FeedBackFn g_feedback_all = nullptr;
bool g_in_hide = false;          // FeedBack is saying how a try to hide went
std::map<int32_t, int> g_casts;  // feedback 5 per sprite: the engine's "casts <spell>" line, sent when a cast fires
std::vector<SpellCast> g_cast_events;  // the same, until tbc's tick takes them
bool g_feedback_log = false;     // env PSTF_FEEDBACK_LOG: also log every FeedBack
void __fastcall HookFeedBackAll(void* self, uint32_t type, int a, int b, uint32_t c, int d, int e, void* str) {
  if (g_dry) return;
  if (g_feedback_log) Log("combat: feedback %u (%d, %d, %u) from %X", type, a, b, c, static_cast<unsigned>(IdOf(self)));
  // FeedBack(5, 0|1, ...) comes from CGameSprite::Spell/SpellPoint/SpellPST/SpellPointPST when the spell goes off
  // (lin 4CDDC0 l.821/823, 4CF7E0 l.560/562); a cast the engine refuses (no ability for the caster level) sends none.
  if (type == 5) {
    const int32_t id = IdOf(self);
    ++g_casts[id];
    if (g_cast_events.size() < 32) g_cast_events.push_back({id, CurrentSpell(id)});
  }
  // FeedBack 0x11 / 0xD: stealth succeeded / failed (lin 4D9080 Hide, 4F2620 CheckModal), shown at once
  const bool hide = type == 0x11 || type == 0xD;
  if (hide && g_rolls.size() < 64) {
    RollEvent r;
    r.kind = RollEvent::Save, r.actor = IdOf(self), r.success = type == 0x11, r.save_type = kHideRoll;
    g_rolls.push_back(r);
  }
  g_in_hide = hide;
  g_feedback_all(self, type, a, b, c, d, e, str);
  g_in_hide = false;
}
}  // namespace

std::vector<SpellCast> TakeSpellCasts() {
  std::vector<SpellCast> out;
  out.swap(g_cast_events);
  return out;
}

int SpellCasts(int32_t id) {
  if (!g_feedback_all) return -1;
  const auto it = g_casts.find(id);
  return it == g_casts.end() ? 0 : it->second;
}

bool InstallFeedbackHook(bool log) {
  if (log && !g_feedback_log) {
    g_feedback_log = true;
    Log("combat: feedback log on");
  }
  if (g_feedback_all) return true;
  const sym::Symbol* s = Find(sym::kRvaFeedBack);
  if (!s) return false;
  const uint64_t t = InlineHook(*s, 5, reinterpret_cast<void*>(&HookFeedBackAll));
  if (!t) return false;
  g_feedback_all = reinterpret_cast<FeedBackFn>(t);
  return true;
}
bool InstallFeedbackLog() { return InstallFeedbackHook(true); }

bool InstallRollHooks() {
  if (g_feedback) return true;
  if (!AllOk({sym::kRvaHitFeedbackCall, sym::kRvaSwingHit1, sym::kRvaSwingHit2, sym::kRvaSwingHit3,
              sym::kRvaThac0Ac, sym::kRvaCheckSave})) {
    Log("combat: roll hook sites differ; no dice");
    return false;
  }
  const uint64_t fb = RedirectCall(*Find(sym::kRvaHitFeedbackCall), reinterpret_cast<void*>(&HookFeedBack4));
  if (fb != sym::kVaFeedBack) return false;
  g_feedback = reinterpret_cast<FeedBackFn>(fb);
  for (uint32_t site : {sym::kRvaSwingHit1, sym::kRvaSwingHit2, sym::kRvaSwingHit3}) {
    void* hook = site == sym::kRvaSwingHit1   ? reinterpret_cast<void*>(&HookHit1)
                 : site == sym::kRvaSwingHit2 ? reinterpret_cast<void*>(&HookHit2)
                                              : reinterpret_cast<void*>(&HookHit3);
    const uint64_t h = RedirectCall(*Find(site), hook);
    if (h != sym::kVaHit) return false;
    g_hit = reinterpret_cast<HitFn>(h);
  }
  // CheckSave prologue: push rbp / push rbx / push rsi / push rdi / push r12 = 7 bytes.
  const uint64_t cs = InlineHook(*Find(sym::kRvaCheckSave), 7, reinterpret_cast<void*>(&HookCheckSave));
  if (!cs) return false;
  g_check_save = reinterpret_cast<CheckSaveFn>(cs);
  Log("combat: roll hooks installed (Hit, FeedBack 4, CheckSave)");
  return true;
}

bool InstallHitDryRun() {
  if (g_dry_ok) return true;
  if (!g_hit || !InstallFeedbackHook(false)) return false;
  if (!AllOk({sym::kRvaHitRand, sym::kRvaHitCrit1, sym::kRvaHitCrit2, sym::kRvaHitVerbose, sym::kRvaSwingItems,
              sym::kRvaSwingSlot, sym::kRvaSwingAbility}))
    return false;
  const uint64_t r = RedirectCall(*Find(sym::kRvaHitRand), reinterpret_cast<void*>(&HitRand));
  const uint64_t c1 = RedirectCall(*Find(sym::kRvaHitCrit1), reinterpret_cast<void*>(&HitCriticals));
  const uint64_t c2 = RedirectCall(*Find(sym::kRvaHitCrit2), reinterpret_cast<void*>(&HitCriticals));
  g_hit_rand = reinterpret_cast<RandFn>(r ? r : sym::kVaUtilRandInt);
  g_criticals = reinterpret_cast<CriticalsFn>(sym::kVaApplyCriticals);
  g_dry_ok = r == sym::kVaUtilRandInt && c1 == sym::kVaApplyCriticals && c2 == sym::kVaApplyCriticals;
  Log("combat: dry run of CGameSprite::Hit %s", g_dry_ok ? "installed (exact hit chances)" : "FAILED: call targets differ");
  return g_dry_ok;
}

namespace {
// The weapon in hand (CItem*), 0 = none.
uint64_t SelectedItem(uint64_t sprite) {
  const uint64_t items = PlausiblePtr(sprite) ? R<uint64_t>(sprite + sym::kOffSpriteItems) : 0;
  if (!PlausiblePtr(items)) return 0;
  const uint64_t item = R<uint64_t>(items + 8ull * R<uint8_t>(sprite + sym::kOffSpriteWeaponSlot));
  return PlausiblePtr(item) ? item : 0;
}
struct ExtraCall {
  uint8_t site, hit;
  void *self, *target, *item;
  int ability, crit;
};
void RollExtra(uint64_t p) {
  ExtraCall& c = *reinterpret_cast<ExtraCall*>(p);
  c.hit = HookHitSite(c.site, c.self, c.target, c.item, c.ability, &c.crit, 0);
}
uint8_t MeleeSite() {
  uint8_t n = 0;
  while (!((sym::kMeleeHitSites >> n) & 1)) ++n;
  return n;
}
}  // namespace

bool ExtraHit(int32_t attacker, int32_t target, bool ranged, bool* hit, bool* crit) {
  *hit = *crit = false;
  // Hit's own symbols and the weapon's place in the sprite are checked with the dry run (InstallHitDryRun).
  const uint64_t p = g_hit && g_dry_ok ? LookupSprite(attacker) : 0, t = g_hit && g_dry_ok ? LookupSprite(target) : 0;
  const uint64_t item = SelectedItem(p);
  if (!item || !PlausiblePtr(t)) return false;
  ExtraCall c{ranged ? uint8_t{0} : MeleeSite(), 0, reinterpret_cast<void*>(p), reinterpret_cast<void*>(t),
              reinterpret_cast<void*>(item), R<uint16_t>(p + sym::kOffSpriteWeaponAbility), 0};
  const size_t n0 = g_rolls.size();
  g_extra_hit = true;
  const bool ok = GuardedCall(&RollExtra, reinterpret_cast<uint64_t>(&c));
  g_extra_hit = false;
  for (size_t i = n0; i < g_rolls.size(); ++i) g_rolls[i].extra = true;
  if (!ok) {
    Log("combat: an extra attack roll of %X faulted", static_cast<unsigned>(attacker));
    return false;
  }
  *hit = c.hit != 0, *crit = c.crit != 0;
  return true;
}

int HitNeeds(int32_t attacker, int32_t target) {
  const uint64_t p = g_dry_ok ? LookupSprite(attacker) : 0, t = g_dry_ok ? LookupSprite(target) : 0;
  const uint64_t item = SelectedItem(p);
  if (!item || !PlausiblePtr(t)) return 0;
  // An armed Trip swings at -2, a weapon action at its own (HookHitFiltered adds it for the real roll).
  const int add = g_hit_thac0 ? g_hit_thac0(attacker, target) : 0;
  const uint64_t thac0 = Stats(p) + sym::kOffStatThac0;
  const int16_t before = R<int16_t>(thac0);
  if (add) W<int16_t>(thac0, static_cast<int16_t>(before + add));
  const int n = DryNeeds(reinterpret_cast<void*>(p), reinterpret_cast<void*>(t), reinterpret_cast<void*>(item),
                         R<uint16_t>(p + sym::kOffSpriteWeaponAbility), 0);
  if (add) W<int16_t>(thac0, before);
  return n;
}

namespace {
bool g_save_silent = false;
}

bool RestoreSaveFeedback() {
  if (!g_save_silent) return true;
  const sym::Symbol* s = Find(sym::kRvaSaveFeedbackRead);
  if (!s || !RestoreCode(*s, 6)) return false;
  g_save_silent = false;
  Log("combat: engine \"Save vs.\" line on");
  return true;
}

bool SilenceSaveFeedback() {
  if (g_save_silent) return true;
  const sym::Symbol* s = Find(sym::kRvaSaveFeedbackRead);
  if (!s || !AllOk({sym::kRvaSaveFeedbackRead})) {
    Log("combat: CheckSave feedback read differs; the engine's \"Save vs.\" line stays");
    return false;
  }
#ifdef PSTF_LINUX_GAME
  static const uint8_t kXorEax[] = {0x31, 0xD2, 0x90, 0x90, 0x90, 0x90};  // xor edx, edx: the Linux code reads the flags into edx
#else
  static const uint8_t kXorEax[] = {0x31, 0xC0, 0x90, 0x90, 0x90, 0x90};  // xor eax, eax; 4x nop
#endif
  g_save_silent = PatchCode(*s, kXorEax, sizeof kXorEax);
  Log("combat: engine \"Save vs.\" line %s", g_save_silent ? "off (save banner)" : "patch failed");
  return g_save_silent;
}

void SetHitFilter(HitThac0Fn thac0_add, HitOutcomeFn outcome) {
  g_hit_thac0 = thac0_add;
  g_hit_outcome = outcome;
}
void SetMeleeHitListener(MeleeHitFn fn) { g_melee_hit = fn; }

// --- effects -------------------------------------------------------------------------------------
namespace {
#pragma pack(push, 1)
struct ItemEffect {  // Item_effect_st (ITM/SPL feature block v1, 0x30 bytes)
  uint16_t opcode;
  uint8_t target, power;
  uint32_t param1, param2;
  uint8_t timing, dispel;
  uint32_t duration;
  uint8_t prob1, prob2;
  char res[8];
  uint32_t dice_count, dice_sides, save_type;
  int32_t save_bonus;
  uint32_t special;
};
#pragma pack(pop)
static_assert(sizeof(ItemEffect) == 0x30, "Item_effect_st is 0x30 bytes");
struct EnginePoint {
  int32_t x, y;
};
using DecodeEffectFn = void*(__fastcall*)(ItemEffect*, const EnginePoint*, int, const EnginePoint*, int);
using AddEffectFn = void(__fastcall*)(void* sprite, void* effect, uint8_t list, int no_save, int immediate);
}  // namespace

std::string SaveRollBytes(int32_t id) {
  const uint64_t p = LookupSprite(id);
  if (!p || !PlausiblePtr(p)) return "";
  std::string s;
  for (int i = 0; i < 9; ++i) s += (i ? "," : "") + std::to_string(R<uint8_t>(p + sym::kOffSpriteRolls + i) & 0x7F);
  return s;
}

bool EffectsAvailable() {
  static const int ok = AllOk({sym::kRvaDecodeEffect, sym::kRvaAddEffectCall}) ? 1 : 0;
  return ok != 0;
}

namespace {
using HitSoundFn = void(__fastcall*)(void* pst, uint32_t type, void* sprite);
HitSoundFn g_hit_sound = nullptr;
bool g_quiet = false;
int g_quiet_hits = 0;
void __fastcall HitSoundDetour(void* pst, uint32_t type, void* sprite) {
  if (g_quiet) ++g_quiet_hits;
  else g_hit_sound(pst, type, sprite);
}
}  // namespace
bool InstallQuietDamage() {
  if (g_hit_sound) return true;
  if (!AllOk({sym::kRvaHitSoundCall})) return false;
  g_hit_sound = reinterpret_cast<HitSoundFn>(Va(sym::kRvaHitSound));
  return RedirectCall(*Find(sym::kRvaHitSoundCall), reinterpret_cast<void*>(&HitSoundDetour)) != 0;
}
int QuietHits() { return g_quiet_hits; }

bool ApplyEffect(int32_t target, int32_t source, const EffectSpec& s) {
  if (!EffectsAvailable()) return false;
  const uint64_t p = LookupSprite(target);
  if (!p || !PlausiblePtr(p)) return false;
  const uint64_t vt = R<uint64_t>(p);
  if (!PlausiblePtr(vt)) return false;
  ItemEffect fx{};
  fx.opcode = s.opcode;
  fx.target = 1;  // self (the creature it is added to)
  fx.param1 = s.param1;
  fx.param2 = s.param2;
  fx.timing = s.timing;
  fx.duration = s.duration;
  fx.prob1 = 100;  // CGameEffect::ClearItemEffect: always
  fx.save_type = s.save_type;
  fx.save_bonus = s.save_bonus;
  fx.special = s.special;
  const uint64_t ps = source >= 0 ? LookupSprite(source) : 0;
  const EnginePoint from = ps ? EnginePoint{R<int32_t>(ps + sym::kOffSpritePos), R<int32_t>(ps + sym::kOffSpritePos + 4)}
                              : EnginePoint{-1, -1};
  const EnginePoint to{R<int32_t>(p + sym::kOffSpritePos), R<int32_t>(p + sym::kOffSpritePos + 4)};
  void* eff = reinterpret_cast<DecodeEffectFn>(sym::kImageBase + sym::kRvaDecodeEffect)(&fx, &from, source, &to, -1);
  if (!eff) return false;
  g_quiet = s.quiet;  // AddEffect applies it before it returns
  reinterpret_cast<AddEffectFn>(R<uint64_t>(vt + sym::kVtblAddEffect))(reinterpret_cast<void*>(p), eff,
                                                                         sym::kEffectListTimed, 0, 1);
  g_quiet = false;
  return true;
}

bool SpriteClass(int32_t id, uint8_t* cls, uint8_t* specific) {
  const uint64_t p = LookupSprite(id);
  if (!p) return false;
  *cls = R<uint8_t>(p + sym::kOffSpriteClass);
  *specific = R<uint8_t>(p + sym::kOffSpriteSpecific);
  return true;
}

// CDerivedStats starts with the general state (CGameEffectSleep::ApplyEffect lin 223AC0 L35: sprite dword 1018
// = +0xFE8 = kOffSpriteStatsA, |= 0x20).
int64_t SpriteState(int32_t id) {
  const uint64_t p = LookupSprite(id);
  return p ? static_cast<int64_t>(R<uint32_t>(Stats(p))) : -1;
}

std::vector<RollEvent> TakeRollEvents() {
  std::vector<RollEvent> out;
  out.swap(g_rolls);
  return out;
}

bool SetHpForTest(int32_t id, int hp, int max_hp) {
  const uint64_t p = LookupSprite(id);
  if (!p || hp < 1 || hp > 30000 || max_hp > 30000) return false;
  if (max_hp > 0) {
    // base max HP (+0x576, next to current HP: CGameAIBase::ExecuteAction win 14016C8E0 L2729 copies it to +0x574
    // on a full heal); the derived stats follow when the effects are re-evaluated, at once with +0x48BC
    W<int16_t>(p + sym::kOffSpriteHp + 2, static_cast<int16_t>(max_hp));
    W<int32_t>(p + sym::kOffSpriteForceEffects, 1);
  }
  W<int16_t>(p + sym::kOffSpriteHp, static_cast<int16_t>(hp));
  return true;
}

std::string ScanBarStrings() {
  const uint64_t g = GameObject();
  if (!g) return "";
  const uint64_t a = g + sym::kOffGameButtonArray;
  std::string out;
  for (uint32_t off = 0; off + 8 <= 0x2400; ++off) {
    int n = 0;
    while (n < 8) {
      const char c = R<char>(a + off + n);
      if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || (c >= 'a' && c <= 'z'))) break;
      ++n;
    }
    if (n >= 5 && (off == 0 || !isalnum(static_cast<unsigned char>(R<char>(a + off - 1))))) {
      char b[40];
      std::snprintf(b, sizeof b, "+%X:", off);
      out += b;
      for (int k = 0; k < n; ++k) out += R<char>(a + off + k);
      out += ' ';
      off += n;
    }
  }
  return out;
}

std::string ActiveFlags(int32_t id) {
  const uint64_t p = LookupSprite(id);
  if (!p) return "";
  char b[64];
  std::snprintf(b, sizeof b, "%d %d %d %d", R<int32_t>(p + sym::kOffSpriteActive), R<int32_t>(p + sym::kOffSpriteActive + 4), R<int32_t>(p + sym::kOffSpriteActive + 8),
                R<int32_t>(p + sym::kOffSpriteActive + 12));
  return b;
}

bool GetCombatStats(int32_t id, CombatStats* out) {
  static const int ok = AllOk({sym::kRvaThac0Ac, sym::kRvaMaxHp, sym::kRvaHp}) ? 1 : 0;
  const uint64_t p = ok ? LookupSprite(id) : 0;
  if (!p) return false;
  const uint64_t s = Stats(p);
  out->thac0 = R<int16_t>(s + sym::kOffStatThac0);
  out->ac = R<int16_t>(s + sym::kOffStatAc);
  out->max_hp = R<int16_t>(s + 4);
  out->hp = R<int16_t>(p + sym::kOffSpriteHp);
  return true;
}

int NumAttacksStat(int32_t id) {
  static const int ok = AllOk({sym::kRvaThac0Ac, sym::kRvaHalfAttack}) ? 1 : 0;
  const uint64_t p = ok ? LookupSprite(id) : 0;
  return p ? R<int16_t>(Stats(p) + sym::kOffStatNumAttacks) : -1;
}

int32_t DerivedStat(int32_t id, int stat) {
  static const int ok = AllOk({sym::kRvaStatAt}) ? 1 : 0;
  const uint64_t p = ok && stat >= 1 && stat <= 202 ? LookupSprite(id) : 0;
  if (!p) return INT32_MIN;
  return static_cast<int32_t>(
      reinterpret_cast<int64_t(__fastcall*)(uint64_t, int16_t)>(Va(sym::kRvaStatAt))(Stats(p), static_cast<int16_t>(stat)));
}

int HasMemorizedSpells(int32_t id) {
  static const int ok = AllOk({sym::kRvaMemPriest, sym::kRvaMemMage}) ? 1 : 0;
  const uint64_t p = ok ? LookupSprite(id) : 0;
  if (!p) return -1;
  for (const auto& [off, levels] : {std::pair<uint32_t, int>{sym::kOffSpriteMemPriest, 7}, {sym::kOffSpriteMemMage, 9}})
    for (int i = 0; i < levels; ++i)
      if (R<int32_t>(p + off + static_cast<uint64_t>(i) * sym::kPtrListSize + sym::kOffPtrListCount) > 0) return 1;
  return 0;
}

std::vector<MemorizedSpell> MemorizedSpells(int32_t id) {
  std::vector<MemorizedSpell> out;
  static const int ok = AllOk({sym::kRvaMemPriest, sym::kRvaMemMage}) ? 1 : 0;
  const uint64_t p = ok ? LookupSprite(id) : 0;
  if (!p) return out;
  for (const auto& [off, levels] : {std::pair<uint32_t, int>{sym::kOffSpriteMemPriest, 7}, {sym::kOffSpriteMemMage, 9}, {sym::kOffSpriteMemInnate, 1}})
    for (int i = 0; i < levels; ++i) {
      const uint64_t list = p + off + static_cast<uint64_t>(i) * sym::kPtrListSize;
      const int n = R<int32_t>(list + sym::kOffPtrListCount);
      uint64_t node = R<uint64_t>(list + 8);
      for (int k = 0; node && PlausiblePtr(node) && k < n && k < 128; ++k, node = R<uint64_t>(node)) {
        const uint64_t e = R<uint64_t>(node + 0x10);  // the CRE's memorised spell entry: resref, flags (bit 0 = still there)
        if (!PlausiblePtr(e)) continue;
        std::string res;
        for (int c = 0; c < 8 && R<char>(e + c); ++c) res += static_cast<char>(std::toupper(static_cast<unsigned char>(R<char>(e + c))));
        auto it = std::find_if(out.begin(), out.end(), [&](const MemorizedSpell& m) { return m.res == res; });
        if (it == out.end()) it = out.insert(out.end(), {res, 0});
        if (R<uint16_t>(e + 8) & 1) ++it->left;
      }
    }
  return out;
}

// CAIAction +0x20 is the object it acts on (CAIAction(short, CAIObjectType const&, ...) lin 56DE60 sets it there), laid out
// as a creature's own at sprite +0x30: name, then EA .. alignment with the instance id. CAIObjectType::Decode (lin 5E2140)
// leaves an object without name and special cases alone, and the action then goes by the instance, as after a click.
bool OrderAt(int32_t id, const std::string& bcs, int32_t target) {
  static const int ok = AllOk({sym::kRvaQueueList, sym::kRvaQueueCount, sym::kRvaClearAICurAction}) ? 1 : 0;
  const uint64_t p = ok ? LookupSprite(id) : 0, t = ok ? LookupSprite(target) : 0;
  if (!p || !t || !EvalAs(id, bcs)) return false;
  const auto aim = [&](uint64_t action) {
    const uint64_t to = action + sym::kOffActionActee + 8, from = t + sym::kOffSpriteEa;
    for (int i = 0; i < 16; ++i) W<uint8_t>(to + i, R<uint8_t>(from + i));
    W<int32_t>(to + 4, target);
    for (int i = 8; i < 13; ++i) W<uint8_t>(to + i, 0);  // no NearestEnemyOf(...) to look up any more
  };
  int n = R<int32_t>(p + sym::kOffSpriteQueueCount), done = 0;
  uint64_t node = R<uint64_t>(p + sym::kOffSpriteQueueHead);
  for (int i = 0; node && i < n && i < 64; ++i, node = R<uint64_t>(node))
    if (const uint64_t a = R<uint64_t>(node + 0x10); PlausiblePtr(a) && R<uint16_t>(a) != 0) aim(a), ++done;
  return done > 0;
}

void SetHalfAttackReal(int32_t id, bool real) {
  static const int ok = AllOk({sym::kRvaHalfAttack}) ? 1 : 0;
  const uint64_t p = ok ? LookupSprite(id) : 0;
  if (!p) return;
  const uint32_t v = R<uint32_t>(p + sym::kOffSpriteHalfAttack);
  if (((v & 1) == 0) != real) W<uint32_t>(p + sym::kOffSpriteHalfAttack, v + 1);
}

void KeepVisible(const std::vector<int32_t>& ids) {
  static const int ok = AllOk({sym::kRvaShowMonstersVis}) ? 1 : 0;
  if (!ok) return;
  for (int32_t id : ids) {
    const uint64_t p = LookupSprite(id);
    if (p && R<int16_t>(p + sym::kOffObjVisible) < sym::kVisibleCount) W<int16_t>(p + sym::kOffObjVisible, sym::kVisibleCount);
  }
}

void ResetBoredTimer() {
  static const int ok = AllOk({sym::kRvaBoredInc}) ? 1 : 0;
  const uint64_t c = ok ? R<uint64_t>(sym::kVaBaldurChitin) : 0;
  const uint64_t w = c && PlausiblePtr(c) ? R<uint64_t>(c + sym::kOffChitinWorldScreen) : 0;
  if (w && PlausiblePtr(w)) W<uint32_t>(w + sym::kOffWorldBored, 0);
}

std::vector<BarButton> ActionBarButtons() {
  std::vector<BarButton> out;
  static const int ok = AllOk({sym::kRvaButtonArray, sym::kRvaBarIcon, sym::kRvaBarDisabled}) ? 1 : 0;
  const uint64_t g = ok ? GameObject() : 0;
  if (!g) return out;
  const uint64_t arr = g + sym::kOffGameButtonArray;
  for (int i = 0; i < 12; ++i) {
    const uint64_t b = arr + static_cast<uint64_t>(sym::kButtonDataSize) * i;
    BarButton bb;
    char ref[9] = {};
    for (int k = 0; k < 8; ++k) {
      const char c = R<char>(b + sym::kOffBarIcon + k);
      if (!c) break;
      if (c < 33 || c > 126) {
        ref[0] = 0;  // not a resref
        break;
      }
      ref[k] = c;
    }
    bb.icon = ref;
    bb.disabled = R<int32_t>(b + sym::kOffBarDisabled) != 0;
    bb.count = R<uint16_t>(b + sym::kOffBarCount), bb.charges = R<uint16_t>(b + sym::kOffBarCharges);
    out.push_back(bb);
  }
  return out;
}

void ActionBarClearCounts() {
  static const int ok = AllOk({sym::kRvaButtonArray, sym::kRvaBarIcon, sym::kRvaBarDisabled}) ? 1 : 0;
  const uint64_t g = ok ? GameObject() : 0;
  if (!g) return;
  for (int i = 0; i < 12; ++i) {
    const uint64_t b = g + sym::kOffGameButtonArray + static_cast<uint64_t>(sym::kButtonDataSize) * i;
    W<uint32_t>(b + sym::kOffBarCount, 0), W<uint32_t>(b + sym::kOffBarCharges, 0);
  }
}

int ActionBarListCount() {
  static const int ok = AllOk({sym::kRvaButtonArray, sym::kRvaBarList}) ? 1 : 0;
  if (!ok) return 0;
  const uint64_t list = R<uint64_t>(sym::kVaButtonList);
  if (!PlausiblePtr(list)) return 0;
  return R<int32_t>(list + sym::kOffPtrListCount);
}
bool ActionBarScroll(int index) {
  static const int ok = AllOk({sym::kRvaButtonArray, sym::kRvaBarScroll, sym::kRvaUpdateButtons}) ? 1 : 0;
  const uint64_t g = ok ? GameObject() : 0;
  if (!g || index < 0) return false;
  const uint64_t arr = g + sym::kOffGameButtonArray;
  W<int32_t>(arr + sym::kOffBarScroll, index);
  reinterpret_cast<void(__fastcall*)(uint64_t)>(Va(sym::kRvaUpdateButtons))(arr);
  return true;
}
bool ActionBarShiftSlot11(int slot, bool on) {
  static const int ok = AllOk({sym::kRvaButtonArray, sym::kRvaBarScroll}) ? 1 : 0;
  const uint64_t g = ok ? GameObject() : 0;
  if (!g || slot != 11) return false;
  const uint64_t arr = g + sym::kOffGameButtonArray;
  if (R<int32_t>(arr + sym::kOffBarTypes + 4 * 11) != sym::kBarTypeSlot11) return false;
  const int32_t at = R<int32_t>(arr + sym::kOffBarScroll);
  W<int32_t>(arr + sym::kOffBarScroll, on ? at - sym::kBarSlot11Shift : at + sym::kBarSlot11Shift);
  return true;
}
int ActionBarStateId() {
  static const int ok = AllOk({sym::kRvaButtonArray, sym::kRvaUpdateButtons}) ? 1 : 0;
  const uint64_t g = ok ? GameObject() : 0;
  return g ? R<int32_t>(g + sym::kOffGameButtonArray + sym::kOffBarState) : -1;
}

int ActionBarScrollIndex() {
  static const int ok = AllOk({sym::kRvaButtonArray, sym::kRvaBarScroll}) ? 1 : 0;
  const uint64_t g = ok ? GameObject() : 0;
  return g ? R<int32_t>(g + sym::kOffGameButtonArray + sym::kOffBarScroll) : 0;
}
bool KeymapHas(int32_t keycode, bool ctrl) {
  const uint64_t g = GameObject();
  if (!g) return false;
  for (uint32_t i = 0; i < sym::kKeymapEntries; ++i)
    if (R<int32_t>(g + sym::kOffGameKeymapKey + 4ull * i) == keycode &&
        (R<int32_t>(g + sym::kOffGameKeymapMod + 4ull * i) != 0) == ctrl)
      return true;
  return false;
}

std::string ActionBarHex(int slot, int bytes) {
  static const int ok = AllOk({sym::kRvaButtonArray}) ? 1 : 0;
  const uint64_t g = ok ? GameObject() : 0;
  if (!g || slot < 0 || slot > 11 || bytes > 0x2A0) return "";
  const uint64_t b = g + sym::kOffGameButtonArray + static_cast<uint64_t>(sym::kButtonDataSize) * slot;
  std::string s;
  char t[4];
  for (int i = 0; i < bytes; ++i) {
    std::snprintf(t, sizeof t, "%02X", R<uint8_t>(b + i));
    s += t;
    if (i % 8 == 7) s += ' ';
  }
  return s;
}

}  // namespace pstf::engine

namespace pstf::engine {
// --- sprite update, poses, bumping ---------------------------------------------------------------------
namespace {
SpriteUpdateFn g_update = nullptr;
void(__fastcall* g_update_orig)(void*) = nullptr;
BumpGuardFn g_bump = nullptr;
using BumpFn = int64_t(__fastcall*)(void*);
BumpFn g_bump_orig = nullptr;

void OrigUpdate(void* sprite) { g_update_orig(sprite); }
void __fastcall HookSpriteUpdate(void* sprite) {
  if (!g_update) return g_update_orig(sprite);
  g_update(sprite, R<int32_t>(reinterpret_cast<uint64_t>(sprite) + sym::kOffSpriteId), &OrigUpdate);
}
int64_t __fastcall HookBumpable(void* sprite) {
  if (g_bump && sprite && g_bump(R<int32_t>(reinterpret_cast<uint64_t>(sprite) + sym::kOffSpriteId))) return 0;
  return g_bump_orig(sprite);
}
bool PoseOk() {
  static const int ok = AllOk({sym::kRvaSlotAnimSetSeq, sym::kRvaFrameSet, sym::kRvaSeqLength, sym::kRvaSetSequence}) ? 1 : 0;
  return ok != 0;
}
uint64_t PstAnim(uint64_t p) {
  const uint64_t a = p ? R<uint64_t>(p + sym::kOffSpriteAnim) : 0;
  return PlausiblePtr(a) && R<uint64_t>(a) == sym::kVaAnimPstVtable ? a : 0;
}
}  // namespace

bool InstallSpriteUpdate(SpriteUpdateFn fn) {
  if (g_update_orig) {
    g_update = fn;
    return true;
  }
  const sym::Symbol* slot = Find(sym::kRvaSlotAIUpdate);
  if (!slot || !CheckSymbol(*slot) || !AllOk({sym::kRvaAIUpdate})) return false;
  const uint64_t was = ReplacePointer(*slot, reinterpret_cast<void*>(&HookSpriteUpdate));
  if (was != sym::kImageBase + sym::kRvaAIUpdate) return false;
  g_update_orig = reinterpret_cast<void(__fastcall*)(void*)>(was);
  g_update = fn;
  Log("combat: sprite update hook installed (CGameSprite::AIUpdate slot)");
  return true;
}

namespace {
AttackCursorFn g_axe = nullptr;
void(__fastcall* g_set_cursor_orig)(void*, int) = nullptr;
// Over a hostile creature the engine shows the axe in its normal state when somebody is selected, and in target state 2 with
// mode 12 (a weapon was switched). For this one call it sees the normal state and nobody selected: the plain cursor.
void __fastcall HookSpriteSetCursor(void* sprite, int ticks) {
  const uint64_t game = GameObject();
  if (!g_axe || !game) return g_set_cursor_orig(sprite, ticks);
  const int16_t state = R<int16_t>(game + sym::kOffGameState);
  const bool axe = state == 0 || (state == 2 && R<uint8_t>(game + sym::kOffGameCursorMode) == 12);
  if (!axe || g_axe(R<int32_t>(reinterpret_cast<uint64_t>(sprite) + sym::kOffSpriteId))) return g_set_cursor_orig(sprite, ticks);
  const uint8_t selected = R<uint8_t>(game + sym::kOffGameSelectedCount);
  W<int16_t>(game + sym::kOffGameState, 0);
  W<uint8_t>(game + sym::kOffGameSelectedCount, 0);
  g_set_cursor_orig(sprite, ticks);
  W<int16_t>(game + sym::kOffGameState, state);
  W<uint8_t>(game + sym::kOffGameSelectedCount, selected);
}
}  // namespace

bool InstallAttackCursorFilter(AttackCursorFn filter) {
  if (g_set_cursor_orig) {
    g_axe = filter;
    return true;
  }
  const sym::Symbol* slot = Find(sym::kRvaSlotSpriteCursor);
  if (!slot || !CheckSymbol(*slot) || !AllOk({sym::kRvaSpriteSetCursor, sym::kRvaSpriteCursorSel, sym::kRvaGameStateStore, sym::kRvaMopCursor})) return false;
  const uint64_t was = ReplacePointer(*slot, reinterpret_cast<void*>(&HookSpriteSetCursor));
  if (was != sym::kImageBase + sym::kRvaSpriteSetCursor) return false;
  g_set_cursor_orig = reinterpret_cast<void(__fastcall*)(void*, int)>(was);
  g_axe = filter;
  Log("combat: attack cursor filter installed (CGameSprite::SetCursor slot)");
  return true;
}
int CursorShape() {
  static const int ok = AllOk({sym::kRvaSpriteSetCursor, sym::kRvaSpriteCursorSel}) ? 1 : 0;
  const uint64_t c = ok ? R<uint64_t>(sym::kVaBaldurChitin) : 0;
  const uint64_t cur = c && PlausiblePtr(c) ? R<uint64_t>(c + sym::kOffChitinCursor) : 0;
  return cur && PlausiblePtr(cur) ? R<int32_t>(cur + sym::kOffCursorShape) : -1;
}

bool InstallBumpGuard(BumpGuardFn guard) {
  if (g_bump_orig) {
    g_bump = guard;
    return true;
  }
  const sym::Symbol* a = Find(sym::kRvaBumpCall1);
  const sym::Symbol* b = Find(sym::kRvaBumpCall2);
  if (!a || !b || !CheckSymbol(*a) || !CheckSymbol(*b)) return false;
  const uint64_t t1 = RedirectCall(*a, reinterpret_cast<void*>(&HookBumpable));
  const uint64_t t2 = RedirectCall(*b, reinterpret_cast<void*>(&HookBumpable));
  if (t1 != sym::kVaCheckBumpable || t2 != sym::kVaCheckBumpable) return false;
  g_bump_orig = reinterpret_cast<BumpFn>(t1);
  g_bump = guard;
  Log("combat: bump guard installed (2 CheckBumpable calls)");
  return true;
}

namespace {
using SpecialStatesFn = int64_t(__fastcall*)(void*);
SpecialStatesFn g_special_orig = nullptr;
ConfusionWhenFn g_confusion_when = nullptr;
ConfusionRolledFn g_confusion_rolled = nullptr;
uint64_t g_do_action = 0;  // the engine's scratch action (its first word = the action id)

int64_t __fastcall HookSpecialStates(void* sprite) {
  const uint64_t p = reinterpret_cast<uint64_t>(sprite);
  if (!g_confusion_when || !(R<uint32_t>(Stats(p)) & sym::kStateConfused)) return g_special_orig(sprite);
  const int32_t id = R<int32_t>(p + sym::kOffSpriteId);
  const ConfusionDie when = g_confusion_when(id);
  if (when == ConfusionDie::Engine) return g_special_orig(sprite);
  // The die is due when tick % 75 == id % 75: the tick it reads is ours for this one call.
  const uint32_t tick = R<uint32_t>(p + sym::kOffSpriteAiTick), due = static_cast<uint32_t>(id) % sym::kConfusionPeriod;
  const uint16_t scratch = R<uint16_t>(g_do_action);
  W<uint32_t>(p + sym::kOffSpriteAiTick, when == ConfusionDie::Roll ? due : (due + 1) % sym::kConfusionPeriod);
  if (when == ConfusionDie::Roll) W<uint16_t>(g_do_action, 0xFFFF);
  const int64_t r = g_special_orig(sprite);
  W<uint32_t>(p + sym::kOffSpriteAiTick, tick);
  if (when == ConfusionDie::Roll) {
    const uint16_t picked = R<uint16_t>(g_do_action);
    if (picked == 0xFFFF) W<uint16_t>(g_do_action, scratch);  // not rolled (special states not allowed now): asked again
    else if (g_confusion_rolled) g_confusion_rolled(id, picked);
  }
  return r;
}
}  // namespace

bool InstallConfusionDie(ConfusionWhenFn when, ConfusionRolledFn rolled) {
  const sym::Symbol* call = Find(sym::kRvaSpecialStatesCall);
  if (!call || !CheckSymbol(*call) ||
      !AllOk({sym::kRvaConfusionTick, sym::kRvaDoActionLea, sym::kRvaAiTickRead}))
    return false;
#ifdef PSTF_LINUX_GAME
  g_do_action = sym::kVaDoAction;
#else
  const uint64_t lea = sym::kImageBase + sym::kRvaDoActionLea;
  g_do_action = sym::LeaTarget(lea, R<uint32_t>(lea + 3));
#endif
  const uint64_t was = RedirectCall(*call, reinterpret_cast<void*>(&HookSpecialStates));
  if (!was) return false;
  g_special_orig = reinterpret_cast<SpecialStatesFn>(was);
  g_confusion_when = when, g_confusion_rolled = rolled;
  Log("combat: confusion die hook installed (SpecialStateProcessing call)");
  return true;
}

namespace {
using CharTooltipFn = void(__fastcall*)(void* game, int32_t id, void* text);
CharTooltipFn g_tooltip_orig = nullptr;
HeadTextFn g_head_text = nullptr;
void __fastcall HookCharTooltip(void* game, int32_t id, void* text) {
  // the callee frees the CString; id -1 takes its "nothing to draw" path, which still frees it
  if (id != -1 && g_head_text && !g_head_text(id)) id = -1;
  g_tooltip_orig(game, id, text);
}
}  // namespace
bool InstallHeadTextFilter(HeadTextFn filter) {
  if (!g_tooltip_orig) {
    const sym::Symbol* s = Find(sym::kRvaCharTooltipCall);
    if (!s || !CheckSymbol(*s)) return false;
    const uint64_t was = RedirectCall(*s, reinterpret_cast<void*>(&HookCharTooltip));
    if (was != sym::kVaRenderCharTooltip) return false;
    g_tooltip_orig = reinterpret_cast<CharTooltipFn>(was);
    Log("combat: head text filter installed (uiHandleTooltip -> RenderCharacterTooltip)");
  }
  g_head_text = filter;
  return true;
}

namespace {
SearchAroundFn g_search_around = nullptr;
void(__fastcall* g_search_orig)() = nullptr;
void OrigSearch() { g_search_orig(); }
void __fastcall HookSearch() {
  perf::Scope timed("(path search)");
  if (g_search_around) return g_search_around(&OrigSearch);
  g_search_orig();
}
}  // namespace
bool InstallSearchAround(SearchAroundFn around) {
  if (!g_search_orig) {
    const sym::Symbol* s = Find(sym::kRvaSearchCall);
    if (!s || !CheckSymbol(*s)) return false;
    const uint64_t was = RedirectCall(*s, reinterpret_cast<void*>(&HookSearch));
    if (was != sym::kVaSearchThreadMain) return false;
    g_search_orig = reinterpret_cast<void(__fastcall*)()>(was);
    Log("combat: path search hook installed (CChitin::Update)");
  }
  g_search_around = around;
  return true;
}
bool IsCraniumRat(int32_t id) {
  const uint64_t p = LookupSprite(id);
  return p && R<uint8_t>(p + sym::kOffSpriteRace) == sym::kRaceCraniumRat;
}

int16_t SpriteSequence(int32_t id) {
  const uint64_t p = LookupSprite(id);
  return p ? R<int16_t>(p + sym::kOffSpriteSequence) : -1;
}

bool InAttackRound(int32_t id) {
  static const int ok = AllOk({sym::kRvaAttackFudge}) ? 1 : 0;
  const uint64_t p = ok ? LookupSprite(id) : 0;
  return p && R<int32_t>(p + sym::kOffSpriteAttackFudge) != 0;
}

int AttackRoundPos(int32_t id) {
  static const int ok = AllOk({sym::kRvaAttackRound}) ? 1 : 0;
  const uint64_t p = ok ? LookupSprite(id) : 0;
  return p ? R<int16_t>(p + sym::kOffSpriteAttackRound) : -2;
}

int AttackCell(int32_t id, int pos) {
  static const int ok = AllOk({sym::kRvaAttackRound, sym::kRvaAttackSpeed, sym::kRvaThac0Ac, sym::kRvaHalfAttack}) ? 1 : 0;
  const uint64_t p = ok && pos >= 0 && pos < 256 ? LookupSprite(id) : 0;
  const uint64_t anim = p ? R<uint64_t>(p + sym::kOffSpriteAnim) : 0;
  if (!PlausiblePtr(anim)) return -1;
  int n = R<int16_t>(Stats(p) + sym::kOffStatNumAttacks);
  if (n <= 0) return -1;
  if (n > 5) n -= 5;
  using Fn = uint8_t(__fastcall*)(uint64_t, uint8_t, uint8_t, uint8_t);
  return reinterpret_cast<Fn>(R<uint64_t>(R<uint64_t>(anim) + sym::kVtblAttackFrame))(
      anim, static_cast<uint8_t>(n), R<uint8_t>(p + sym::kOffSpriteAttackSpeed), static_cast<uint8_t>(pos));
}

void SetAttackRoundPos(int32_t id, int pos) {
  static const int ok = AllOk({sym::kRvaAttackRound}) ? 1 : 0;
  const uint64_t p = ok ? LookupSprite(id) : 0;
  if (p) W<int16_t>(p + sym::kOffSpriteAttackRound, static_cast<int16_t>(pos));
}

void NewAttackRound(int32_t id) {
  static const int ok = AllOk({sym::kRvaAttackRound}) ? 1 : 0;
  const uint64_t p = ok ? LookupSprite(id) : 0;
  if (p) W<uint16_t>(p + sym::kOffSpriteAttackRound, 0xFFFF);
}

void KeepAttackRound(int32_t id) {
  static const int ok = AllOk({sym::kRvaAttackFudge}) ? 1 : 0;
  const uint64_t p = ok ? LookupSprite(id) : 0;
  if (p) W<int32_t>(p + sym::kOffSpriteAttackFudge, 1);
}

bool SetSpriteSequence(int32_t id, int16_t seq) {
  const uint64_t p = PoseOk() ? LookupSprite(id) : 0;
  if (!p) return false;
  reinterpret_cast<void(__fastcall*)(uint64_t, int16_t)>(Va(sym::kRvaSetSequence))(p, seq);
  return true;
}

int GameCursorMode() {
  static const int ok = AllOk({sym::kRvaMopCursor}) ? 1 : 0;
  const uint64_t g = ok ? GameObject() : 0;
  return g ? R<uint8_t>(g + sym::kOffGameCursorMode) : -1;
}
bool SetCursorMode(int mode) {
  static const int ok = AllOk({sym::kRvaMopCursor}) ? 1 : 0;
  const uint64_t g = ok ? GameObject() : 0;
  if (!g) return false;
  W<uint8_t>(g + sym::kOffGameCursorMode, static_cast<uint8_t>(mode));
  return true;
}
namespace {
bool MultiOk() {
  static const int ok = AllOk({sym::kRvaMultiFire, sym::kRvaMultiFireSpell, sym::kRvaGameSetState, sym::kRvaMopCursor}) ? 1 : 0;
  return ok != 0;
}
bool IsMultiSpell(int n) { return n == 2207 || n == 2405 || n == 2410; }
}  // namespace
void AreaListCount(int32_t id, int* front, int* back) {
  *front = *back = -1;
  const uint64_t p = LookupSprite(id);
  const uint64_t area = p ? R<uint64_t>(p + sym::kOffSpriteArea) : 0;
  if (!PlausiblePtr(area)) return;
  auto count = [&](uint32_t off) {
    int n = 0, guard = 0;
    for (uint64_t node = R<uint64_t>(area + off); node && PlausiblePtr(node) && guard < 4096; node = R<uint64_t>(node), ++guard)
      if (R<int32_t>(node + 0x10) == id) ++n;
    return n;
  };
  *front = count(sym::kOffAreaFrontHead);
  *back = count(sym::kOffAreaBackHead);
}
void MultiFireRaw(int32_t caster, int* left, int* spell) {
  const uint64_t p = MultiOk() ? LookupSprite(caster) : 0;
  *left = p ? R<int32_t>(p + sym::kOffSpriteMultiLeft) : -1;
  *spell = p ? R<int32_t>(p + sym::kOffSpriteMultiSpell) : -1;
}
int MultiFireLeft(int32_t caster) {
  const uint64_t p = MultiOk() ? LookupSprite(caster) : 0;
  if (!p) return 0;  // gone (died at its turn end: S03 read sprite 0 + 0x5128 and turned the tick off)
  // the spell number is set by ReadySpell (a bar cast); a scripted cast leaves 0 (clicks then do nothing)
  const int spell = R<int32_t>(p + sym::kOffSpriteMultiSpell);
  if (!IsMultiSpell(spell) && !(spell == 0 && !MopUp())) return 0;
  const int n = R<int32_t>(p + sym::kOffSpriteMultiLeft);
  return n > 0 && n < 100 ? n : 0;
}
bool MultiFire(int32_t caster, int32_t target, int spell) {
  // A scripted cast leaves the readied spell number undefined for the engine's multi-fire state
  // (the all-spells suite read 0x302... there; the player's bar cast sets it in ReadySpell). The
  // caller's spell argument names the multi-fire spell; set it before MultiFireLeft's
  // known-spell check, else a scripted Force Missiles / Elemental Strike cannot aim its remaining
  // missiles (F-30: one missile measured instead of seven).
  const uint64_t cp = LookupSprite(caster);
  if (cp && IsMultiSpell(spell)) W<int32_t>(cp + sym::kOffSpriteMultiSpell, spell);  // as ReadySpell
  const uint64_t t = MultiFireLeft(caster) > 0 ? LookupSprite(target) : 0;
  if (!t) return false;
  using Fn = char(__fastcall*)(uint64_t, uint64_t, uint32_t);
  return reinterpret_cast<Fn>(Va(sym::kRvaMultiFire))(R<uint64_t>(sym::kVaPlanescape), t, static_cast<uint32_t>(caster)) != 0;
}
bool MultiFireDrop(int32_t caster) {
  const uint64_t p = MultiFireLeft(caster) > 0 ? LookupSprite(caster) : 0;
  if (!p) return false;
  W<int32_t>(p + sym::kOffSpriteMultiLeft, 0);
  const uint64_t g = GameObject();
  if (g && R<uint8_t>(g + sym::kOffGameCursorMode) == sym::kCursorModeTarget) {
    reinterpret_cast<void(__fastcall*)(uint64_t, int16_t, int32_t)>(Va(sym::kRvaGameSetState))(g, 0, 0);
    W<uint8_t>(g + sym::kOffGameCursorMode, 0);
  }
  return true;
}
namespace {
// CProjectile::DecodeProjectile, read from SpellPST's call to it: with multiplayer on that call goes through far_spells.cpp,
// which shows the missile on the other PCs. 0 when the call is neither the engine's nor ours.
uint64_t DecodeProjectileFn() {
  const sym::Symbol* s = Find(sym::kRvaDecodeSpellPST);
  if (!s || s->len < 5) return 0;
  const uint64_t site = sym::kImageBase + s->rva;
  if (R<uint8_t>(site) != 0xE8) return 0;
  int32_t rel = 0;
  std::memcpy(&rel, s->bytes + 1, 4);
  const int32_t now = R<int32_t>(site + 1);
  return now == rel || FarSpellsOn() ? site + 5 + static_cast<int64_t>(now) : 0;
}
}  // namespace
bool ThrowMissile(int32_t caster, int32_t target, int spell) {
  // The spells' projectile numbers (SPL header +0x26) and each class's "thrown by the cast" flag: the cast's own missile
  // adds the others to the count, a clicked one does not.
  const bool knife = spell == 2207;
  const uint16_t number = knife ? 221 : spell == 2405 ? 227 : spell == 2410 ? 281 : 0;
  const uint64_t who = number && MultiOk() ? LookupSprite(caster) : 0, at = who ? LookupSprite(target) : 0;
  const uint64_t area = at ? R<uint64_t>(at + sym::kOffSpriteArea) : 0, decode = DecodeProjectileFn();
  if (!decode || !PlausiblePtr(area) || R<uint64_t>(who + sym::kOffSpriteArea) != area) return false;
  const int32_t left = R<int32_t>(who + sym::kOffSpriteMultiLeft);
  if (left <= 0) return false;
  using DecodeFn = uint64_t(__fastcall*)(uint16_t, uint64_t, int16_t, uint64_t);
  using FireFn = void(__fastcall*)(uint64_t, uint64_t, int32_t, int32_t, uint64_t, int32_t, int16_t);
  const uint64_t p = reinterpret_cast<DecodeFn>(decode)(number, who, -1, 0);  // -1: the caster's own level
  if (!PlausiblePtr(p)) return false;
  W<int32_t>(p + (knife ? sym::kOffIceKnifeFirst : sym::kOffForceMissileFirst), 0);
  W<int32_t>(who + sym::kOffSpriteMultiLeft, left - 1);
  SetSpriteSequence(caster, sym::kSeqCast);
  // Both classes' Fire put in a height of their own.
  reinterpret_cast<FireFn>(R<uint64_t>(R<uint64_t>(p) + sym::kVtProjFire))(p, area, caster, target, R<uint64_t>(at + sym::kOffSpritePos), 0, 0);
  return true;
}
void MissilesClear(int32_t caster) {
  const uint64_t p = MultiOk() ? LookupSprite(caster) : 0;
  if (p) W<int32_t>(p + sym::kOffSpriteMultiLeft, 0);
}
bool MopClickTarget(int32_t caster, int32_t target) {
  static const int ok = AllOk({sym::kRvaMopTarget}) ? 1 : 0;
  const uint64_t p = ok ? LookupSprite(caster) : 0;
  if (!p) return false;
  W<int32_t>(p + sym::kOffSpriteMopTarget, target + 1);
  return true;
}

bool MopUp() {
  static const int ok = AllOk({sym::kRvaMopFlag}) ? 1 : 0;
  const uint64_t pst = ok ? R<uint64_t>(sym::kVaPlanescape) : 0;
  return PlausiblePtr(pst) && R<int32_t>(pst + sym::kOffPstMopUp) != 0;
}

namespace {
MopShotFn g_mop_shot = nullptr;
uint64_t g_mop_transfer = 0;
int64_t __fastcall HookMopTransfer(uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4) {
  if (g_mop_shot && !g_mop_shot(a1)) return 0;
  return reinterpret_cast<int64_t(__fastcall*)(uint64_t, uint64_t, uint64_t, uint64_t)>(g_mop_transfer)(a1, a2, a3, a4);
}
}  // namespace

bool InstallMopShotHook(MopShotFn fn) {
  if (g_mop_transfer) {
    g_mop_shot = fn;
    return true;
  }
  const sym::Symbol* s = Find(sym::kRvaMopShotCall);
  if (!s || !AllOk({sym::kRvaMopShotCall, sym::kRvaMopFlag, sym::kRvaMopCursor})) return false;
  const uint64_t orig = RedirectCall(*s, reinterpret_cast<void*>(&HookMopTransfer));
  if (orig != sym::kImageBase + sym::kRvaMopTransfer) {
    Log("combat: Missile of Patience hook FAILED (%llX)", static_cast<unsigned long long>(orig));
    return false;
  }
  g_mop_transfer = orig;
  g_mop_shot = fn;
  Log("combat: Missile of Patience shot hook installed at %llX", reinterpret_cast<unsigned long long>(Va(sym::kRvaMopShotCall)));
  return true;
}

bool SetSpriteDirection(int32_t id, int dir) {
  static const int ok = AllOk({sym::kRvaSetDirection}) ? 1 : 0;
  const uint64_t p = ok ? LookupSprite(id) : 0;
  if (!p || dir < 0 || dir > 15) return false;
  reinterpret_cast<void(__fastcall*)(uint64_t, int16_t)>(Va(sym::kRvaSetDirection))(p, static_cast<int16_t>(dir));
  return true;
}

int PoseLying(int32_t id, int back) {
  const uint64_t p = PoseOk() ? LookupSprite(id) : 0;
  const uint64_t a = PstAnim(p);
  if (!a) return 0;
  const int16_t cyc = R<int16_t>(a + sym::kOffAnimCycle);
  if (cyc < 10 || cyc > 12) {  // not the die cycle (a hit, a new order): lie down again
    using SetSeqFn = int64_t(__fastcall*)(uint64_t, int16_t);
    reinterpret_cast<SetSeqFn>(R<uint64_t>(R<uint64_t>(a) + sym::kVtblAnimSetSeq))(a, sym::kSeqDie);
  }
  const uint64_t cell = R<uint64_t>(a + sym::kOffAnimCell);
  if (!PlausiblePtr(cell)) return 0;
  using LenFn = int16_t(__fastcall*)(uint64_t, uint16_t);
  const int len = reinterpret_cast<LenFn>(Va(sym::kRvaSeqLength))(cell, R<uint16_t>(cell + sym::kOffCellSeq));
  if (len <= 0) return 0;
  const int f = std::max(0, len - 1 - std::max(0, back));
  reinterpret_cast<int64_t(__fastcall*)(uint64_t, uint16_t)>(Va(sym::kRvaFrameSet))(cell, static_cast<uint16_t>(f));
  return len;
}

int PoseSwing(int32_t id, int16_t seq, int frame, bool set) {
  const uint64_t p = PoseOk() ? LookupSprite(id) : 0;
  const uint64_t a = PstAnim(p);
  if (!a) return 0;
  if (set) {
    using SetSeqFn = int64_t(__fastcall*)(uint64_t, int16_t);
    reinterpret_cast<SetSeqFn>(R<uint64_t>(R<uint64_t>(a) + sym::kVtblAnimSetSeq))(a, seq);
  }
  const uint64_t cell = R<uint64_t>(a + sym::kOffAnimCell);
  if (!PlausiblePtr(cell)) return 0;
  using LenFn = int16_t(__fastcall*)(uint64_t, uint16_t);
  const int len = reinterpret_cast<LenFn>(Va(sym::kRvaSeqLength))(cell, R<uint16_t>(cell + sym::kOffCellSeq));
  if (len <= 0) return 0;
  const int f = std::min(len - 1, std::max(0, frame));
  reinterpret_cast<int64_t(__fastcall*)(uint64_t, uint16_t)>(Va(sym::kRvaFrameSet))(cell, static_cast<uint16_t>(f));
  return len;
}

int AnimLength(int32_t id, bool* dying) {
  const uint64_t a = PoseOk() ? PstAnim(LookupSprite(id)) : 0;
  const uint64_t cell = a ? R<uint64_t>(a + sym::kOffAnimCell) : 0;
  if (!PlausiblePtr(cell)) return 0;
  const int16_t cyc = R<int16_t>(a + sym::kOffAnimCycle);
  if (dying) *dying = cyc >= 10 && cyc <= 12;
  using LenFn = int16_t(__fastcall*)(uint64_t, uint16_t);
  return reinterpret_cast<LenFn>(Va(sym::kRvaSeqLength))(cell, R<uint16_t>(cell + sym::kOffCellSeq));
}

int SwapAnimFrame(int32_t id, int frame) {
  const uint64_t a = PoseOk() ? PstAnim(LookupSprite(id)) : 0;
  const uint64_t cell = a ? R<uint64_t>(a + sym::kOffAnimCell) : 0;
  if (!PlausiblePtr(cell) || frame < 0) return -1;
  const int was = R<int16_t>(cell + sym::kOffCellFrame);
  if (was != frame) reinterpret_cast<int64_t(__fastcall*)(uint64_t, uint16_t)>(Va(sym::kRvaFrameSet))(cell, static_cast<uint16_t>(frame));
  return was;
}

int AnimCycle(int32_t id) {
  const uint64_t a = PstAnim(LookupSprite(id));
  return a ? R<int16_t>(a + sym::kOffAnimCycle) : -1;
}

bool PlayArmorHitSound(int32_t id, uint32_t damage_type) {
  static const int ok = AllOk({sym::kRvaHitSound, sym::kRvaHitSoundPst}) ? 1 : 0;
  const uint64_t p = ok ? LookupSprite(id) : 0;
  const uint64_t pst = R<uint64_t>(sym::kVaPlanescape);
  if (!p || !PlausiblePtr(pst)) return false;
  reinterpret_cast<void(__fastcall*)(uint64_t, uint32_t, uint64_t)>(Va(sym::kRvaHitSound))(pst, damage_type, p);
  return true;
}

std::string AnimProbe(int32_t id) {
  const uint64_t p = LookupSprite(id);
  const uint64_t a = PstAnim(p);
  char b[96];
  if (!a) {
    std::snprintf(b, sizeof b, "-1 -1 -1 %d", p ? R<int16_t>(p + sym::kOffSpriteSequence) : -1);
    return b;
  }
  const uint64_t cell = R<uint64_t>(a + sym::kOffAnimCell);
  std::snprintf(b, sizeof b, "%d %d %d %d", R<int32_t>(a + sym::kOffAnimRunFlag), R<int16_t>(a + sym::kOffAnimCycle),
                PlausiblePtr(cell) ? R<int16_t>(cell + sym::kOffCellFrame) : -1, R<int16_t>(p + sym::kOffSpriteSequence));
  return b;
}
}  // namespace pstf::engine

namespace pstf::engine {
// --- floating text --------------------------------------------------------------------------------------
namespace {
using AddFloaterFn = int64_t(__fastcall*)(void* area, void* msg, int replace, int to_log);
using DamageApplyFn = int64_t(__fastcall*)(void* effect, void* sprite);
using DtorFn = void(__fastcall*)(void*);
using SizedDeleteFn = void(__fastcall*)(void*, size_t);
AddFloaterFn g_add_floater = nullptr;
DamageApplyFn g_damage_apply = nullptr;
FloaterFn g_floater_fn = nullptr;
DamageApplyFn g_heal_apply = nullptr;
HealFn g_heal_fn = nullptr;
bool g_heal_said = false;  // the heal being applied got the engine's own floater
DamageFn g_damage_fn = nullptr;
WeaponDamageFn g_weapon_damage = nullptr;
KillFn g_kill_fn = nullptr;
// The damage effect being applied (nested applies keep the outer one's after they return).
struct DamageCtx {
  int32_t target = -1;
  uint32_t bits = 0;
  uint32_t parent_type = 0;  // +0x90: 1 spell, 2 item
  char parent_res[9] = {};
  bool on = false;
  uint64_t sprite = 0;
  int hp0 = 0;
  bool dice = false;
};
DamageCtx g_damage;

int64_t __fastcall HookDamageApply(void* effect, void* sprite) {
  const DamageCtx prev = g_damage;
  const uint64_t sp = reinterpret_cast<uint64_t>(sprite);
  const bool watch = g_damage_fn && effect && sprite && PlausiblePtr(sp);
  const int hp0 = watch ? R<int16_t>(sp + sym::kOffSpriteHp) : 0;
  if (effect && sprite) {
    g_damage.on = true;
    g_damage.target = IdOf(sprite);
    const uint64_t e = reinterpret_cast<uint64_t>(effect);
    g_damage.bits = R<uint32_t>(e + sym::kOffEffParam2) >> 16;
    g_damage.parent_type = R<uint32_t>(e + sym::kOffEffParentType);
    for (int i = 0; i < 8; ++i) g_damage.parent_res[i] = R<char>(e + sym::kOffEffParentRes + i);
    g_damage.parent_res[8] = 0;
    g_damage.sprite = PlausiblePtr(sp) ? sp : 0;
    g_damage.hp0 = g_damage.sprite ? R<int16_t>(sp + sym::kOffSpriteHp) : 0;
    g_damage.dice = R<uint32_t>(e + sym::kOffEffDiceNum) || R<uint32_t>(e + sym::kOffEffDiceSize);
    if (const int n = R<int32_t>(e + sym::kOffEffParam1); g_weapon_damage && !g_damage.dice && g_damage.parent_type != 1 && n > 0 &&
                                                          !(R<uint32_t>(e + sym::kOffEffParam2) & 0xFFFF))
      if (const int to = g_weapon_damage(g_damage.target, R<int32_t>(e + sym::kOffEffSourceId), g_damage.bits, n); to != n && to > 0)
        W<int32_t>(e + sym::kOffEffParam1, to);
  }
  const int64_t r = g_damage_apply(effect, sprite);
  const DamageCtx cur = g_damage;
  g_damage = prev;
  if (watch) {
    const int hp1 = R<int16_t>(sp + sym::kOffSpriteHp);
    if (hp1 < hp0) g_damage_fn(cur.target, cur.bits, hp0 - hp1);
  }
  return r;
}

int64_t __fastcall HookHealApply(void* effect, void* sprite) {
  const uint64_t sp = reinterpret_cast<uint64_t>(sprite);
  if (!g_heal_fn || !sprite || !PlausiblePtr(sp)) return g_heal_apply(effect, sprite);
  const int hp0 = R<int16_t>(sp + sym::kOffSpriteHp);
  const bool outer = g_heal_said;
  g_heal_said = false;
  const int64_t r = g_heal_apply(effect, sprite);
  const int hp1 = R<int16_t>(sp + sym::kOffSpriteHp);
  const bool said = g_heal_said;
  g_heal_said = outer;
  if (hp1 > hp0 && !said) g_heal_fn(IdOf(sprite), hp1 - hp0);
  return r;
}

int64_t __fastcall HookAddFloater(void* area, void* msg, int replace, int to_log) {
  const uint64_t m = reinterpret_cast<uint64_t>(msg);
  g_heal_said = true;
  if (g_floater_fn && m && PlausiblePtr(m)) {
    FloaterInfo f;
    f.owner = R<int32_t>(m + sym::kOffFloatOwner);
    f.color = R<uint32_t>(m + sym::kOffFloatColor);
    f.type = R<uint32_t>(m + sym::kOffFloatType);
    f.to_log = to_log;
    const uint64_t t = R<uint64_t>(m + sym::kOffFloatText);
    if (t >= 0x10000 && t < 0x00007FFFFFFF0000ull) {  // CString data: a heap pointer, not 8-aligned
      const char* s = reinterpret_cast<const char*>(t);
      size_t n = 0;
      while (n < 256 && s[n]) ++n;
      f.text.assign(s, n);
    }
    f.in_damage = g_damage.on;
    f.in_hide = g_in_hide;
    f.damage_target = g_damage.target;
    f.damage_bits = g_damage.bits;
    f.damage_parent_type = g_damage.parent_type;
    f.damage_parent_res = g_damage.parent_res;
    f.caller_rva = static_cast<uint32_t>(reinterpret_cast<uint64_t>(PSTF_RETURN_ADDRESS()) - sym::kImageBase);
    if (!to_log && g_floater_fn(f)) {
      reinterpret_cast<DtorFn>(sym::kVaFloaterDtor)(msg);
      reinterpret_cast<SizedDeleteFn>(sym::kVaSizedDelete)(msg, 0x80);
      return 0;
    }
  }
  return g_add_floater(area, msg, replace, to_log);
}
using StartDeathFn = void(__fastcall*)(void* screen);
StartDeathFn g_start_death = nullptr;
DeathFn g_death_fn = nullptr;

void __fastcall HookStartDeath(void* screen) {
  g_start_death(screen);
  if (g_death_fn) g_death_fn();
}
}  // namespace

bool InstallDeathHook(DeathFn fn) {
  if (g_start_death) {
    g_death_fn = fn;
    return true;
  }
  if (!AllOk({sym::kRvaStartDeath})) {
    Log("combat: CScreenWorld::StartDeath differs; a fight goes on over the protagonist's death");
    return false;
  }
  const uint64_t t = InlineHook(*Find(sym::kRvaStartDeath), 5, reinterpret_cast<void*>(&HookStartDeath));
  if (!t) return false;
  g_start_death = reinterpret_cast<StartDeathFn>(t);
  g_death_fn = fn;
  Log("combat: death hook installed (CScreenWorld::StartDeath)");
  return true;
}

namespace {
bool EnsureDamageHook() {
  if (g_damage_apply) return true;
  if (!AllOk({sym::kRvaDamageApply})) return false;
  const uint64_t d = InlineHook(*Find(sym::kRvaDamageApply), 5, reinterpret_cast<void*>(&HookDamageApply));
  if (!d) return false;
  g_damage_apply = reinterpret_cast<DamageApplyFn>(d);
  return true;
}
}  // namespace

bool WatchDamage() { return EnsureDamageHook(); }
bool SetWeaponDamageFilter(WeaponDamageFn fn) {
  if (!EnsureDamageHook()) return false;
  g_weapon_damage = fn;
  return true;
}

bool CurrentDamage(int32_t target, DamageNow* out) {
  if (!g_damage.on || !g_damage.sprite || g_damage.target != target) return false;
  out->amount = g_damage.hp0 - R<int16_t>(g_damage.sprite + sym::kOffSpriteHp);
  out->spell = g_damage.dice || g_damage.parent_type == 1;
  return true;
}

void NoteEffectAdding(uint64_t sprite, uint64_t effect) {
  if (!g_damage.on || !g_damage.sprite || g_damage.sprite != sprite || !PlausiblePtr(effect) || R<int32_t>(effect + sym::kOffEffOpcode) != 13) return;
  if (g_kill_fn) g_kill_fn(g_damage.target, g_damage.bits, R<int16_t>(sprite + sym::kOffSpriteHp));
}

bool InstallKillListener(KillFn fn) {
  if (!EnsureDamageHook() || !EnsureAddEffectHook()) {
    Log("combat: killing blows are not told (CGameEffectDamage::ApplyEffect or CGameSprite::AddEffect differs)");
    return false;
  }
  g_kill_fn = fn;
  return true;
}

bool InstallDamageListener(DamageFn fn) {
  if (!EnsureDamageHook()) {
    Log("combat: CGameEffectDamage::ApplyEffect differs; no damage listener");
    return false;
  }
  g_damage_fn = fn;
  Log("combat: damage listener installed (CGameEffectDamage::ApplyEffect)");
  return true;
}

bool InstallHealListener(HealFn fn) {
  if (!g_heal_apply) {
    const uint64_t t = AllOk({sym::kRvaHealApply}) ? InlineHook(*Find(sym::kRvaHealApply), 5, reinterpret_cast<void*>(&HookHealApply)) : 0;
    if (!t) {
      Log("combat: CGameEffectHeal::ApplyEffect differs; healing shows over the party only");
      return false;
    }
    g_heal_apply = reinterpret_cast<DamageApplyFn>(t);
    Log("combat: heal listener installed (CGameEffectHeal::ApplyEffect)");
  }
  g_heal_fn = fn;
  return true;
}

bool InstallFloaterHook(FloaterFn fn) {
  if (g_add_floater) {
    g_floater_fn = fn;
    return true;
  }
  if (!AllOk({sym::kRvaAddFloater, sym::kRvaFloaterDtorCall, sym::kRvaFloaterDeleteCall, sym::kRvaDamageApply})) {
    Log("combat: floating text functions differ; the engine's rising text stays");
    return false;
  }
  if (!EnsureDamageHook()) return false;
  const uint64_t a = InlineHook(*Find(sym::kRvaAddFloater), 8, reinterpret_cast<void*>(&HookAddFloater));
  if (!a) return false;
  g_add_floater = reinterpret_cast<AddFloaterFn>(a);
  g_floater_fn = fn;
  Log("combat: floating text hook installed (AddToFloaterList, CGameEffectDamage::ApplyEffect)");
  return true;
}
}  // namespace pstf::engine
