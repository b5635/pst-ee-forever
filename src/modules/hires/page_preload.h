// SPDX-License-Identifier: GPL-2.0-or-later
// HD area pages read ahead ([hires] preload_pages). The map screen (CScreenWorld::ZoomToMap) draws the whole area
// zoomed out, so the engine demands every PVRZ page of the area in the same few frames, each read from disk on the
// game thread the first time (AR0208: 60 pages, 51 MB; Nexus report 2026-12-10: 5 frames of 190-520 ms). When an area
// shows, one thread reads its pages once with background I/O priority, so the engine's own reads later come from the
// Windows file cache. The engine opens a file exclusively: one page at a time, under the engine's file mutex.
// Reading alone left most of it (AR0208 2026-12-10: 28 frames of ~50-110 ms): CResPVR::Demand inflates every page
// on the game thread (2 MB of DXT1 each, ~6 ms) before it uploads it. So the thread also inflates each page and keeps
// it until the engine asks: the engine's CUtil::Uncompress call in CResPVR::Demand is redirected
// (engine::InstallPageInflate), and a zlib stream we have ready is copied instead of inflated (Take). A page is
// matched by its own bytes (PageKey), so what the engine shows is always the file it loaded. Files and memory only:
// no engine objects, no GL; what the engine loads and when, and its upload, stay the engine's.
#pragma once
#include <algorithm>
#include <condition_variable>
#include <deque>
#include <memory>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "core/gameres.h"

#include "platform/abi.h"

