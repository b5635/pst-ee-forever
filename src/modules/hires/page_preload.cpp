// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/hires/page_preload.h"

#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <cwctype>

#include <vector>

#include "core/gameres.h"
#include "core/inflate.h"

namespace pstf::hires {

PageReadAhead::~PageReadAhead() {
  {
    std::lock_guard<std::mutex> l(m_);
    quit_ = true;
  }
  cv_.notify_all();
  work_.notify_all();
  done_.notify_all();
  if (t_.joinable()) t_.detach();  // the process is ending; never wait on a disk read here
  for (auto& w : workers_)
    if (w.joinable()) w.detach();
}

void PageReadAhead::Start(const std::wstring& dir, std::mutex* files, bool decode) {
  dir_ = dir;
  files_ = files;
  decode_ = decode;
  const unsigned hw = std::thread::hardware_concurrency();
  const int n = decode ? int(hw >= 8 ? 4 : hw >= 4 ? 2 : 1) : 0;
  st_.workers = n;
  for (int i = 0; i < n; ++i) workers_.emplace_back([this] { Work(); });
  t_ = std::thread([this] { Run(); });
}

void PageReadAhead::Ask(const std::string& area) {
  {
    std::lock_guard<std::mutex> l(m_);
    if (area == want_) return;  // asked at the area's load, again when it shows
    want_ = area;
    ++gen_;
    held_.clear();
    st_.held = 0;
  }
  cv_.notify_all();
  done_.notify_all();
}

void PageReadAhead::Warm(const std::vector<std::string>& names, const std::wstring& game_dir,
                         const std::vector<std::wstring>& extra_dirs) {
  {
    std::lock_guard<std::mutex> l(m_);
    if (!decode_) return;
    game_dir_ = game_dir;
    extra_dirs_ = extra_dirs;
    for (const std::string& n : names) warm_names_.push_back(n);
    st_.warm_listed += static_cast<int>(names.size());
  }
  cv_.notify_all();
}

void PageReadAhead::EngineReady() {
  {
    std::lock_guard<std::mutex> l(m_);
    if (ready_) return;
    ready_ = true;
  }
  work_.notify_all();
}

void PageReadAhead::Hurry(const std::string& name) {
  std::lock_guard<std::mutex> l(m_);
  const int up = MoveLaterPagesUp(jobs_, name);
  st_.hurried += up;
  if (up == 0 && !jobs_.empty()) ++st_.last_misses;
}

bool PageReadAhead::TakeFrom(std::unordered_map<uint64_t, Held>& from, uint64_t k, const uint8_t* z, uint32_t n,
                             uint32_t cap, std::vector<uint8_t>* data) {
  auto it = from.find(k);
  if (it == from.end()) return false;
  const Held& h = it->second;
  if (h.n != n || std::memcmp(h.head, z, 8) != 0 || std::memcmp(h.mid, z + n / 2, 16) != 0 ||
      std::memcmp(h.tail, z + n - 4, 4) != 0 || h.data.size() > cap)
    return false;
  *data = std::move(it->second.data);
  from.erase(it);
  return true;
}

bool PageReadAhead::Take(const uint8_t* z, uint32_t n, uint8_t* dst, uint32_t cap, uint32_t* got) {
  const uint64_t k = PageKey(z, n);
  if (!k || !dst) return false;
  std::vector<uint8_t> data;
  {
    std::lock_guard<std::mutex> l(m_);
    if (TakeFrom(held_, k, z, n, cap, &data)) {
      st_.held -= data.size();
      ++st_.served;
    } else if (TakeFrom(warm_, k, z, n, cap, &data)) {
      st_.warm_held -= data.size();
      ++st_.warm_served;
    } else {
      return false;
    }
    EngineHas(k);
  }
  std::memcpy(dst, data.data(), data.size());
  *got = static_cast<uint32_t>(data.size());
  return true;
}

void PageReadAhead::Missed(const uint8_t* z, uint32_t n) {
  const uint64_t k = PageKey(z, n);
  std::lock_guard<std::mutex> l(m_);
  ++st_.engine_inflates;
  if (!k) return;
  EngineHas(k);
  auto it = held_.find(k);  // decoded while the engine inflated it: let go
  if (it != held_.end()) {
    st_.held -= it->second.data.size();
    held_.erase(it);
  }
  auto w = warm_.find(k);
  if (w != warm_.end()) {
    st_.warm_held -= w->second.data.size();
    warm_.erase(w);
  }
}

void PageReadAhead::EngineHas(uint64_t k) {
  if (engine_has_.insert(k).second) {
    engine_order_.push_back(k);
  } else {
    for (auto it = engine_order_.begin(); it != engine_order_.end(); ++it)
      if (*it == k) {
        engine_order_.erase(it);
        break;
      }
    engine_order_.push_back(k);
  }
  while (engine_order_.size() > kEngineHas) {
    engine_has_.erase(engine_order_.front());
    engine_order_.pop_front();
  }
}

PageReadAhead::Stats PageReadAhead::stats() {
  std::lock_guard<std::mutex> l(m_);
  return st_;
}

bool PageReadAhead::Inflate(const std::vector<uint8_t>& file, uint32_t want, std::vector<uint8_t>* out) {
  if (!inflate_) return ZlibInflate(file.data() + 4, file.size() - 4, out, want);
  out->resize(want);
  uint32_t got = want;
  if (inflate_(out->data(), &got, file.data() + 4, static_cast<uint32_t>(file.size() - 4)) != 0 || got != want) {
    out->clear();
    return false;
  }
  return true;
}

void PageReadAhead::Work() {
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);  // CPU only; the game thread may wait for it
  // Test probe: a slow PC's inflating, so the engine asks for pages still in the queue (tests/ingame/page_miss.lua).
  char slow[8] = {};
  const DWORD slow_ms = GetEnvironmentVariableA("PSTF_PAGE_SLOW_MS", slow, sizeof slow) ? std::min(std::atoi(slow), 5000) : 0;
  for (;;) {
    Job j;
    {
      std::unique_lock<std::mutex> l(m_);
      work_.wait(l, [&] { return quit_ || (ready_ && !jobs_.empty()); });
      if (quit_) return;
      auto pick = jobs_.begin();  // the area's pages before warm ones: its first frame asks for them first
      for (auto it = jobs_.begin(); it != jobs_.end(); ++it)
        if (!it->warm) {
          pick = it;
          break;
        }
      j = std::move(*pick);
      jobs_.erase(pick);
    }
    Held h;
    bool ok = false;
    bool current;
    {
      std::lock_guard<std::mutex> l(m_);
      current = (j.warm || j.gen == gen_) && !engine_has_.count(j.key) && j.file.size() > 16;
    }
    if (current) {
      if (slow_ms) Sleep(slow_ms);
      ok = Inflate(j.file, j.want, &h.data);
      h.n = static_cast<uint32_t>(j.file.size() - 4);
      std::memcpy(h.head, j.file.data() + 4, 8);
      std::memcpy(h.mid, j.file.data() + 4 + h.n / 2, 16);
      std::memcpy(h.tail, j.file.data() + j.file.size() - 4, 4);
    }
    std::lock_guard<std::mutex> l(m_);
    inflight_.erase(j.key);
    inflight_bytes_ -= j.want;
    if (j.warm) {
      if (ok && !engine_has_.count(j.key)) {
        st_.warm_held += h.data.size();
        warm_.emplace(j.key, std::move(h));
        ++st_.warm_decoded;
      }
      done_.notify_all();
      continue;
    }
    if (ok && j.gen == gen_ && !engine_has_.count(j.key)) {
      st_.held += h.data.size();
      held_.emplace(j.key, std::move(h));
      ++st_.decoded;
    } else if (j.gen == gen_) {
      ++st_.skipped;
    }
    if (j.gen == gen_ && pending_ > 0) --pending_;
    done_.notify_all();
  }
}

