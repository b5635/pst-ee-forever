// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/patch.h"

#include <algorithm>
#include <cstring>
#include <utility>
#include <vector>

#include "core/log.h"
#include "core/patch_math.h"
#include "platform/platform.h"

namespace pstf {
namespace {

// One page of trampolines within +-2 GB of the exe (rel32 reach).
uint8_t* g_tramp_page = nullptr;
size_t g_tramp_used = 0;

uint8_t* AllocTrampoline(size_t n = 16) {
  n = (n + 15) & ~static_cast<size_t>(15);
  if (!g_tramp_page) {
    g_tramp_page = plat::AllocExecNear(sym::kImageBase, 0x1000);
    if (!g_tramp_page) return nullptr;
  }
  if (g_tramp_used + n > 0x1000) return nullptr;
  uint8_t* t = g_tramp_page + g_tramp_used;
  g_tramp_used += n;
  return t;
}

// Every write into the exe image (rva, length): PSTF_Patches lists them (coverage plan G21: with every feature off
// only the dev hooks may be there).
std::vector<std::pair<uint32_t, uint32_t>> g_writes;

bool WriteCode(void* dst, const void* src, size_t n) {
  const uint64_t a = reinterpret_cast<uint64_t>(dst);
  if (a >= sym::kImageBase && a < sym::kImageBase + 0x10000000ull)
    g_writes.emplace_back(static_cast<uint32_t>(a - sym::kImageBase), static_cast<uint32_t>(n));
  return plat::WriteProtected(dst, src, n);
}

}  // namespace

uint8_t* AllocCode(size_t n) { return AllocTrampoline(n); }

const std::vector<std::pair<uint32_t, uint32_t>>& ImageWrites() { return g_writes; }

bool WriteBytesAt(uint32_t rva, const uint8_t* bytes, size_t n) { return WriteCode(Va(rva), bytes, n); }

bool WriteImport(uint64_t slot, const void* function) { return WriteCode(reinterpret_cast<void*>(slot), &function, sizeof function); }

bool PatchCode(const sym::Symbol& s, const uint8_t* bytes, size_t n) {
  if (n > s.len || !CheckSymbol(s)) return false;
  return WriteCode(Va(s.rva), bytes, n);
}

bool RestoreCode(const sym::Symbol& s, size_t n) { return n <= s.len && WriteCode(Va(s.rva), s.bytes, n); }

uint64_t InlineHook(const sym::Symbol& prologue, size_t copy_len, void* detour) {
#ifdef PSTF_LINUX_GAME
  copy_len = prologue.hook_len;  // the caller's length counts Torment.exe's instructions
  if (!copy_len) Log("patch: %s: its first instructions cannot be moved, no hook", prologue.name);
#endif
  if (copy_len < 5 || copy_len > prologue.len || !CheckSymbol(prologue)) return 0;
  uint8_t* p = Va(prologue.rva);
  uint8_t* tramp = AllocTrampoline(copy_len + kAbsJmpLen);
  uint8_t* stub = AllocTrampoline(kAbsJmpLen);
  if (!tramp || !stub) {
    Log("patch: %s: no room for an inline hook", prologue.name);
    return 0;
  }
  std::memcpy(tramp, p, copy_len);
  WriteAbsJmp(tramp + copy_len, reinterpret_cast<uint64_t>(p + copy_len));
  WriteAbsJmp(stub, reinterpret_cast<uint64_t>(detour));
  const auto rel = Rel32For(reinterpret_cast<uint64_t>(p), reinterpret_cast<uint64_t>(stub));
  if (!rel) return 0;
  uint8_t insn[32];
  std::memset(insn, 0x90, sizeof insn);
  insn[0] = 0xE9;
  std::memcpy(insn + 1, &*rel, 4);
  if (!WriteCode(p, insn, copy_len)) return 0;
  return reinterpret_cast<uint64_t>(tramp);
}

namespace {
ManifestRewrite g_rewrite = nullptr;
}

void SetManifestRewrite(ManifestRewrite fn) { g_rewrite = fn; }

bool CheckSymbol(const sym::Symbol& s) {
  if (!s.len) return true;  // proves something on Windows only (kind `ev` in tools/linux_symbols.tsv): nothing to compare
  if (s.points_to) {
    uint64_t to = 0;
    std::memcpy(&to, Va(s.rva), 8);
    if (to == sym::kImageBase + s.points_to) return true;
    Log("manifest: %s points at %llX, not at the engine's own function (%s)", s.name, static_cast<unsigned long long>(to),
        s.evidence);
    return false;
  }
  if (BytesEqual(Va(s.rva), s.bytes, s.len)) return true;
  uint8_t want[128];
  if (g_rewrite && s.len <= sizeof want) {
    std::memcpy(want, s.bytes, s.len);
    g_rewrite(s.rva, want, s.len);
    if (BytesEqual(Va(s.rva), want, s.len)) return true;
  }
  uint64_t to = 0;
  const int at = s.call_only ? ForeignJump(sym::kImageBase + s.rva, Va(s.rva), s.bytes, s.len, &to) : -1;
  if (at >= 0) {
    static std::vector<uint32_t> told;
    if (std::find(told.begin(), told.end(), s.rva) == told.end()) {
      told.push_back(s.rva);
      if (Va(s.rva)[at] == 0xFF) std::memcpy(&to, reinterpret_cast<const void*>(to), 8);  // through a pointer
      uint64_t mod = 0;
      const std::string name = plat::ModuleAt(to, &mod);
      Log("manifest: %s has a jump at +%d to %s+%llX (another mod's hook); calling through it", s.name, at,
          name.empty() ? "allocated code" : name.c_str(), static_cast<unsigned long long>(to - mod));
    }
    return true;
  }
  Log("manifest: %s at %llX: bytes differ from the manifest (%s)", s.name,
      static_cast<unsigned long long>(sym::kImageBase + s.rva), s.evidence);
  return false;
}

bool CheckAll(std::initializer_list<uint32_t> rvas) {
  for (uint32_t rva : rvas) {
    bool listed = false;
    for (const auto& s : sym::kAll) {
      if (s.rva != rva) continue;
      listed = true;
      if (!CheckSymbol(s)) return false;
    }
    if (!listed) {
      Log("manifest: nothing listed at %X", rva);
      return false;
    }
  }
  return true;
}

namespace {
uint64_t RedirectRel32(const sym::Symbol& site, void* detour, uint8_t opcode) {
  if (site.len != 5 || site.bytes[0] != opcode || !CheckSymbol(site)) return 0;
  uint8_t* p = Va(site.rva);
  const uint64_t va = reinterpret_cast<uint64_t>(p);
  auto original = Rel32Target(va, p);
  uint8_t* tramp = AllocTrampoline();
  if (!original || !tramp) {
    Log("patch: %s: no trampoline", site.name);
    return 0;
  }
  WriteAbsJmp(tramp, reinterpret_cast<uint64_t>(detour));
  auto rel = Rel32For(va, reinterpret_cast<uint64_t>(tramp));
  if (!rel) return 0;
  uint8_t insn[5] = {opcode};
  std::memcpy(insn + 1, &*rel, 4);
  if (!WriteCode(p, insn, 5)) return 0;
  return *original;
}
}  // namespace

uint64_t RedirectCall(const sym::Symbol& site, void* detour) { return RedirectRel32(site, detour, 0xE8); }
uint64_t RedirectJump(const sym::Symbol& site, void* detour) { return RedirectRel32(site, detour, 0xE9); }

uint64_t ReplacePointer(const sym::Symbol& slot, void* repl) {
  if (slot.len != 8 || !CheckSymbol(slot)) return 0;
  uint64_t old = 0;
  std::memcpy(&old, Va(slot.rva), 8);
  const uint64_t v = reinterpret_cast<uint64_t>(repl);
  if (!WriteCode(Va(slot.rva), &v, 8)) return 0;
  return old;
}

}  // namespace pstf