namespace pstf::hires {

// The page names of a tileset: the TIS resref's first letter and its last four (AR0208 -> A0208, pages A020800..);
// the engine's PVRZ naming for TIS v2 (iesdp TIS v2). "" when the name does not have that form.
inline std::string PagePrefix(const std::string& tis) {
  if (tis.size() != 6) return "";
  for (size_t i = 2; i < 6; ++i)
    if (tis[i] < '0' || tis[i] > '9') return "";
  return std::string(1, tis[0]) + tis.substr(2);
}

// Who a zlib stream is: its length, its first 8 bytes and its Adler-32 trailer (the checksum of the decoded page).
// 0 for a stream too short to have both. Take also compares 16 bytes from its middle.
inline uint64_t PageKey(const uint8_t* z, size_t n) {
  if (!z || n < 32) return 0;
  uint64_t head = 0;
  uint32_t adler = 0;
  std::memcpy(&head, z, 8);
  std::memcpy(&adler, z + n - 4, 4);
  uint64_t k = (uint64_t(adler) << 32) ^ uint64_t(n) ^ (head * 0x9E3779B97F4A7C15ull);
  return k ? k : 1;
}

// Decoded pages held at most (AR1900, the largest: 98 pages, 196 MB). Pages past it are only read.
constexpr uint64_t kPageHoldBytes = 256ull << 20;
// Warm pages (the game's own UI pictures, read from override or the BIFs): held at most, kept across areas.
// 128 MB is about 160 of the list's 400, and the cards and pictures of a first fight came after them (20 to 30 ms on the
// frame that showed them): with RAM to spare more are held. free_mb 0 = not known.
inline uint64_t WarmHoldBytes(int free_mb) { return uint64_t(std::clamp(free_mb / 32, 128, 384)) << 20; }

// The warm list (pst_forever\cache\pvrz_warm.txt): the PVRZ pages the engine loaded last time, apart from area pages
// (A + six digits): screens, the fight HUD, the world's bottom bar (2026-12-10: each screen's first open inflated 15-44
// of them on the game thread, 18-35 ms). seen = this session's, in order; old = the file's. This session's first, then
// the old ones it did not see, at most max names. Pure.
inline bool IsAreaPage(const std::string& name) {
  if (name.size() != 7 || (name[0] != 'A' && name[0] != 'a')) return false;
  for (size_t i = 1; i < 7; ++i)
    if (name[i] < '0' || name[i] > '9') return false;
  return true;
}
inline std::vector<std::string> MergeWarmList(const std::vector<std::string>& seen, const std::vector<std::string>& old,
                                              size_t max) {
  std::vector<std::string> out;
  std::unordered_set<std::string> have;
  for (const auto* list : {&seen, &old})
    for (const std::string& n : *list) {
      if (out.size() >= max) return out;
      if (n.empty() || IsAreaPage(n) || !have.insert(n).second) continue;
      out.push_back(n);
    }
  return out;
}

// Hurry's queue change: the area pages after `name` go to the front, in order; the others keep theirs. Returns how many
// moved up. With none after it the queue must stay as it is: the jobs were once moved out and not put back, and the
// threads inflated empty files (crash at Torment.exe+5F098E on entering AR0201 after its last page, 2026-12-22). Pure.
template <class Job>
int MoveLaterPagesUp(std::deque<Job>& jobs, const std::string& name) {
  const auto later = [&](const Job& j) {
    return !j.warm && j.name.size() == name.size() && j.name.compare(0, 5, name, 0, 5) == 0 && j.name > name;
  };
  const auto end = std::stable_partition(jobs.begin(), jobs.end(), later);
  std::sort(jobs.begin(), end, [](const Job& a, const Job& b) { return a.name < b.name; });
  return static_cast<int>(end - jobs.begin());
}

// The page names of a picture (MOS V2: blocks of 28 bytes, each starting with its page number), each once. Empty for anything
// else. Pure.
inline std::vector<std::string> MosPages(const std::vector<uint8_t>& mos) {
  std::vector<std::string> out;
  if (mos.size() < 24 || std::memcmp(mos.data(), "MOS V2  ", 8) != 0) return out;
  uint32_t n = 0, at = 0;
  std::memcpy(&n, mos.data() + 16, 4);
  std::memcpy(&at, mos.data() + 20, 4);
  for (uint64_t i = 0; i < n && at + (i + 1) * 28 <= mos.size(); ++i) {
    uint32_t page = 0;
    std::memcpy(&page, mos.data() + at + i * 28, 4);
    if (page > 99999) return {};
    std::string name = std::to_string(page);
    name = "MOS" + std::string(name.size() < 4 ? 4 - name.size() : 0, '0') + name;
    if (std::find(out.begin(), out.end(), name) == out.end()) out.push_back(name);
  }
  return out;
}

class PageReadAhead {
 public:
  ~PageReadAhead();
  // dir ends with a backslash. files = the mutex the engine holds while it opens a resource file (its opens are
  // exclusive): held here while a page is open, so neither side's open fails.
  // decode: also inflate and hold the pages (only with the engine's inflate redirected to Take).
  void Start(const std::wstring& dir, std::mutex* files, bool decode = true);
  // A newer area drops the rest of an older one, and its held pages; the same area again does nothing.
  void Ask(const std::string& area);
  // Inflates these game pages ahead (MergeWarmList), read from game_dir's override or BIFs when no area is being read,
  // else from one of extra_dirs (our override folders: HD portraits, the menu title; each ends with a backslash).
  void Warm(const std::vector<std::string>& names, const std::wstring& game_dir,
            const std::vector<std::wstring>& extra_dirs = {});
  // The pages of a picture that will show in a moment (after Warm): before the rest of the list, also when the hold is full.
  void WarmPicture(const std::string& mos);
  // The engine just inflated area page `name` itself: the pages after it come next in the queue (the first frame asks
  // for a run of pages in order, A040032 to A040047, while the threads went from 00 on).
  void Hurry(const std::string& name);
  // The inflater the threads use (default: core/inflate.h ZlibInflate). The game's own zlib (CUtil::Uncompress, a pure
  // function: no engine objects) is about twice as fast: 6-7 ms a page against 13-17. fn(dst, &dst_len, src, src_len) -> 0 ok.
  using InflateFn = int64_t(__fastcall*)(uint8_t*, uint32_t*, const uint8_t*, uint32_t);
  // The game's is not callable before the game runs: it allocates from Torment.exe's C runtime heap, and these threads
  // start while the DLL loads, before that heap is made (faults in ntdll RtlAllocateHeap, 2026-12-23). So with it set,
  // nothing is inflated until EngineReady (the engine's first file load or main-loop tick); pages are still read.
  void SetInflater(InflateFn fn) {
    inflate_ = fn;
    ready_ = fn == nullptr;
  }
  void EngineReady();
  void SetWarmHold(uint64_t bytes) { warm_hold_ = bytes; }  // before Warm

