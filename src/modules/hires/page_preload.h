// SPDX-License-Identifier: GPL-2.0-or-later
// HD area pages read ahead ([hires] preload_pages). The map screen (CScreenWorld::ZoomToMap) draws the whole area
// zoomed out, so the engine demands every PVRZ page of the area in the same few frames, each read from disk on the
// game thread the first time (AR0208: 60 pages, 51 MB; Nexus report 2026-12-10: 5 frames of 190-520 ms). When an area
// shows, one thread reads its pages once with background I/O priority, so the engine's own reads later come from the
// Windows file cache. The engine opens a file exclusively: one page at a time, under the engine's file mutex. Files only: no engine objects, no GL; what the engine loads and when stays the engine's.
#pragma once
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

namespace pstf::hires {

// The page names of a tileset: the TIS resref's first letter and its last four (AR0208 -> A0208, pages A020800..);
// the engine's PVRZ naming for TIS v2 (iesdp TIS v2). "" when the name does not have that form.
inline std::string PagePrefix(const std::string& tis) {
  if (tis.size() != 6) return "";
  for (size_t i = 2; i < 6; ++i)
    if (tis[i] < '0' || tis[i] > '9') return "";
  return std::string(1, tis[0]) + tis.substr(2);
}

class PageReadAhead {
 public:
  ~PageReadAhead();
  // dir ends with a backslash. files = the mutex the engine holds while it opens a resource file (its opens are
  // exclusive): held here while a page is open, so neither side's open fails.
  void Start(const std::wstring& dir, std::mutex* files);
  void Ask(const std::string& area);   // a newer area drops the rest of an older one

  struct Stats {
    std::string area;        // the last area asked for
    int files = 0, total = 0;  // its pages read so far, of all its pages
    uint64_t bytes = 0;
    double ms = 0;           // time it took (so far)
    bool busy = false, dropped = false;  // dropped: a newer area came first
    int areas = 0;           // areas read to the end (the game thread logs each)
  };
  Stats stats();

 private:
  void Run();
  std::wstring dir_;
  std::mutex* files_ = nullptr;
  std::mutex m_;
  std::condition_variable cv_;
  std::string want_;
  uint64_t gen_ = 0, done_gen_ = 0;
  bool quit_ = false;
  Stats st_;
  std::thread t_;
};

}  // namespace pstf::hires