void PageReadAhead::WarmOne(const std::string& name) {
  if (!res_) res_.reset(new GameRes(game_dir_));
  std::vector<uint8_t> file;
  {
    std::lock_guard<std::mutex> turn(*files_);  // the engine's own reads (override and BIFs) take turns with this one
    SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_END);
    file = res_->Read(name, kResPvrz);
    for (size_t i = 0; file.empty() && i < extra_dirs_.size(); ++i) {
      const std::wstring path = extra_dirs_[i] + std::wstring(name.begin(), name.end()) + L".PVRZ";
      HANDLE fh = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
      if (fh == INVALID_HANDLE_VALUE) continue;
      LARGE_INTEGER size{};
      if (GetFileSizeEx(fh, &size) && size.QuadPart > 0 && size.QuadPart < (64ll << 20)) {
        file.resize(static_cast<size_t>(size.QuadPart));
        DWORD got = 0;
        if (!ReadFile(fh, file.data(), static_cast<DWORD>(file.size()), &got, nullptr) || got != file.size()) file.clear();
      }
      CloseHandle(fh);
    }
    SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);
  }
  if (file.size() <= 16) return;
  uint32_t want = 0;
  std::memcpy(&want, file.data(), 4);
  const uint64_t key = PageKey(file.data() + 4, file.size() - 4);
  std::lock_guard<std::mutex> l(m_);
  ++st_.warm_read;
  if (!key || !want || engine_has_.count(key) || warm_.count(key) || held_.count(key) || inflight_.count(key)) return;
  uint64_t warm_inflight = 0;
  for (const Job& j : jobs_)
    if (j.warm) warm_inflight += j.want;
  if (st_.warm_held + warm_inflight + want > kWarmHoldBytes) return;
  inflight_.insert(key);
  inflight_bytes_ += want;
  Job j;
  j.key = key;
  j.want = want;
  j.warm = true;
  j.file = std::move(file);
  jobs_.push_back(std::move(j));
  work_.notify_one();
}

