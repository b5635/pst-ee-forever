// SPDX-License-Identifier: GPL-2.0-or-later
// Preview media for the options window: stills (GDI+) and silent looping mp4 (Media Foundation source
// reader, frames pulled on the UI thread by a timer and drawn into a GDI+ bitmap).
#pragma once
#include <windows.h>
#include <objidl.h>

#include <algorithm>
#include <memory>
#include <cstdint>
#include <string>
#include <vector>
using std::max;
using std::min;
#include <gdiplus.h>

namespace media {

#ifdef _WIN32
constexpr wchar_t kClipExt[] = L".mp4";
#else
constexpr wchar_t kClipExt[] = L".mjpg";  // core/media_reader.h: what the Linux package has instead
#endif

bool Startup();   // GDI+ + Media Foundation; false = no video (stills still work)
void Shutdown();
bool VideoAvailable();

std::unique_ptr<Gdiplus::Bitmap> LoadStill(const std::wstring& path);  // decoded copy, file not locked

// What the videos cost, for --bench: time inside Tick (decode + copy), frames shown, how late the latest frame was.
struct Stats {
  double tick_ms = 0, tick_max_ms = 0;
  long long ticks = 0, frames = 0, skipped = 0;  // skipped = decoded but already overtaken by the next one
  double lag_max_ms = 0;
};
Stats& GetStats();

class Video {
 public:
  ~Video();
  bool Open(const std::wstring& path);
  // Advances to the frame due at `now_ms` (any monotonic clock); true when the picture changed.
  bool Tick(unsigned long long now_ms);
  // The size the picture is shown at: each frame is resampled to it once (core/resample.h), so drawing it is a copy.
  // 0 = the clip's own size.
  void Fit(int w, int h);
  Gdiplus::Bitmap* Frame() { return frame_.get(); }
  int Width() const { return w_; }
  int Height() const { return h_; }

 private:
  struct Impl;
  Impl* p_ = nullptr;
  void Rebuild();
  std::unique_ptr<Gdiplus::Bitmap> frame_;
  std::vector<uint32_t> raw_;
  std::shared_ptr<void> rs_;  // pstf::Resampler (core/resample.h), kept between frames  // the last frame at the clip's own size
  bool have_raw_ = false;
  int w_ = 0, h_ = 0, fit_w_ = 0, fit_h_ = 0;
};

}  // namespace media
