// SPDX-License-Identifier: GPL-2.0-or-later
#include "linux/fake_game.h"

#include <sys/mman.h>

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>

#include "core/log.h"
#include "core/patch.h"
#include "core/patch_math.h"
#include "platform/game_base.h"

namespace pstf::plat {
// Instead of game_base_linux.cpp. Called while the manifest's addresses are set up, before main().
uint64_t GameBase() {
  static const uint64_t base = [] {
    constexpr size_t kImage = 0x3B60000;  // the real image: 0xE116F0 + 0x2D48BC0, rounded up
    void* p = mmap(nullptr, kImage, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (p == MAP_FAILED) std::abort();
    return reinterpret_cast<uint64_t>(p);
  }();
  return base;
}
}  // namespace pstf::plat

namespace fake {
using namespace pstf;

void Fill() {
  for (const auto& s : sym::kAll) std::memcpy(Va(s.rva), s.bytes, s.len);
}

void Jump(uint32_t rva, const void* target) { WriteAbsJmp(Va(rva), reinterpret_cast<uint64_t>(target)); }

const void* CallSite(uint32_t rva) {
  static const uint8_t before[] = {0x48, 0x83, 0xEC, 0x08};       // sub rsp, 8: the stack as inside a function
  static const uint8_t after[] = {0x48, 0x83, 0xC4, 0x08, 0xC3};  // add rsp, 8; ret
  std::memcpy(Va(rva) - sizeof before, before, sizeof before);
  std::memcpy(Va(rva) + 5, after, sizeof after);
  return Va(rva) - sizeof before;
}

std::string LogText() {
  std::ifstream f(std::string(DataDir()) + "/logs/pst_forever.log", std::ios::binary);
  return {std::istreambuf_iterator<char>(f), {}};
}

}  // namespace fake