void PageReadAhead::Run() {
  SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);  // low disk priority too
  for (;;) {
    std::string area;
    uint64_t gen = 0;
    {
      std::unique_lock<std::mutex> l(m_);
      cv_.wait(l, [&] { return quit_ || gen_ != done_gen_ || !warm_names_.empty(); });
      if (quit_) return;
      if (gen_ == done_gen_) {  // no area waiting: one warm page (an area asked for meanwhile goes first)
        const std::string name = warm_names_.front();
        warm_names_.pop_front();
        l.unlock();
        WarmOne(name);
        continue;
      }
      area = want_;
      gen = done_gen_ = gen_;
      st_.area = area;  // this area's fields start over; the totals and warm pages go on
      st_.busy = true;
      st_.dropped = false;
      st_.files = st_.total = st_.decoded = st_.skipped = 0;
      st_.bytes = 0;
      st_.ms = 0;
      pending_ = 0;
    }
    const std::string prefix = PagePrefix(area);
    LARGE_INTEGER f, t0, t1;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t0);
    std::vector<std::wstring> files;
    if (!prefix.empty()) {
      WIN32_FIND_DATAW fd;
      const std::wstring pat = dir_ + std::wstring(prefix.begin(), prefix.end()) + L"??.PVRZ";
      HANDLE h = FindFirstFileW(pat.c_str(), &fd);
      if (h != INVALID_HANDLE_VALUE) {
        do files.push_back(dir_ + fd.cFileName);
        while (FindNextFileW(h, &fd));
        FindClose(h);
      }
    }
    {
      std::lock_guard<std::mutex> l(m_);
      st_.total = static_cast<int>(files.size());
    }
    bool dropped = false;
    std::vector<uint8_t> file;
    for (const std::wstring& p : files) {
      {
        std::lock_guard<std::mutex> l(m_);
        if (quit_) return;
        if (gen_ != gen) {
          dropped = true;
          break;
        }
      }
      file.clear();
      {
        // The engine waits for this lock when it loads a file: read at normal priority while holding it (a background
        // thread holding it kept the game thread waiting 264 ms, 2026-12-10).
        std::lock_guard<std::mutex> turn(*files_);  // the engine's open of this file would fail while ours is open
        SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_END);
        HANDLE fh = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (fh != INVALID_HANDLE_VALUE) {
          LARGE_INTEGER size{};
          if (GetFileSizeEx(fh, &size) && size.QuadPart > 0 && size.QuadPart < (64ll << 20)) {
            file.resize(static_cast<size_t>(size.QuadPart));
            DWORD got = 0;
            size_t at = 0;
            while (at < file.size() &&
                   ReadFile(fh, file.data() + at, static_cast<DWORD>(file.size() - at), &got, nullptr) && got)
              at += got;
            file.resize(at);
          }
          CloseHandle(fh);
        }
        SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);
      }
      if (file.empty()) continue;
      // A PVRZ: u32 decoded size, then the zlib stream the engine hands to CUtil::Uncompress.
      uint64_t key = 0;
      uint32_t want = 0;
      std::lock_guard<std::mutex> l(m_);
      ++st_.files;
      st_.bytes += file.size();
      if (file.size() > 16) {
        std::memcpy(&want, file.data(), 4);
        key = PageKey(file.data() + 4, file.size() - 4);
      }
      if (decode_ && key && want > 0 && !engine_has_.count(key) && !held_.count(key) && !inflight_.count(key) &&
          st_.held + inflight_bytes_ + want <= kPageHoldBytes) {
        inflight_.insert(key);
        inflight_bytes_ += want;
        ++pending_;
        Job job;
        job.key = key;
        job.gen = gen;
        job.want = want;
        {
          const size_t slash = p.find_last_of(L"\\"), dot = p.find_last_of(L'.');
          for (size_t c = slash + 1; c < dot && c < p.size(); ++c) job.name += char(towupper(p[c]));
        }
        job.file = std::move(file);
        jobs_.push_back(std::move(job));
        file = {};
        work_.notify_one();
      } else {
        ++st_.skipped;
      }
    }
    {  // the area is done when its last page is inflated (or a newer area came first)
      std::unique_lock<std::mutex> l(m_);
      done_.wait(l, [&] { return quit_ || gen_ != gen || pending_ == 0; });
      if (quit_) return;
      if (gen_ != gen) dropped = true;
    }
    QueryPerformanceCounter(&t1);
    std::lock_guard<std::mutex> l(m_);
    st_.ms = double(t1.QuadPart - t0.QuadPart) * 1000.0 / double(f.QuadPart);
    st_.busy = false;
    st_.dropped = dropped;
    if (!dropped) ++st_.areas;
  }
}

}  // namespace pstf::hires
