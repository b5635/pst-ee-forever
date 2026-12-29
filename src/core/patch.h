// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <initializer_list>
#include <utility>
#include <vector>

#include "engine/symbols.h"
#include "platform/abi.h"

namespace pstf {

inline uint8_t* Va(uint32_t rva) { return reinterpret_cast<uint8_t*>(sym::kImageBase + rva); }

// True if the in-memory bytes at the symbol match the manifest (logs a mismatch). With a manifest
// rewrite set, bytes our own table patches changed (the 8-member party layout) also match.
bool CheckSymbol(const sym::Symbol& s);
// The same for the manifest entries at these rvas; an rva the manifest does not list counts as a mismatch.
bool CheckAll(std::initializer_list<uint32_t> rvas);

// Turns manifest bytes at [rva, rva+n) into what they are after our own table patches (in place).
using ManifestRewrite = void (*)(uint32_t rva, uint8_t* bytes, size_t n);
void SetManifestRewrite(ManifestRewrite fn);

// Redirects the 5-byte `call rel32` at `site_rva` to `detour` through a near trampoline.
// Verifies the manifest bytes first. Returns the original call target, or 0 on failure.
uint64_t RedirectCall(const sym::Symbol& site, void* detour);

// The same for a 5-byte `jmp rel32` (a tail jump such as CBaldurEngine::RenderUI): the jump goes to `detour`,
// which returns to the original caller. Returns the original jump target, or 0 on failure.
uint64_t RedirectJump(const sym::Symbol& site, void* detour);

// Replaces the 8-byte pointer at `slot` (e.g. a vtable entry) after checking the manifest bytes.
// Returns the old pointer, or 0 on failure.
uint64_t ReplacePointer(const sym::Symbol& slot, void* repl);

// Every write into the exe image so far: (rva, length), in order (a site written twice shows twice).
const std::vector<std::pair<uint32_t, uint32_t>>& ImageWrites();

// Executable memory within +-2 GB of the exe (rel32 reach), for code stubs. nullptr when full.
uint8_t* AllocCode(size_t n);

// Raw write of `n` bytes at an rva (code or rdata), no manifest check: for generated tables that
// carry their own expected bytes (engine/party_sites.h), checked by the caller first.
bool WriteBytesAt(uint32_t rva, const uint8_t* bytes, size_t n);

// Puts a function's address where the game keeps the one of a function it imports (plat::Import).
bool WriteImport(uint64_t slot, const void* function);

// Writes `n` bytes at the symbol's address after checking its manifest bytes (n <= s.len).
bool PatchCode(const sym::Symbol& s, const uint8_t* bytes, size_t n);
// The symbol's first n bytes as the engine has them, over a PatchCode of ours (a setting switched off while the game runs).
bool RestoreCode(const sym::Symbol& s, size_t n);

// Hooks a function's prologue: the first `copy_len` bytes of the manifest entry (whole
// instructions, no RIP-relative operands) move to a trampoline that jumps back; the prologue
// becomes `jmp rel32` to a near stub that jumps to `detour`. Returns the trampoline (call it to run
// the original), or 0 on failure.
uint64_t InlineHook(const sym::Symbol& prologue, size_t copy_len, void* detour);

}  // namespace pstf
