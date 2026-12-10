// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/hires/frame_reader.h"

#include <windows.h>

#include <list>
#include <memory>
#include <thread>

#include "core/unpack.h"

namespace pstf::hires {

namespace {
// Open files, the most recently used first. Opening a file is what costs (an antivirus scans it on every open: ms, on a
// hard disk more), so the HD files stay open while they are in use. A handle is shared by both threads: each read gives
// its own offset (OVERLAPPED on a synchronous handle), and one that is dropped from the list closes after its last read.
struct OpenFile {
  std::wstring path;
  std::shared_ptr<void> h;
  uint64_t size = 0;
};
constexpr size_t kMaxOpen = 96;
std::mutex g_open_m;
std::list<OpenFile> g_open;

bool Open(const std::wstring& path, std::shared_ptr<void>* h, uint64_t* size) {
  std::lock_guard<std::mutex> l(g_open_m);
  for (auto it = g_open.begin(); it != g_open.end(); ++it)
    if (it->path == path) {
      g_open.splice(g_open.begin(), g_open, it);
      *h = it->h;
      *size = it->size;
      return true;
    }
  HANDLE raw = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                           FILE_FLAG_RANDOM_ACCESS, nullptr);
  if (raw == INVALID_HANDLE_VALUE) return false;
  LARGE_INTEGER fs;
  if (!GetFileSizeEx(raw, &fs)) {
    CloseHandle(raw);
    return false;
  }
  OpenFile f{path, std::shared_ptr<void>(raw, [](void* p) { CloseHandle(p); }), uint64_t(fs.QuadPart)};
  *h = f.h;
  *size = f.size;
  g_open.push_front(std::move(f));
  if (g_open.size() > kMaxOpen) g_open.pop_back();
  return true;
}
}  // namespace

bool ReadAt(const std::wstring& path, uint64_t at, size_t n, std::vector<uint8_t>* out, uint64_t* size) {
  std::shared_ptr<void> h;
  uint64_t fs = 0;
  if (!Open(path, &h, &fs)) return false;
  if (at + n > fs) return false;
  out->resize(n);
  OVERLAPPED o{};
  o.Offset = DWORD(at);
  o.OffsetHigh = DWORD(at >> 32);
  DWORD got = 0;
  const bool ok = ReadFile(h.get(), out->data(), DWORD(n), &got, &o) && got == n;
  if (ok && size) *size = fs;
  return ok;
}

void FrameReader::Ask(const std::string& key, const std::wstring& path, uint64_t at, size_t packed, size_t size) {
  std::lock_guard<std::mutex> l(m_);
  if (known_.count(key)) return;
  while (queue_.size() >= kMaxQueue) {  // long ago asked for, still not read: the newest matter
    known_.erase(queue_.front().key);
    queue_.pop_front();
  }
  known_[key] = false;
  queue_.push_back({key, path, at, packed, size});
  if (!started_) {
    started_ = true;
    std::thread([this] { Run(); }).detach();  // lives as long as the game
  }
  work_.notify_one();
}

bool FrameReader::Take(const std::string& key, std::vector<uint8_t>* out) {
  std::lock_guard<std::mutex> l(m_);
  const auto it = ready_.find(key);
  if (it == ready_.end()) {
    const auto k = known_.find(key);
    if (k != known_.end()) k->second = true;  // the caller reads it now: the thread need not keep it
    return false;
  }
  *out = std::move(it->second);
  bytes_ -= out->size();
  ready_.erase(it);
  known_.erase(key);
  return true;
}

void FrameReader::Run() {
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
  std::unique_lock<std::mutex> l(m_);
  for (;;) {
    while (queue_.empty()) {
      busy_ = false;
      idle_.notify_all();
      work_.wait(l);
    }
    busy_ = true;
    const Job j = std::move(queue_.front());
    queue_.pop_front();
    const auto k = known_.find(j.key);
    if (k == known_.end() || k->second) {
      known_.erase(j.key);
      continue;
    }
    l.unlock();
    std::vector<uint8_t> z, raw;
    const bool ok = ReadAt(j.path, j.at, j.packed, &z) && Unpack(z.data(), z.size(), &raw, j.size);
    l.lock();
    const auto again = known_.find(j.key);
    if (!ok || again == known_.end() || again->second) {  // a bad frame is logged by the game thread, which reads it itself
      known_.erase(j.key);
      continue;
    }
    bytes_ += raw.size();
    ready_[j.key] = std::move(raw);
    order_.push_back(j.key);
    while (bytes_ > kMaxReady && !order_.empty()) {
      const auto old = ready_.find(order_.front());
      if (old != ready_.end()) {
        bytes_ -= old->second.size();
        known_.erase(old->first);
        ready_.erase(old);
      }
      order_.pop_front();
    }
    while (!order_.empty() && !ready_.count(order_.front())) order_.pop_front();  // taken
  }
}

void FrameReader::Settle() {
  std::unique_lock<std::mutex> l(m_);
  if (started_) idle_.wait(l, [this] { return queue_.empty() && !busy_; });
}

size_t FrameReader::ready_bytes() {
  std::lock_guard<std::mutex> l(m_);
  return bytes_;
}

}  // namespace pstf::hires
