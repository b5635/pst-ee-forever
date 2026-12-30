// SPDX-License-Identifier: GPL-2.0-or-later
// Mouse moves between two frames. CChitin::ProcessEvents reads SDL's queue until it is empty and hit-tests every menu item
// (Lua and all) for each single move, a millisecond or more; a mouse reports 1000 moves a second and up, so the queue never
// got empty while the hand moved and the frame hung for as long (pauses of 50 to 550 ms, 2026-12-30). So: moves in a row
// become the newest one, and a frame handles one move at its end; a later one waits for the next frame. Buttons, wheel and
// keys keep their order, each after the move it came behind. Pure (unit test_input.cpp).
#pragma once
#include <cstdint>
#include <cstring>

namespace pstf::engine {

struct SdlEventBytes {
  uint8_t b[56];
  uint32_t U32(int off) const {
    uint32_t v;
    std::memcpy(&v, b + off, 4);
    return v;
  }
  bool IsMove() const { return U32(0) == 0x400; }
  // The same window and the same mouse (a finger's made-up mouse, 0xFFFFFFFF, is another one).
  bool SameMouse(const SdlEventBytes& o) const { return U32(8) == o.U32(8) && U32(12) == o.U32(12); }
};

class MotionFilter {
 public:
  uint64_t merged = 0, waited = 0;
  bool Holds() const { return held_; }
  // In place of SDL_PollEvent. poll(SdlEventBytes*) -> an event was there.
  template <typename Poll>
  int Next(SdlEventBytes* out, Poll poll) {
    if (!out) return poll(out);
    SdlEventBytes e;
    if (held_) e = hold_, held_ = false;
    else if (!poll(&e)) return End();
    if (!e.IsMove()) return Give(e, out);
    // Bounded: a mouse can't keep the frame here either.
    for (int i = 0; i < 4096; ++i) {
      SdlEventBytes n;
      if (!poll(&n)) {  // nothing behind it
        if (!moved_) break;
        Hold(e);  // this frame had its move
        ++waited;
        return End();
      }
      if (n.IsMove() && n.SameMouse(e)) {
        e = n;
        ++merged;
        continue;
      }
      Hold(n);
      return Give(e, out);  // something came behind the move: it has to see the mouse there
    }
    moved_ = true;
    return Give(e, out);
  }

 private:
  void Hold(const SdlEventBytes& e) { hold_ = e, held_ = true; }
  int End() {
    moved_ = false;
    return 0;
  }
  static int Give(const SdlEventBytes& e, SdlEventBytes* out) {
    *out = e;
    return 1;
  }
  SdlEventBytes hold_{};
  bool held_ = false, moved_ = false;
};

}  // namespace pstf::engine