  // Game thread, in place of the engine's inflate of the zlib stream z (n bytes) into dst (cap bytes): true = a page
  // decoded ahead was copied there (*got = its size) and let go. False = the engine inflates it; Missed then tells the
  // reader that the engine has that page, so it is not decoded (or held) for nothing.
  bool Take(const uint8_t* z, uint32_t n, uint8_t* dst, uint32_t cap, uint32_t* got);
  void Missed(const uint8_t* z, uint32_t n);

  struct Stats {
    std::string area;        // the last area asked for
    int files = 0, total = 0;  // its pages read so far, of all its pages
    uint64_t bytes = 0;
    double ms = 0;           // time it took (so far)
    bool busy = false, dropped = false;  // dropped: a newer area came first
    int areas = 0;           // areas read to the end (the game thread logs each)
    int decoded = 0;         // its pages inflated ahead
    int skipped = 0;         // its pages not inflated: the engine had them already, or the hold was full
    int served = 0;          // pages the engine took from us (all areas)
    int engine_inflates = 0; // pages the engine inflated itself (all areas)
    uint64_t held = 0;       // decoded bytes held now
    int workers = 0;         // inflate threads
    int warm_listed = 0, warm_read = 0, warm_decoded = 0, warm_served = 0;  // warm pages: asked, found, inflated, taken
    int hurried = 0;         // area pages moved up the queue after an engine miss
    int last_misses = 0;     // engine misses with no later page queued while other jobs waited (crash of 2026-12-22)
    uint64_t warm_held = 0;
  };
  Stats stats();

 private:
  void Run();
  void Work();
  void WarmOne(const std::string& name, bool soon = false);
  std::vector<uint8_t> ReadGame(const std::string& name, uint16_t type, const wchar_t* ext);
  std::unique_ptr<GameRes> res_;  // the reader thread's own (its caches are not shared)
  struct Job {
    uint64_t key = 0, gen = 0;
    uint32_t want = 0;
    bool warm = false;
    std::string name;  // area jobs: the page's file name, upper case, no extension
    std::vector<uint8_t> file;
  };
  struct Held {
    uint32_t n = 0;           // zlib stream length
    uint8_t head[8] = {}, mid[16] = {}, tail[4] = {};  // what Take compares besides the key
    std::vector<uint8_t> data;
  };
  std::wstring dir_;
  std::mutex* files_ = nullptr;
  bool decode_ = true;
  InflateFn inflate_ = nullptr;
  bool ready_ = true;  // may inflate_ be called (EngineReady)
  bool Inflate(const std::vector<uint8_t>& file, uint32_t want, std::vector<uint8_t>* out);
  std::mutex m_;
  std::condition_variable cv_;
  std::string want_;
  uint64_t gen_ = 0, done_gen_ = 0;
  bool quit_ = false;
  Stats st_;
  std::unordered_map<uint64_t, Held> held_;  // by PageKey
  std::unordered_map<uint64_t, Held> warm_;  // warm pages, by PageKey: not dropped by a new area
  std::deque<std::string> warm_names_, pictures_;
  uint64_t warm_hold_ = WarmHoldBytes(0);
  std::wstring game_dir_;
  std::vector<std::wstring> extra_dirs_;
  bool TakeFrom(std::unordered_map<uint64_t, Held>& from, uint64_t k, const uint8_t* z, uint32_t n, uint32_t cap,
                std::vector<uint8_t>* data);
  // Inflating is spread over a few threads (an area's first frame asks for 20-60 pages 100-300 ms after its TIS loads;
  // one thread did 13-17 ms a page). A page not ready yet is inflated by the engine itself: waiting for one being
  // inflated was slower (up to 23 ms against the engine's 6-10, 2026-12-10).
  std::deque<Job> jobs_;
  std::unordered_set<uint64_t> inflight_;  // queued or being inflated
  uint64_t inflight_bytes_ = 0;
  int pending_ = 0;  // jobs of the current area not finished
  std::condition_variable work_, done_;  // a job for the workers; a job finished (the area's end)
  std::vector<std::thread> workers_;
  // The last kEngineHas pages the engine decoded (taken from us or inflated itself): its texture cache holds 128, so
  // these are on the GPU already and are not decoded again (a page it let go of since is: going back to an area).
  static constexpr size_t kEngineHas = 128;
  std::unordered_set<uint64_t> engine_has_;
  std::deque<uint64_t> engine_order_;
  void EngineHas(uint64_t k);
  std::thread t_;
};

}  // namespace pstf::hires
