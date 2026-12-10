// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/hires/page_preload.h"

#include <windows.h>

#include <vector>

namespace pstf::hires {

PageReadAhead::~PageReadAhead() {
  {
    std::lock_guard<std::mutex> l(m_);
    quit_ = true;
  }
  cv_.notify_all();
  if (t_.joinable()) t_.detach();  // the process is ending; never wait on a disk read here
}

void PageReadAhead::Start(const std::wstring& dir, std::mutex* files) {
  dir_ = dir;
  files_ = files;
  t_ = std::thread([this] { Run(); });
}

void PageReadAhead::Ask(const std::string& area) {
  {
    std::lock_guard<std::mutex> l(m_);
    want_ = area;
    ++gen_;
  }
  cv_.notify_all();
}

PageReadAhead::Stats PageReadAhead::stats() {
  std::lock_guard<std::mutex> l(m_);
  return st_;
}

void PageReadAhead::Run() {
  SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);  // low disk priority too
  std::vector<uint8_t> buf(1u << 20);
  for (;;) {
    std::string area;
    uint64_t gen = 0;
    {
      std::unique_lock<std::mutex> l(m_);
      cv_.wait(l, [&] { return quit_ || gen_ != done_gen_; });
      if (quit_) return;
      area = want_;
      gen = done_gen_ = gen_;
      Stats fresh;
      fresh.area = area;
      fresh.busy = true;
      fresh.areas = st_.areas;
      st_ = fresh;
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
    for (const std::wstring& p : files) {
      {
        std::lock_guard<std::mutex> l(m_);
        if (quit_) return;
        if (gen_ != gen) {
          dropped = true;
          break;
        }
      }
      uint64_t n = 0;
      {
        std::lock_guard<std::mutex> turn(*files_);  // the engine's open of this file would fail while ours is open
        HANDLE fh = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (fh == INVALID_HANDLE_VALUE) continue;
        DWORD got = 0;
        while (ReadFile(fh, buf.data(), static_cast<DWORD>(buf.size()), &got, nullptr) && got) n += got;
        CloseHandle(fh);
      }
      QueryPerformanceCounter(&t1);
      std::lock_guard<std::mutex> l(m_);
      ++st_.files;
      st_.bytes += n;
      st_.ms = double(t1.QuadPart - t0.QuadPart) * 1000.0 / double(f.QuadPart);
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
