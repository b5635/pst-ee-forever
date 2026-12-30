// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/hires/preloader.h"

#ifdef _WIN32
#endif

#include "core/unpack.h"
#include "modules/hires/frame_reader.h"
#include "platform/platform.h"

namespace pstf::hires {

bool ReadHdsTables(const std::wstring& path, std::vector<uint8_t>* b, uint64_t* size) {
  const size_t need = ReadAt(path, 0, kHdsHeader, b) ? HdsTablesSize(b->data(), b->size()) : 0;
  return need && ReadAt(path, 0, need, b, size);
}

namespace {
std::string Key(const std::string& res, PreloadSet set) { return char('0' + int(set)) + res; }
}  // namespace

Preloader::~Preloader() {
  {
    std::lock_guard<std::mutex> l(m_);
    quit_ = true;
  }
  work_.notify_all();
  room_.notify_all();
  for (auto& t : threads_)
    if (t.joinable()) t.join();
}

void Preloader::Start(int threads) {
  std::lock_guard<std::mutex> l(m_);
  while (int(threads_.size()) < threads) threads_.emplace_back([this] { Run(); });
}

bool Preloader::Ask(const PreloadFile& f) {
  std::lock_guard<std::mutex> l(m_);
  if (!asked_.insert(Key(f.res, f.set)).second) return false;
  (f.urgent ? urgent_ : rest_).push_back(f);
  ++st_.files_asked;
  work_.notify_one();
  return true;
}

bool Preloader::Pop(PreloadItem* out, size_t max_bytes) {
  std::lock_guard<std::mutex> l(m_);
  auto& q = !ready_urgent_.empty() ? ready_urgent_ : ready_rest_;
  if (q.empty() || q.front().raw.size() > max_bytes) return false;
  *out = std::move(q.front());
  q.pop_front();
  ready_bytes_ -= out->raw.size();
  room_.notify_all();
  return true;
}

void Preloader::DropLowPriority() {
  std::lock_guard<std::mutex> l(m_);
  ++rest_gen_;
  st_.dropped += rest_.size();
  rest_.clear();
  for (const auto& it : ready_rest_) ready_bytes_ -= it.raw.size();
  // Up to 160 MB of pictures: freeing them here held one frame for 16 ms, so a thread does it.
  if (trash_.empty()) trash_.swap(ready_rest_);
  ready_rest_.clear();
  if (!threads_.empty()) work_.notify_one();
  room_.notify_all();
}

void Preloader::Forget(const std::string& res, PreloadSet set) {
  std::lock_guard<std::mutex> l(m_);
  asked_.erase(Key(res, set));
}

bool Preloader::Asked(const std::string& res, PreloadSet set) {
  std::lock_guard<std::mutex> l(m_);
  return asked_.count(Key(res, set)) != 0;
}

void Preloader::ForgetSet(PreloadSet set) {
  std::lock_guard<std::mutex> l(m_);
  const char k = char('0' + int(set));
  for (auto it = asked_.begin(); it != asked_.end();) it = (*it)[0] == k ? asked_.erase(it) : std::next(it);
}

void Preloader::Settle() {
  std::unique_lock<std::mutex> l(m_);
  idle_.wait(l, [this] { return urgent_.empty() && rest_.empty() && !busy_; });
}

Preloader::Stats Preloader::stats() {
  std::lock_guard<std::mutex> l(m_);
  Stats s = st_;
  s.queued = urgent_.size() + rest_.size();
  s.ready_bytes = ready_bytes_;
  s.urgent_ready = ready_urgent_.size();
  s.busy = busy_;
  return s;
}

bool Preloader::Push(PreloadItem&& item, uint64_t gen) {
  std::unique_lock<std::mutex> l(m_);
  // Both wait for room; the game thread takes urgent pieces first, so a thread on an urgent file is never held up long.
  room_.wait(l, [&] { return quit_ || ready_bytes_ < kMaxReady || (!item.urgent && gen != rest_gen_); });
  if (quit_ || (!item.urgent && gen != rest_gen_)) return false;
  ready_bytes_ += item.raw.size();
  ++st_.items;
  st_.bytes += item.raw.size();
  (item.urgent ? ready_urgent_ : ready_rest_).push_back(std::move(item));
  return true;
}

void Preloader::Run() {
  // Background mode: lowest disk and memory priority too, so the engine's own reads (BAMs, sounds, saves) go first.
  if (!plat::ThreadBackground(true)) plat::ThreadLow();
  std::unique_lock<std::mutex> l(m_);
  for (;;) {
    if (!trash_.empty()) {
      std::deque<PreloadItem> old;
      old.swap(trash_);
      l.unlock();
      old.clear();
      l.lock();
    }
    while (urgent_.empty() && rest_.empty() && trash_.empty() && !quit_) {
      if (!busy_) idle_.notify_all();
      work_.wait(l);
    }
    if (quit_) return;
    if (urgent_.empty() && rest_.empty()) continue;  // woken for the trash
    const bool urgent = !urgent_.empty();
    const PreloadFile f = urgent ? urgent_.front() : rest_.front();
    (urgent ? urgent_ : rest_).pop_front();
    const uint64_t gen = rest_gen_;
    ++busy_;
    l.unlock();
    bool ok = true;
    std::vector<uint8_t> b, z;
    uint64_t size = 0;
    if (f.set == PreloadSet::kMotion) {
      PreloadItem t{f.res, f.set, f.urgent};
      const size_t need = ReadAt(f.path, 0, kHdmHeader, &b) ? HdmTableSize(b.data(), b.size()) : 0;
      ok = need && ReadAt(f.path, 0, need, &b, &size) && ParseHdm(b, size, &t.pairs);
      const std::vector<MotionPair> pairs = ok ? t.pairs : std::vector<MotionPair>{};
      ok = ok && Push(std::move(t), gen);
      for (size_t i = 0; ok && i < pairs.size(); ++i) {
        PreloadItem it{f.res, f.set, f.urgent, int(i)};
        const MotionPair& p = pairs[i];
        ok = ReadAt(f.path, p.offset, p.size, &z) && Unpack(z.data(), z.size(), &it.raw, size_t(p.w) * p.h * 4) &&
             Push(std::move(it), gen);
      }
    } else {
      PreloadItem t{f.res, f.set, f.urgent};
      ok = ReadHdsTables(f.path, &b, &size) && ParseHds(b, size, &t.file);
      const HdsFile file = ok ? t.file : HdsFile{};
      ok = ok && Push(std::move(t), gen);
      for (size_t i = 0; ok && i < file.frames.size(); ++i) {
        const HdsFrame& fr = file.frames[i];
        if (!fr.size) continue;
        PreloadItem it{f.res, f.set, f.urgent, int(i)};
        ok = ReadAt(f.path, fr.offset, fr.size, &z) &&
             Unpack(z.data(), z.size(), &it.raw, file.Bc3Bytes(fr) + file.LowBytes(fr) + file.RegionBytes(fr)) &&
             Push(std::move(it), gen);
      }
    }
    l.lock();
    --busy_;
    if (ok)
      ++st_.files_done;
    else if (!f.urgent && gen != rest_gen_)
      ++st_.dropped;  // the cache filled up while it was read
    else
      ++st_.failed;
  }
}

}  // namespace pstf::hires
