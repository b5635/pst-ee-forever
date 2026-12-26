// SPDX-License-Identifier: GPL-2.0-or-later
// One row of the symbol manifest (symbols.h for Torment.exe, symbols_linux.h for the Linux Torment).
#pragma once
#include <cstddef>
#include <cstdint>

namespace pstf::sym {

struct Symbol {
  const char* name;
  uint32_t rva;
  const uint8_t* bytes;  // expected bytes at rva
  size_t len;
  const char* evidence;  // where it was found, in both binaries
  bool call_only = false;  // we only call it (PSTF_FN): another mod's hook in its first bytes is fine, the call runs it
  // Linux: how many of the first bytes a hook may move (whole instructions, none tied to its place), measured from the
  // binary by tools/linux_symbols.py; 0 = it must not be hooked. Windows: each hook states its own length.
  size_t hook_len = 0;
  // Linux: a pointer the loader fills in (a vtable slot): it must point at this offset of the game; 0 = compare `bytes`.
  uint32_t points_to = 0;
};

}  // namespace pstf::sym
