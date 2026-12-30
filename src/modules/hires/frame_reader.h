// SPDX-License-Identifier: GPL-2.0-or-later
// Reads HD frames ahead on a thread of its own, so the game thread only has to upload them. Files and memory only: no engine
// objects, no GL. Ask() is cheap and may be called every draw; Take() gives a finished frame away (false = not there: read it yourself).
#pragma once
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace pstf::hires {

bool ReadAt(const std::wstring& path, uint64_t at, size_t n, std::vector<uint8_t>* out, uint64_t* size = nullptr);

class FrameReader {
 public:
  static constexpr size_t kMaxReady = 96u << 20;  // bytes of finished frames nobody has taken yet; then the oldest goes
  static constexpr size_t kMaxQueue = 600;

  void Ask(const std::string& key, const std::wstring& path, uint64_t at, size_t packed, size_t size);
  // wait: the caller comes back for it (false = the caller reads it itself now, so the thread drops it).
  bool Take(const std::string& key, std::vector<uint8_t>* out, bool wait = false);
  // For tests: waits until everything asked for is read.
  void Settle();
  size_t ready_bytes();

 private:
  struct Job {
    std::string key;
    std::wstring path;
    uint64_t at;
    size_t packed, size;
  };
  void Run();

  std::mutex m_;
  std::condition_variable work_, idle_;
  std::deque<Job> queue_;
  std::unordered_map<std::string, std::vector<uint8_t>> ready_;
  std::unordered_map<std::string, bool> known_;  // asked for and not taken: true once nobody should wait for it (taken early)
  std::deque<std::string> order_;
  size_t bytes_ = 0;
  bool started_ = false, busy_ = false;
};

}  // namespace pstf::hires
