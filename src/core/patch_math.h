// SPDX-License-Identifier: GPL-2.0-or-later
// Pure helpers for code patching (no Windows calls; unit-tested).
#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>

namespace pstf {

// Target of an E8/E9 rel32 instruction at `site` whose 5 bytes are `insn`.
std::optional<uint64_t> Rel32Target(uint64_t site, const uint8_t insn[5]);

// rel32 for a 5-byte call/jmp at `site` reaching `target`; nullopt if out of range.
std::optional<int32_t> Rel32For(uint64_t site, uint64_t target);

// 14-byte absolute jump: FF 25 00000000 <imm64>.
constexpr size_t kAbsJmpLen = 14;
void WriteAbsJmp(uint8_t out[kAbsJmpLen], uint64_t target);

bool BytesEqual(const uint8_t* a, const uint8_t* b, size_t n);

// Another mod's hook in a function's first bytes: `code` matches `want` up to some byte and has a jump written there
// (E9 rel32, FF 25 [rip+disp32], or 48 B8 imm64 FF E0). Returns that jump's offset in [0, n) with its target in
// *target (for FF 25: the address of the pointer it jumps through), or -1. `code` must be readable for n + 12 bytes.
int ForeignJump(uint64_t va, const uint8_t* code, const uint8_t* want, size_t n, uint64_t* target);

}  // namespace pstf
