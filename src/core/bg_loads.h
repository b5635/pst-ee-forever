// SPDX-License-Identifier: GPL-2.0-or-later
// Small file loads on a thread of their own, so the game thread finds them in memory when it needs them. A job is any
// function that fills a byte buffer (and one number: a file size, say); it must not touch engine objects or GL.
// Ask() is cheap and dedups by key; Take() hands a finished result over (false = not there yet: load it yourself).
// Pure C++ (no Windows, no engine): tests/unit/test_bg_loads.cpp.
#pragma once
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace pstf {

// Which creature an animation BAM belongs to: PST names them <prefix><3-letter action><4-letter creature>
// (DWLKHLMB, DC2SHLMB, CSTDCOLB): its last four letters. Empty for a name that is not 8 letters long.
std::string CreatureCode(const std::string& res);

class BackgroundLoads {
 public:
  using Job = std::function<bool(std::vector<uint8_t>* bytes, uint64_t* aux)>;
  explicit BackgroundLoads(size_t max_ready_bytes = size_t(64) << 20) : max_ready_(max_ready_bytes) {}
  ~BackgroundLoads();  // joins the thread: module globals are made with new and never destroyed (DLL unload)
  BackgroundLoads(const BackgroundLoads&) = delete;
  BackgroundLoads& operator=(const BackgroundLoads&) = delete;

  // Queued once per key until it is taken (or dropped for room, or failed).
  void Ask(const std::string& key, Job job);
  bool Take(const std::string& key, std::vector<uint8_t>* bytes, uint64_t* aux = nullptr);
  bool Pending(const std::string& key);  // queued, running or ready (false: never asked, taken, failed or dropped for room)
  // Waits until every job asked for has run (tests).
  void Settle();
  size_t ready_bytes();
  uint64_t done() const { return done_; }
  uint64_t failed() const { return failed_; }

 private:
  struct Result {
    std::vector<uint8_t> bytes;
    uint64_t aux = 0;
  };
  void Run();

  std::mutex m_;
  std::condition_variable work_, idle_;
  std::deque<std::pair<std::string, Job>> queue_;
  std::unordered_map<std::string, Result> ready_;
  std::unordered_map<std::string, bool> known_;  // queued or ready
  std::deque<std::string> order_;                // ready, oldest first
  size_t bytes_ = 0, max_ready_;
  bool busy_ = false, quit_ = false;
  uint64_t done_ = 0, failed_ = 0;
  std::thread thread_;
};

}  // namespace pstf
