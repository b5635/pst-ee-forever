// SPDX-License-Identifier: GPL-2.0-or-later
// core/patch.cpp on Linux: hooks in a piece of code of our own inside the fake game's image.
#include <cstring>

#include "core/patch.h"
#include "linux/fake_game.h"
#include "mini_test.h"

using namespace pstf;

namespace {
constexpr uint32_t kCode = 0x1000;  // no manifest entry lives here
int Twice(int v) { return 2 * v; }
int (*g_orig)(int) = nullptr;
int Detour(int v) { return g_orig(v) + 1000; }

sym::Symbol Sym(uint32_t rva, const uint8_t* bytes, size_t n, size_t hook = 0) { return {"test", rva, bytes, n, "test", false, hook}; }
}  // namespace

TEST_CASE("linux: a redirected call goes to us and back") {
  fake::Jump(kCode + 0x100, reinterpret_cast<const void*>(&Twice));
  uint8_t call[5] = {0xE8};
  const int32_t rel = 0x100 - 0x40 - 5;
  std::memcpy(call + 1, &rel, 4);
  std::memcpy(Va(kCode + 0x40), call, 5);
  const auto run = fake::Site<int (*)(int)>(kCode + 0x40);
  CHECK(run(21) == 42);
  const size_t writes = ImageWrites().size();
  const uint64_t to = RedirectCall(Sym(kCode + 0x40, call, 5), reinterpret_cast<void*>(&Detour));
  CHECK(to == sym::kImageBase + kCode + 0x100);
  g_orig = reinterpret_cast<int (*)(int)>(to);
  CHECK(run(21) == 1042);
  CHECK(ImageWrites().size() == writes + 1 && ImageWrites().back().first == kCode + 0x40 && ImageWrites().back().second == 5);
}

TEST_CASE("linux: an inline hook runs the original through its trampoline") {
  // endbr64; push rbx; sub rsp,10h | lea eax,[rdi+rdi*2]; add rsp,10h; pop rbx; ret
  static const uint8_t code[] = {0xF3, 0x0F, 0x1E, 0xFA, 0x53, 0x48, 0x83, 0xEC, 0x10,
                                 0x8D, 0x04, 0x7F, 0x48, 0x83, 0xC4, 0x10, 0x5B, 0xC3};
  std::memcpy(Va(kCode + 0x200), code, sizeof code);
  const auto run = reinterpret_cast<int (*)(int)>(Va(kCode + 0x200));
  CHECK(run(5) == 15);
  CHECK(InlineHook(Sym(kCode + 0x200, code, sizeof code), 9, reinterpret_cast<void*>(&Detour)) == 0);  // no measured length: refused
  const uint64_t tramp = InlineHook(Sym(kCode + 0x200, code, sizeof code, 9), 5, reinterpret_cast<void*>(&Detour));
  CHECK(tramp != 0);
  if (!tramp) return;
  g_orig = reinterpret_cast<int (*)(int)>(tramp);
  CHECK(run(5) == 1015);
  CHECK(InlineHook(Sym(kCode + 0x200, code, sizeof code, 9), 9, reinterpret_cast<void*>(&Detour)) == 0);  // bytes are ours now
}

TEST_CASE("linux: other bytes than the manifest's: nothing is written") {
  static const uint8_t want[5] = {0xE8, 1, 2, 3, 4};
  const uint8_t there[5] = {0xE8, 1, 2, 3, 5};
  std::memcpy(Va(kCode + 0x300), there, 5);
  CHECK(!CheckSymbol(Sym(kCode + 0x300, want, 5)));
  CHECK(RedirectCall(Sym(kCode + 0x300, want, 5), reinterpret_cast<void*>(&Detour)) == 0);
  CHECK(!PatchCode(Sym(kCode + 0x300, want, 5), want, 5));
  CHECK(std::memcmp(Va(kCode + 0x300), there, 5) == 0);
}

TEST_CASE("linux: a pointer slot") {
  const uint64_t old = 0x1122334455667788ull;
  uint8_t bytes[8];
  std::memcpy(bytes, &old, 8);
  std::memcpy(Va(kCode + 0x400), bytes, 8);
  CHECK(ReplacePointer(Sym(kCode + 0x400, bytes, 8), reinterpret_cast<void*>(&Twice)) == old);
  uint64_t now = 0;
  std::memcpy(&now, Va(kCode + 0x400), 8);
  CHECK(now == reinterpret_cast<uint64_t>(&Twice));
}
