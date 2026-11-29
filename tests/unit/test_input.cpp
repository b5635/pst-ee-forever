// SPDX-License-Identifier: GPL-2.0-or-later
// L0 tests for the test-input script (src/modules/dev/input_queue.h): parsing, SDL2 keycodes, one event per tick.
#include "mini_test.h"
#include "modules/dev/input_queue.h"

using namespace pstf::dev;

TEST_CASE("input script: move, click, key with modifier, wait") {
  std::deque<InputEvent> q;
  std::string err;
  CHECK(ParseInput("move 400 300; click 1; key r; key s 0x40; wait 250; world 1200 900; click 3 2", &q, &err));
  CHECK(err.empty());
  CHECK(q.size() == 13u);  // move, 2 click, 2 key, 2 key, wait, world, 4 double click
  CHECK(q[0].kind == InputEvent::Move && q[0].a == 400 && q[0].b == 300);
  CHECK(q[1].kind == InputEvent::Down && q[1].a == 1 && q[1].b == 1);
  CHECK(q[2].kind == InputEvent::Up);
  CHECK(q[3].kind == InputEvent::KeyDown && q[3].a == 'r' && q[3].b == 0);
  CHECK(q[5].kind == InputEvent::KeyDown && q[5].a == 's' && q[5].b == 0x40);
  CHECK(q[7].kind == InputEvent::Wait && q[7].a == 250);
  CHECK(q[8].kind == InputEvent::World && q[8].a == 1200);
  CHECK(q[11].kind == InputEvent::Down && q[11].a == 3 && q[11].b == 2);  // the second press says clicks 2
}

TEST_CASE("input script: a bad command appends nothing") {
  std::deque<InputEvent> q;
  std::string err;
  CHECK(!ParseInput("move 1 2; jump 3", &q, &err));
  CHECK(q.empty());
  CHECK(err.find("unknown command") != std::string::npos);
  CHECK(!ParseInput("key nosuchkey", &q, &err));
  CHECK(!ParseInput("click 4", &q, &err));
}

TEST_CASE("input keycodes: SDL2 values") {
  CHECK(KeyCode("space") == 32);
  CHECK(KeyCode("escape") == 27);
  CHECK(KeyCode("R") == 'r');
  CHECK(KeyCode("f1") == 0x4000003A);
  CHECK(KeyCode("f12") == 0x40000045);
  CHECK(KeyCode("lctrl") == 0x400000E0);
  CHECK(KeyCode("13") == 13);
  CHECK(ScanCode('a') == 4);
  CHECK(ScanCode('0') == 39);
  CHECK(ScanCode(0x4000003A) == 0x3A);  // F1
}

TEST_CASE("input queue: one event per call, a wait holds") {
  InputQueue iq;
  CHECK(ParseInput("key a; wait 100; key b", &iq.q, nullptr));
  InputEvent e;
  CHECK(iq.Next(1000, &e) && e.kind == InputEvent::KeyDown);
  CHECK(iq.Next(1000, &e) && e.kind == InputEvent::KeyUp);
  CHECK(!iq.Next(1001, &e));  // the wait starts
  CHECK(iq.Pending(1050) == 3u);
  CHECK(!iq.Next(1099, &e));
  CHECK(iq.Next(1101, &e) && e.kind == InputEvent::KeyDown && e.a == 'b');
  CHECK(iq.Next(1101, &e) && e.kind == InputEvent::KeyUp);
  CHECK(!iq.Next(1200, &e));
  CHECK(iq.Pending(1200) == 0u);
}
