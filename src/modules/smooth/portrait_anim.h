// SPDX-License-Identifier: GPL-2.0-or-later
// The animated faces of the bottom bar (WMP*.BAM), pure rules (engine adapter: engine/portraits.cpp). The engine steps them about
// 15 times a second: cycles 0, 2, 4 = a mood's idle picture (three frames, a blink), 1, 3, 5 = its animation (16 frames, back to
// the idle picture after), 6.. = single pictures (lin UpdatePortraitPST 5086E0). The HD BAMs (tools/hires/portraits.py) have ten
// more cycles with in-between frames, kTween steps per engine frame: 10 + idle = the same frames; 10 + animation = idle picture,
// its frames, idle picture. Shown is the way from the last engine frame to the new one, so one engine step late.
#pragma once
#include <algorithm>

namespace pstf::smooth {

constexpr int kTween = 4, kFaceCycles = 10, kFaceMoving = 6;
constexpr double kFaceStepMs = 1000.0 / 15, kFaceStepMin = 25, kFaceStepMax = 150;

struct FacePos {
  int cycle = -1;  // of the BAM; -1 = leave it to the engine
  int frame = 0;
};

class FaceAnim {
 public:
  // The engine's cycle and frame now, frames in that cycle, the clock in ms.
  FacePos Step(int seq, int frame, int len, double now) {
    if (seq != seq_ || frame != frame_) {
      const int old_seq = seq_, old_frame = frame_, old_len = len_;
      const double gap = now - at_;
      seq_ = seq, frame_ = frame, len_ = len, at_ = now;
      const bool moving = seq >= 0 && seq < kFaceMoving;
      cycle_ = moving ? seq : -1;
      to_ = kTween * (frame + (seq & 1));
      from_ = to_;
      if (moving && old_seq == seq && (frame == old_frame + 1 || frame == old_frame + 2)) {  // 2: a slow draw frame missed one
        from_ = to_ - kTween * (frame - old_frame);
        if (gap < kFaceStepMax) ms_ += 0.3 * (std::clamp(gap / (frame - old_frame), kFaceStepMin, kFaceStepMax) - ms_);  // ticks jitter
      } else if (moving && (seq & 1) && old_seq == seq - 1 && frame == 0) {  // the animation starts from the idle picture
        from_ = 0;
      } else if (moving && !(seq & 1) && old_seq == seq + 1 && old_frame == old_len - 1 && frame == 0) {  // and ends in it
        cycle_ = old_seq;
        from_ = kTween * old_len;
        to_ = from_ + kTween;
      }
    }
    if (cycle_ < 0) return {};
    const double t = std::clamp((now - at_) / ms_, 0.0, 1.0);
    return {kFaceCycles + cycle_, from_ + static_cast<int>((to_ - from_) * t + 0.5)};
  }
  double step_ms() const { return ms_; }

 private:
  int seq_ = -1, frame_ = -1, len_ = 0, cycle_ = -1, from_ = 0, to_ = 0;
  double at_ = 0, ms_ = kFaceStepMs;
};

}  // namespace pstf::smooth
