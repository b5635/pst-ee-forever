// SPDX-License-Identifier: GPL-2.0-or-later
// L0 tests for settings that change while the game runs (src/core/live_options.*).
#include <string>

#include "core/live_options.h"
#include "mini_test.h"

namespace {
std::string g_id;
int g_value = -1;
bool g_fail = false;
void Set(std::string_view id, int v) {
  g_id = id, g_value = v;
  if (g_fail) pstf::LiveFailed();
}
void Other(std::string_view, int v) { g_value = 100 + v; }
}  // namespace

TEST_CASE("live options: a setter gets the id and the value; no setter = the next start") {
  CHECK(!pstf::IsLive("test.a"));
  CHECK(!pstf::ApplyLive("test.a", 1));
  pstf::RegisterLive("test.a", &Set);
  CHECK(pstf::IsLive("test.a"));
  CHECK(pstf::ApplyLive("test.a", 7));
  CHECK(g_id == "test.a");
  CHECK(g_value == 7);
}

TEST_CASE("live options: a hook that did not go in leaves the value for the next start, the next try counts anew") {
  pstf::RegisterLive("test.b", &Set);
  g_fail = true;
  CHECK(!pstf::ApplyLive("test.b", 1));
  g_fail = false;
  CHECK(pstf::ApplyLive("test.b", 1));
  pstf::LiveFailed();  // outside a setter: not held against the next one
  CHECK(pstf::ApplyLive("test.b", 0));
}

TEST_CASE("live options: the later setter of an id wins") {
  pstf::RegisterLive("test.c", &Set);
  pstf::RegisterLive("test.c", &Other);
  CHECK(pstf::ApplyLive("test.c", 1));
  CHECK(g_value == 101);
}
