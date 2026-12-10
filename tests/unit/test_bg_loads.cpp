// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/bg_loads.h"
#include "mini_test.h"

using pstf::BackgroundLoads;

TEST_CASE("bg loads: creature code of a PST animation BAM") {
  CHECK(pstf::CreatureCode("DC2SHLMB") == "HLMB");
  CHECK(pstf::CreatureCode("cstdcolb") == "COLB");
  CHECK(pstf::CreatureCode("FRBLYLLO") == "YLLO");  // any 8-letter name has one: only names that exist are asked for
  CHECK(pstf::CreatureCode("SPWI107").empty());
}

TEST_CASE("bg loads: a job runs once per key and is taken once") {
  BackgroundLoads b;
  int runs = 0;
  auto job = [&runs](std::vector<uint8_t>* out, uint64_t* aux) {
    ++runs;
    out->assign(10, 7);
    *aux = 1234;
    return true;
  };
  b.Ask("a", job);
  b.Ask("a", job);
  b.Settle();
  CHECK(runs == 1);
  b.Ask("a", job);  // ready, not taken: still not run again
  b.Settle();
  CHECK(runs == 1);
  std::vector<uint8_t> got;
  uint64_t aux = 0;
  CHECK(b.Take("a", &got, &aux));
  CHECK(got.size() == 10 && got[9] == 7 && aux == 1234);
  CHECK(!b.Take("a", &got));
  CHECK(b.ready_bytes() == 0);
}

TEST_CASE("bg loads: a failed job leaves nothing, the oldest results go for room") {
  BackgroundLoads b(25);
  b.Ask("bad", [](std::vector<uint8_t>*, uint64_t*) { return false; });
  for (const char* k : {"x", "y", "z"}) b.Ask(k, [](std::vector<uint8_t>* o, uint64_t*) { o->assign(10, 1); return true; });
  b.Settle();
  std::vector<uint8_t> got;
  CHECK(!b.Take("bad", &got));
  CHECK(b.failed() == 1 && b.done() == 3);
  CHECK(!b.Take("x", &got));  // 30 bytes > 25: x was dropped
  CHECK(b.Take("y", &got) && b.Take("z", &got));
}
