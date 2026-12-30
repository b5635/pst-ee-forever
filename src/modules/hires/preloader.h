// SPDX-License-Identifier: GPL-2.0-or-later
// HD preloading ([hires] preload_area, preload_effects): whole .HDS/.HDM files read and unpacked on threads of their own,
// handed to the game thread frame by frame, which uploads them into the HD frame cache a few ms per drawn frame.
// Files and memory only: no engine objects, no GL. Two queues: urgent (creatures on the map) before the rest (effects).
#pragma once
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "modules/hires/effect_motion.h"
#include "modules/hires/sprite_file.h"

namespace pstf::hires {

// The header and tables of an .HDS file (any thread).
bool ReadHdsTables(const std::wstring& path, std::vector<uint8_t>* b, uint64_t* size);

enum class PreloadSet : uint8_t { kCreature, kEffect, kMotion };

struct PreloadFile {
  std::string res;
  std::wstring path;
  PreloadSet set = PreloadSet::kCreature;
  bool urgent = false;
};

// One piece of a file: index -1 = its tables (file / pairs), else frame `index` (.HDS) or motion pair `index` (.HDM).
struct PreloadItem {
  std::string res;
  PreloadSet set = PreloadSet::kCreature;
  bool urgent = false;
  int index = -1;
  HdsFile file;
  std::vector<MotionPair> pairs;
  std::vector<uint8_t> raw;  // unpacked, as the texture upload takes it
};

class Preloader {
 public:
  static constexpr size_t kMaxReady = 160u << 20;  // unpacked bytes waiting for the game thread; the threads wait past it
  ~Preloader();

  // Each file once per session (set + name), unless Forget() dropped it.
  bool Ask(const PreloadFile& f);
  bool Pop(PreloadItem* out, size_t max_bytes = SIZE_MAX);  // urgent first; false when the next one is larger than that
  void DropLowPriority();       // the cache is full: no more effects
  void Forget(const std::string& res, PreloadSet set);
  void ForgetSet(PreloadSet set);  // a new area: its creatures may be asked for again
  bool Asked(const std::string& res, PreloadSet set);  // asked for and not forgotten (the log of a game-thread read)
  void Settle();                // waits until everything asked for was read (tests)
  void Start(int threads);      // threads at below-normal priority; Ask before Start just queues

  struct Stats {
    uint64_t files_asked = 0, files_done = 0, failed = 0, dropped = 0, items = 0, bytes = 0;
    size_t queued = 0, ready_bytes = 0, urgent_ready = 0;
    int busy = 0;  // files being read now
  };
  Stats stats();

 private:
  void Run();
  bool Push(PreloadItem&& item, uint64_t gen);  // false: dropped meanwhile

  std::mutex m_;
  std::condition_variable work_, room_, idle_;
  std::deque<PreloadFile> urgent_, rest_;
  std::deque<PreloadItem> ready_urgent_, ready_rest_;
  std::deque<PreloadItem> trash_;  // dropped pieces, freed on a thread
  std::set<std::string> asked_;
  size_t ready_bytes_ = 0;
  int busy_ = 0;
  uint64_t rest_gen_ = 0;  // bumped by DropLowPriority: a thread reading an effect then stops
  bool quit_ = false;
  Stats st_;
  std::vector<std::thread> threads_;
};

}  // namespace pstf::hires
