// SPDX-License-Identifier: GPL-2.0-or-later
// media.h on Linux: the readers of the in-game options panel (core/media_reader.h), a thread per clip.
#include "media.h"

#include "core/media_reader.h"
#include "core/resample.h"

namespace media {

bool Startup() { return true; }
void Shutdown() {}
bool VideoAvailable() { return true; }
Stats& GetStats() {
  static Stats s;
  return s;
}

std::unique_ptr<Gdiplus::Bitmap> LoadStill(const std::wstring& path) {
  pstf::media::Image i;
  if (!pstf::media::LoadImageFile(path, &i, true)) return nullptr;
  return std::make_unique<Gdiplus::Bitmap>(i.w, i.h, i.rgba.data());
}

struct Video::Impl {
  pstf::media::VideoStream stream;
  pstf::media::Image image;
  uint64_t serial = 0;
};
Video::~Video() { delete p_; }

bool Video::Open(const std::wstring& path) {
  p_ = new Impl;
  if (p_->stream.Open(path)) return true;
  delete p_;
  p_ = nullptr;
  return false;
}

bool Video::Tick(unsigned long long) {
  if (!p_) return false;
  LARGE_INTEGER t0, t1;
  QueryPerformanceCounter(&t0);
  const uint64_t was = p_->serial;
  const bool fresh = p_->stream.Latest(&p_->image, &p_->serial);
  Stats& s = GetStats();
  if (fresh) {
    const pstf::media::Image& i = p_->image;
    w_ = i.w, h_ = i.h;
    raw_.resize(static_cast<size_t>(w_) * h_);
    for (size_t k = 0; k < raw_.size(); ++k)
      raw_[k] = 0xFF000000u | static_cast<uint32_t>(i.rgba[k * 4]) << 16 | static_cast<uint32_t>(i.rgba[k * 4 + 1]) << 8 | i.rgba[k * 4 + 2];
    have_raw_ = true;
    Rebuild();
    ++s.frames;
    if (was) s.skipped += static_cast<long long>(p_->serial - was - 1);
  }
  QueryPerformanceCounter(&t1);
  const double ms = static_cast<double>(t1.QuadPart - t0.QuadPart) / 1e6;
  s.tick_ms += ms;
  s.tick_max_ms = std::max(s.tick_max_ms, ms);
  ++s.ticks;
  return fresh;
}

void Video::Fit(int w, int h) {
  if (w == fit_w_ && h == fit_h_) return;
  fit_w_ = w;
  fit_h_ = h;
  Rebuild();
}

void Video::Rebuild() {
  if (!have_raw_) return;
  const int tw = fit_w_ > 0 ? fit_w_ : w_, th = fit_h_ > 0 ? fit_h_ : h_;
  if (!frame_ || static_cast<int>(frame_->GetWidth()) != tw || static_cast<int>(frame_->GetHeight()) != th)
    frame_ = std::make_unique<Gdiplus::Bitmap>(tw, th, Gdiplus::PixelFormat32bppPARGB);
  if (!rs_) rs_ = std::make_shared<pstf::Resampler>();
  int stride = 0;
  uint32_t* to = frame_->Lock(&stride);
  pstf::Resample(*static_cast<pstf::Resampler*>(rs_.get()), raw_.data(), w_, h_, w_, to, tw, th, stride);
  frame_->Unlock();
}

}  // namespace media
