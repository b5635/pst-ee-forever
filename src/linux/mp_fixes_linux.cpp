// SPDX-License-Identifier: GPL-2.0-or-later
// The multiplayer engine fixes of modules/mp/mp_patches.h for the Linux game. There they are bytes for Torment.exe; the
// Linux functions hold the same logic in other registers, so here each one is a hook written in C++.
#include "linux/mp_fixes_linux.h"

#include <cstring>

#include "core/log.h"
#include "core/patch.h"
#include "engine/symbols.h"

namespace pstf::mp {
namespace {

bool Null(const char* p) { return reinterpret_cast<uint64_t>(p) < 0x10000; }

// 1) CResRef::operator==(char const*) with no text: equal to an empty name only.
using CompareFn = int64_t (*)(const char*, const char*);
CompareFn g_compare = nullptr;
int64_t Compare(const char* a, const char* b) {
  if (Null(a) || Null(b)) return (Null(a) || !*a) && (Null(b) || !*b);
  return g_compare(a, b);
}

// 4) CResRef::CResRef(char const*) with no text: an empty name.
using CopyFn = void* (*)(uint64_t*, const char*);
CopyFn g_copy = nullptr;
void* Copy(uint64_t* self, const char* text) {
  if (!Null(text)) return g_copy(self, text);
  *self = 0;
  return self;
}

// 3) A Planescape animation made without colours gets the default ones with the creature's colour bytes.
struct Colours {  // AnimColorData (Copy, lin 691D00): 0x29 bytes are read
  int32_t a = 0x20, b = 0x20;
  uint8_t rest[0x1A] = {};
  uint8_t ranges[7] = {};
  uint8_t end[7] = {};
};
static_assert(sizeof(Colours) == 0x30);
using MakeFn = void* (*)(void*, uint16_t, const uint8_t*, uint16_t, const void*, bool);
MakeFn g_make = nullptr;
void* Make(void* self, uint16_t id, const uint8_t* ranges, uint16_t facing, const void* colours, bool flag) {
  if (colours) return g_make(self, id, ranges, facing, colours, flag);
  Colours c;
  if (ranges) std::memcpy(c.ranges, ranges, sizeof c.ranges);
  return g_make(self, id, ranges, facing, &c, flag);
}

// 5) DisplayStringHeadNoLog (action 388) aimed at a party slot shows at once instead of joining the creature's queue.
using EvalFn = void (*)(void*, void*, int);  // the console, CString* (a copy the caller made), slot
EvalFn g_eval = nullptr;
int g_slot = -1;
void Eval(void* console, void* text, int slot) {
  g_slot = slot;
  g_eval(console, text, slot);
  g_slot = -1;
}
void InsertOrShow(uint8_t* creature, const uint8_t* action) {
  if (g_slot != -1 && *reinterpret_cast<const uint16_t*>(action) == 388) {
    auto& id = *reinterpret_cast<int32_t*>(creature + 0x3F0);
    auto& number = *reinterpret_cast<int32_t*>(creature + 0x440);
    const int32_t old_id = id, old_number = number;
    id = *reinterpret_cast<const int32_t*>(action);
    number = *reinterpret_cast<const int32_t*>(action + 0x50);
    reinterpret_cast<int64_t (*)(void*, void*)>(Va(sym::kRvaAiDisplayString))(creature, creature);
    id = old_id, number = old_number;
    return;
  }
  const auto vt = *reinterpret_cast<const uint64_t* const*>(creature);
  reinterpret_cast<void (*)(void*, const void*)>(vt[0x118 / 8])(creature, action);
}

const sym::Symbol* Find(uint32_t rva) {
  for (const auto& s : sym::kAll)
    if (s.rva == rva) return &s;
  return nullptr;
}

template <class Fn>
bool Hook(uint32_t rva, Fn* original, void* detour) {
  const sym::Symbol* s = Find(rva);
  *original = s ? reinterpret_cast<Fn>(InlineHook(*s, s->hook_len, detour)) : nullptr;
  return *original != nullptr;
}

bool BarksAtOnce() {
  const sym::Symbol* site = Find(sym::kRvaMpBarkQueue);
  if (!site || !CheckSymbol(*site) || !Hook(sym::kRvaConsoleEval, &g_eval, reinterpret_cast<void*>(&Eval))) return false;
  // mov rax, InsertOrShow; jmp to the loop's own "call rax" (rdi = the creature, rsi = the action), 27C570.
  uint8_t code[19];
  std::memset(code, 0x90, sizeof code);
  const auto fn = reinterpret_cast<uint64_t>(&InsertOrShow);
  code[0] = 0x48, code[1] = 0xB8;
  std::memcpy(code + 2, &fn, 8);
  code[10] = 0xE9;
  const int32_t to_call = 0x27C570 - (static_cast<int32_t>(sym::kRvaMpBarkQueue) + 15);
  std::memcpy(code + 11, &to_call, 4);
  return PatchCode(*site, code, sizeof code);
}

}  // namespace

int InstallEngineFixes() {
  int ok = 0;
  auto done = [&](bool in, const char* what) {
    Log("mp: %s %s", what, in ? "installed" : "not installed (the bytes differ)");
    ok += in ? 1 : 0;
  };
  done(Hook(sym::kRvaMpResrefCompare, &g_compare, reinterpret_cast<void*>(&Compare)), "resref compare (NULL-safe)");
  done(Hook(sym::kRvaMpResrefCopy, &g_copy, reinterpret_cast<void*>(&Copy)), "resref copy (NULL-safe)");
  if (const sym::Symbol* s = Find(sym::kRvaMpAnimColorsSite))
    g_make = reinterpret_cast<MakeFn>(RedirectCall(*s, reinterpret_cast<void*>(&Make)));
  done(g_make != nullptr, "animation colours on rebuild");
  done(BarksAtOnce(), "chat barks at once");
  return ok;
}

}  // namespace pstf::mp
