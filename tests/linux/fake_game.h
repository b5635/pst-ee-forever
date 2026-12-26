// SPDX-License-Identifier: GPL-2.0-or-later
// A stand-in for the Linux game, so its library can be tested on a machine without it (CI): a block of memory as large
// as the game's image with the manifest's bytes at the manifest's addresses. The mod installs its hooks into it as it
// would into the real one; then the engine functions behind those bytes are replaced with the test's own.
#pragma once
#include <cstdint>
#include <string>

namespace fake {

void Fill();                                  // every manifest entry's bytes, all else zero
void Jump(uint32_t rva, const void* target);  // the engine function at rva becomes `target`
template <class R, class... A>
void Replace(uint32_t rva, R (*fn)(A...)) {
  Jump(rva, reinterpret_cast<const void*>(fn));
}
// The 5-byte call at rva as a function of its own: runs that one instruction as the engine would.
const void* CallSite(uint32_t rva);
template <class F>
F Site(uint32_t rva) {
  return reinterpret_cast<F>(const_cast<void*>(CallSite(rva)));
}
template <class T>
void Put(uint64_t at, T v) {
  *reinterpret_cast<T*>(at) = v;
}
std::string LogText();  // pst_forever.log so far

}  // namespace fake
