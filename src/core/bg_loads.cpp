// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/bg_loads.h"

#include <cctype>

namespace pstf {

std::string CreatureCode(const std::string& res) {
  if (res.size() != 8) return {};
  std::string c = res.substr(4);
  for (char& ch : c) ch = char(std::toupper(static_cast<unsigned char>(ch)));
  return c;
}

BackgroundLoads::~BackgroundLoads() {
  {
    std::lock_guard<std::mutex> l(m_);
    quit_ = true;
  }
  work_.notify_all();
  if (thread_.joinable()) thread_.join();
}

void BackgroundLoads::Ask(const std::string& key, Job job) {
  std::lock_guard<std::mutex> l(m_);
  if (quit_ || known_.count(key)) return;
  known_[key] = true;
  queue_.emplace_back(key, std::move(job));
  if (!thread_.joinable()) thread_ = std::thread([this] { Run(); });
  work_.notify_one();
}

bool BackgroundLoads::Take(const std::string& key, std::vector<uint8_t>* bytes, uint64_t* aux) {
  std::lock_guard<std::mutex> l(m_);
  const auto it = ready_.find(key);
  if (it == ready_.end()) return false;
  *bytes = std::move(it->second.bytes);
  if (aux) *aux = it->second.aux;
  bytes_ -= bytes->size();
  ready_.erase(it);
  known_.erase(key);
  return true;
}

bool BackgroundLoads::Pending(const std::string& key) {
  std::lock_guard<std::mutex> l(m_);
  return known_.count(key) != 0;
}

void BackgroundLoads::Run() {
  std::unique_lock<std::mutex> l(m_);
  for (;;) {
    while (queue_.empty() && !quit_) {
      busy_ = false;
      idle_.notify_all();
      work_.wait(l);
    }
    if (quit_) return;
    busy_ = true;
    auto job = std::move(queue_.front());
    queue_.pop_front();
    l.unlock();
    Result r;
    const bool ok = job.second(&r.bytes, &r.aux);
    l.lock();
    if (!ok) {
      ++failed_;
      known_.erase(job.first);  // the game thread loads it itself and says why
      continue;
    }
    ++done_;
    bytes_ += r.bytes.size();
    ready_[job.first] = std::move(r);
    order_.push_back(job.first);
    while (bytes_ > max_ready_ && !order_.empty()) {  // nobody took the oldest: drop it
      const auto old = ready_.find(order_.front());
      if (old != ready_.end()) {
        bytes_ -= old->second.bytes.size();
        known_.erase(old->first);
        ready_.erase(old);
      }
      order_.pop_front();
    }
    while (!order_.empty() && !ready_.count(order_.front())) order_.pop_front();  // taken
  }
}

void BackgroundLoads::Settle() {
  std::unique_lock<std::mutex> l(m_);
  idle_.wait(l, [this] { return queue_.empty() && !busy_; });
}

size_t BackgroundLoads::ready_bytes() {
  std::lock_guard<std::mutex> l(m_);
  return bytes_;
}

}  // namespace pstf
