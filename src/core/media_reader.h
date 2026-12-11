// SPDX-License-Identifier: GPL-2.0-or-later
// Preview media as plain RGBA pixels, for the in-game options panel (the same files the options window shows,
// <game>\pst_forever\config_media): stills through WIC, mp4 through a Media Foundation source reader on a thread
// of its own that keeps the newest due frame. No engine objects; the game thread only copies the latest frame.
#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace pstf::media {

struct Image {
  int w = 0, h = 0;
  std::vector<uint8_t> rgba;  // w*h*4, top row first, alpha 255 unless the file's own was kept
};

// A jpg/png/bmp decoded with WIC. False when the file is missing or not a picture. keep_alpha = the file's own
// alpha (UI art with see-through edges); otherwise every pixel is opaque (previews).
bool LoadImageFile(const std::wstring& path, Image* out, bool keep_alpha = false);

// A silent looping mp4. Open starts the thread; the destructor stops it.
class VideoStream {
 public:
  VideoStream() = default;
  ~VideoStream();
  VideoStream(const VideoStream&) = delete;
  VideoStream& operator=(const VideoStream&) = delete;

  bool Open(const std::wstring& path);  // false = no such file; a file Media Foundation cannot read sets Failed()
  // The newest decoded frame, copied into *out when its serial is newer than *serial. True = copied.
  bool Latest(Image* out, uint64_t* serial);
  int Width() const { return w_; }
  int Height() const { return h_; }
  uint64_t Frames() const { return frames_.load(); }
  bool Failed() const { return failed_.load(); }

 private:
  void Run();
  std::wstring path_;
  std::thread th_;
  std::atomic<bool> stop_{false}, failed_{false};
  std::atomic<uint64_t> frames_{0};
  std::mutex mu_;
  Image shared_;
  uint64_t serial_ = 0;
  std::atomic<int> w_{0}, h_{0};
};

}  // namespace pstf::media
