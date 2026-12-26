// SPDX-License-Identifier: GPL-2.0-or-later
// core/media_reader.h on Linux: stills with our own decoders (core/jpeg.h), clips as Motion JPEG. The Windows windows play
// NAME.mp4 through Media Foundation; there is no such thing to rely on here, so the Linux package has NAME.mjpg beside it
// (tools/linux/make_clips.py): "PFMJ", frames a 1000 seconds, number of frames, the size of each, the JPEG files.
#include "core/media_reader.h"

#include <chrono>
#include <cstring>

#include "core/jpeg.h"
#include "platform/files.h"
#include "platform/platform.h"

namespace pstf::media {
namespace {
constexpr size_t kMaxFile = 256u << 20;

uint32_t U32(const std::vector<uint8_t>& f, size_t at) {
  uint32_t v = 0;
  if (at + 4 <= f.size()) std::memcpy(&v, f.data() + at, 4);
  return v;
}
}  // namespace

bool LoadImageFile(const std::wstring& path, Image* out, bool keep_alpha) {
  const std::vector<uint8_t> f = plat::ReadWhole(plat::Local(path), kMaxFile);
  Pixels p;
  if (!DecodeJpeg(f.data(), f.size(), &p) && !DecodePng(f.data(), f.size(), &p)) return false;
  for (size_t i = 3; !keep_alpha && i < p.rgba.size(); i += 4) p.rgba[i] = 255;
  out->w = p.w, out->h = p.h, out->rgba = std::move(p.rgba);
  return true;
}

VideoStream::~VideoStream() {
  stop_ = true;
  if (th_.joinable()) th_.join();
}

bool VideoStream::Open(const std::wstring& path) {
  const std::wstring file = path.substr(0, path.rfind(L'.')) + L".mjpg";
  if (th_.joinable() || !plat::Exists(file)) return false;
  path_ = file;
  th_ = std::thread([this] { Run(); });
  return true;
}

bool VideoStream::Latest(Image* out, uint64_t* serial) {
  std::lock_guard<std::mutex> lock(mu_);
  if (serial_ == 0 || serial_ == *serial) return false;
  *out = shared_;
  *serial = serial_;
  return true;
}

void VideoStream::Run() {
  plat::ThreadLow();
  const std::vector<uint8_t> f = plat::ReadWhole(plat::Local(path_), kMaxFile);
  const uint32_t rate = U32(f, 4), count = U32(f, 8);
  if (f.size() < 12 || std::memcmp(f.data(), "PFMJ", 4) != 0 || !rate || !count || count > (f.size() - 12) / 4) {
    failed_ = true;
    return;
  }
  using Clock = std::chrono::steady_clock;
  Pixels p;
  while (!stop_) {
    const Clock::time_point start = Clock::now();
    size_t at = 12 + size_t(count) * 4;
    for (uint32_t i = 0; i < count && !stop_; ++i) {
      const size_t n = U32(f, 12 + size_t(i) * 4);
      if (n > f.size() - at || !DecodeJpeg(f.data() + at, n, &p)) {
        failed_ = true;
        return;
      }
      at += n;
      const auto due = start + std::chrono::microseconds(uint64_t(i) * 1000000000ull / rate);
      while (!stop_ && Clock::now() < due) std::this_thread::sleep_for(std::chrono::milliseconds(2));
      w_ = p.w, h_ = p.h;
      std::lock_guard<std::mutex> lock(mu_);
      shared_.w = p.w, shared_.h = p.h;
      std::swap(shared_.rgba, p.rgba);
      ++serial_;
      ++frames_;
    }
    const auto end = start + std::chrono::microseconds(uint64_t(count) * 1000000000ull / rate);
    while (!stop_ && Clock::now() < end) std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
}

}  // namespace pstf::media
