// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/hires/hires_module.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <unordered_set>
#include <vector>

#include "core/log.h"
#include "core/tick.h"
#include "engine/combat.h"
#include "engine/gl_world.h"
#include "engine/hires_tiles.h"
#include "engine/lua.h"
#include "modules/dev/lua_bridge.h"
#include "modules/hires/hires_sprites.h"
#include "core/bg_loads.h"
#include "core/sysmem.h"
#include "modules/hires/page_preload.h"
#include "platform/files.h"
#include "platform/platform.h"

namespace pstf::hires {
namespace {

// PSTF_HiresState() -> "folder=1 tiles=1 calls=.. hd=.. fallback=.. scale=4".
int __cdecl LuaState(engine::LuaState* L) {
  const auto s = engine::HiresTileState();
  char b[200];
  std::snprintf(b, sizeof b, "folder=%d tiles=%d calls=%llu hd=%llu black=%llu fallback=%llu scale=%d",
                s.folder ? 1 : 0, s.tiles ? 1 : 0, static_cast<unsigned long long>(s.calls),
                static_cast<unsigned long long>(s.hd), static_cast<unsigned long long>(s.black),
                static_cast<unsigned long long>(s.fallback), s.last_scale);
  Log("lua: PSTF_HiresState -> %s", b);
  engine::LuaPushString(L, b);
  return 1;
}

int CountFiles(const std::wstring& dir, const wchar_t* ext) { return static_cast<int>(plat::FileNames(dir, L"", ext).size()); }

PageReadAhead& Pages() {
  static PageReadAhead* p = new PageReadAhead();  // never destroyed: its thread lives as long as the game
  return *p;
}
bool g_pages_on = false;

// The warm list: the game's own PVRZ pages the engine loaded this session (not area pages), written to
// pst_forever\cache\pvrz_warm.txt and inflated ahead at the next start (page_preload.h MergeWarmList).
constexpr size_t kWarmMax = 400;
std::vector<std::string> g_warm_seen, g_warm_old;
std::unordered_set<std::string> g_warm_have;
bool g_warm_dirty = false;

std::wstring GameDir() { return plat::GameDir().wstring(); }
std::wstring WarmFile() { return GameDir() + L"\\pst_forever\\cache\\pvrz_warm.txt"; }

// Our own pictures and sounds (override\\PF*), read once on a thread: the first open of a file takes 3 to 5 ms (the virus
// scanner looks at it), and a first fight opened a dozen of them on the frames that showed them. Windows keeps them after that.
void ReadOwnFilesOnce() {
  static BackgroundLoads* jobs = new BackgroundLoads(1);  // never destroyed: its thread lives as long as the game
  const std::wstring dir = GameDir() + L"\\override\\";
  size_t n = 0;
  for (const wchar_t* ext : {L".BAM", L".WAV", L".MOS"})
    for (const std::wstring& name : plat::FileNames(dir, L"PF", ext)) {
      ++n;
      jobs->Ask(std::string(name.begin(), name.end()), [path = dir + name](std::vector<uint8_t>*, uint64_t*) {
        std::lock_guard<std::mutex> turn(engine::EngineFileMutex());  // one file at a time, taking turns with the engine
        plat::ReadWhole(plat::Local(path), size_t(16) << 20);
        return false;  // nothing to hand over
      });
    }
  Log("hires: pages: %zu of the mod's own pictures and sounds are read once ahead", n);
}

std::vector<std::string> ReadWarmList() {
  std::vector<std::string> out;
  std::ifstream f(plat::Local(WarmFile()));
  if (!f) f.open(plat::Local(GameDir() + L"\\pst_forever\\assets\\pvrz_warm.txt"));  // a fresh install: the one we ship (data/)
  std::string line;
  while (std::getline(f, line) && out.size() < kWarmMax) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    if (!line.empty() && line[0] != '#' && line.size() <= 8) out.push_back(line);
  }
  return out;
}

void WriteWarmList() {
  const std::vector<std::string> list = MergeWarmList(g_warm_seen, g_warm_old, kWarmMax);
  plat::MakeDirs(GameDir() + L"\\pst_forever\\cache");
  const std::wstring tmp = WarmFile() + L".tmp";
  {
    std::ofstream f(plat::Local(tmp), std::ios::trunc);
    f << "# PVRZ pages the game loaded lately (not area pages): inflated ahead at the start. Safe to delete.\n";
    for (const std::string& n : list) f << n << "\n";
    if (!f) return;
  }
  plat::Rename(tmp, WarmFile());
}

// Twice a second: a new area shown -> its HD pages are read ahead; a finished read is logged here (game thread).
void PagesTick(uint64_t) {
  static const bool ready = (Pages().EngineReady(), true);
  (void)ready;
  static uint32_t next = 0;
  static std::string last;
  static int logged = 0;
  const uint32_t now = plat::Ticks32();
  if (static_cast<int32_t>(now - next) < 0) return;
  next = now + 500;
  const std::string wed = engine::AreaWed(engine::VisibleAreaKey());
  if (!wed.empty() && wed != last) {
    last = wed;
    Pages().Ask(wed);  // nothing new when its TIS load asked already (OnFileLoad)
  }
  static uint32_t next_write = 0;
  if (g_warm_dirty && static_cast<int32_t>(now - next_write) >= 0) {  // at most every 5 s (a small file), game thread
    next_write = now + 5000;
    g_warm_dirty = false;
    WriteWarmList();
  }
  const PageReadAhead::Stats s = Pages().stats();
  static int warm_logged = -1;
  if (s.warm_listed && s.warm_read >= s.warm_listed && warm_logged < 0) {
    warm_logged = s.warm_decoded;
    Log("hires: pages: %d of the %d game pages on the warm list read, %d inflated ahead (%.0f MB held)", s.warm_read,
        s.warm_listed, s.warm_decoded, double(s.warm_held) / 1048576.0);
  }
  if (!s.busy && s.areas + (s.dropped ? 1 : 0) > logged) {
    logged = s.areas + (s.dropped ? 1 : 0);
    if (s.total > 0)
      Log("hires: pages: %s: %d of %d HD tile pages (%.1f MB) read ahead in %.0f ms, %d decoded and held (%.0f MB), %d "
          "not (the engine had them, or the hold was full)%s", s.area.c_str(), s.files, s.total,
          double(s.bytes) / 1048576.0, s.ms, s.decoded, double(s.held) / 1048576.0, s.skipped,
          s.dropped ? ", the rest dropped: another area came first" : "");
  }
}

// The engine starts loading an area: its TIS is one of the first files (CInfinity::AttachWED). The pages are read and
// inflated while the engine loads the rest, so the first frames find them ready. Game thread.
constexpr int kResTis = 0x3EB;
char g_last_pvrz[9] = {};  // the PVRZ the engine loaded last (its inflate follows at once): names a miss
void OnFileLoad(const char* name, int type) {
  static const bool ready = (Pages().EngineReady(), true);  // the engine's own code runs: its C runtime is up
  (void)ready;
  static const bool trace = plat::EnvVar("PSTF_FILE_LOG").rfind("1", 0) == 0;
  if (trace) Log("file: the engine loads %.8s type 0x%X", name, type);  // env PSTF_FILE_LOG=1: when each loose file loads
  if (type == 0x404) {  // a PVRZ page: the game's own ones go on the warm list
    char n[9] = {};
    for (int i = 0; i < 8 && name[i]; ++i) n[i] = char(toupper(static_cast<unsigned char>(name[i])));
    memcpy(g_last_pvrz, n, sizeof n);
    if (!IsAreaPage(n) && g_warm_have.insert(n).second) {
      g_warm_seen.push_back(n);
      g_warm_dirty = true;
    }
    return;
  }
  if (type != kResTis) return;
  char up[9] = {};
  for (int i = 0; i < 8 && name[i]; ++i) up[i] = char(toupper(static_cast<unsigned char>(name[i])));
  if (PagePrefix(up).empty()) return;
  if (Pages().stats().area != up) Log("hires: pages: %s is loading (its TIS): pages read ahead from now", up);
  Pages().Ask(up);
}

// PSTF_HiresPages() -> on, area, pages read, its pages, MB, ms, busy, areas read to the end, engine file loads, loads
// that waited for the reader, longest wait ms, pages decoded ahead (this area), pages not, pages the engine took from
// us (all), pages the engine inflated itself (all), MB held now, the engine's longest own inflate ms,
// engine misses with no later page queued while other jobs waited.
int __cdecl LuaPages(engine::LuaState* L) {
  const PageReadAhead::Stats s = g_pages_on ? Pages().stats() : PageReadAhead::Stats{};
  engine::LuaPushNumber(L, g_pages_on ? 1 : 0);
  engine::LuaPushString(L, s.area.c_str());
  engine::LuaPushNumber(L, s.files);
  engine::LuaPushNumber(L, s.total);
  engine::LuaPushNumber(L, double(s.bytes) / 1048576.0);
  engine::LuaPushNumber(L, s.ms);
  engine::LuaPushNumber(L, s.busy ? 1 : 0);
  engine::LuaPushNumber(L, s.areas);
  const engine::FileTurnStats t = engine::FileTurnState();
  engine::LuaPushNumber(L, double(t.engine_loads));
  engine::LuaPushNumber(L, double(t.waits));
  engine::LuaPushNumber(L, t.wait_ms_max);
  const engine::PageInflateStats d = engine::PageInflateState();
  engine::LuaPushNumber(L, s.decoded);
  engine::LuaPushNumber(L, s.skipped);
  engine::LuaPushNumber(L, s.served);
  engine::LuaPushNumber(L, s.engine_inflates);
  engine::LuaPushNumber(L, double(s.held) / 1048576.0);
  engine::LuaPushNumber(L, d.engine_ms_max);
  engine::LuaPushNumber(L, s.last_misses);
  Log("lua: PSTF_HiresPages -> on %d, %s: %d of %d pages, %.1f MB, %.0f ms, busy %d, areas %d; engine file loads %llu, "
      "%llu waited for the reader (longest %.1f ms); %d decoded ahead on %d threads, %d not, %.0f MB held; CResPVR inflates "
      "%llu: %d copied from ours (%.1f ms in all), %d by the engine (%d pages hurried after a miss; warm: %d listed, %d "
      "read, %d inflated, %d taken) "
      "(%.1f ms in all, longest %.1f ms)", g_pages_on ? 1 : 0,
      s.area.c_str(), s.files, s.total, double(s.bytes) / 1048576.0, s.ms, s.busy ? 1 : 0, s.areas,
      static_cast<unsigned long long>(t.engine_loads), static_cast<unsigned long long>(t.waits), t.wait_ms_max,
      s.decoded, s.workers, s.skipped, double(s.held) / 1048576.0, static_cast<unsigned long long>(d.calls), s.served,
      d.take_ms, s.engine_inflates, s.hurried, s.warm_listed, s.warm_read, s.warm_decoded, s.warm_served, d.engine_ms,
      d.engine_ms_max);
  return 18;
}

std::wstring HiresDir() { return GameDir() + L"\\pst_forever\\assets\\hires\\"; }

// Paperdolls, character sheet portraits and the bottom bar's faces: bigger MOS / BAM V2 files with the same names
// (tools/hires/portraits.py). The engine stretches all three into their UI rectangle (lin drawItem: CVidDrawable::Render and
// CVidCell::Render with flag 0x8000; win 1404AE2E0, 1404AE640), so the folder is all they need.
void InstallPortraits(const IniMap& ini) {
  if (!IniBool(ini, "hires.portraits", false)) {
    Log("hires: HD portraits disabled in ini");
    return;
  }
  const std::wstring dir = HiresDir() + L"portraits\\";
  const int mos = CountFiles(dir, L".MOS"), bam = CountFiles(dir, L".BAM");
  if (mos + bam == 0) {
    Log("hires: no HD portraits in pst_forever\\assets\\hires\\portraits; HD portraits off");
    return;
  }
  if (!engine::InstallHiresFolder("pstf_portraits", "install:/pst_forever/assets/hires/portraits")) return;
  Log("hires: HD portraits on: %d pictures, %d animated faces", mos, bam);
}

}  // namespace

void InstallHires(const IniMap& file) {
  dev::AddLuaFunction("PSTF_HiresPages", &LuaPages);
  dev::AddLuaFunction("PSTF_HiresState", &LuaState);
  IniMap ini = file;
  bool live = true;
  // One run without any HD art: tools\launch.ps1 -NoHires.
  if (plat::EnvVar("PSTF_HIRES").rfind("0", 0) == 0) {
    for (const char* key : {"hires.areas", "hires.portraits", "hires.sprites", "hires.effects", "hires.animations"}) ini[key] = "0";
    live = false;
    Log("hires: PSTF_HIRES=0, all HD art off for this run");
  }
  InstallHiresSprites(ini, live);
  InstallPortraits(ini);
  if (!IniBool(ini, "hires.areas", false)) {
    Log("hires: HD areas disabled in ini");
    return;
  }
  const std::wstring dir = HiresDir();
  const int tis = CountFiles(dir, L".TIS"), pvrz = CountFiles(dir, L".PVRZ");
  if (tis == 0) {
    Log("hires: no HD areas in pst_forever\\assets\\hires (no .TIS); HD areas off");
    return;
  }
  // Tiles first: an HD TIS the engine loads but draws with 64-texel UVs would show a quarter of each tile.
  if (!engine::InstallHiresTiles()) {
    Log("hires: tile hook failed; HD areas off");
    return;
  }
  if (!engine::InstallHiresFolder("pstf_hires", "install:/pst_forever/assets/hires")) return;
  Log("hires: HD areas on: %d TIS, %d PVRZ pages in pst_forever\\assets\\hires", tis, pvrz);
  if (!IniBool(ini, "hires.preload_pages", true)) {
    Log("hires: preload_pages 0: an area's HD pages load from disk when the engine first draws them (the map: all at once)");
    return;
  }
  if (!engine::InstallFileTurns()) {
    Log("hires: dimmServiceFromFile differs from the manifest; preload_pages off (the engine opens files exclusively)");
    return;
  }
  const bool inflate = engine::InstallPageInflate(
      [](const uint8_t* z, uint32_t n, uint8_t* dst, uint32_t cap, uint32_t* got) {
        return Pages().Take(z, n, dst, cap, got);
      },
      [](const uint8_t* z, uint32_t n) {
        Pages().Missed(z, n);
        static int logged = 0;  // which pages the engine still inflates itself, and why we had none ready
        if (logged < 120 && g_last_pvrz[0]) {
          ++logged;
          const PageReadAhead::Stats s = Pages().stats();
          Log("hires: pages: the engine inflates %s itself (%s; reader %s %d of %d)", g_last_pvrz,
              IsAreaPage(g_last_pvrz) ? "an area page not inflated yet" : "a game page not on the warm list or not read yet",
              s.area.c_str(), s.files, s.total);
        }
        if (IsAreaPage(g_last_pvrz)) Pages().Hurry(g_last_pvrz);
        g_last_pvrz[0] = 0;
      });
  if (inflate) Pages().SetInflater(engine::EngineUncompress());
  Pages().Start(dir, &engine::EngineFileMutex(), inflate);
  ReadOwnFilesOnce();
  engine::AddFileLoadListener(&OnFileLoad);
  if (inflate) {
    g_warm_old = ReadWarmList();
    const std::wstring a = GameDir() + L"\\pst_forever\\assets\\";
    Pages().SetWarmHold(WarmHoldBytes(sysmem::ReadRam().free_mb));
    Pages().Warm(g_warm_old, GameDir(), {a + L"hires\\portraits\\", a + L"menu\\", a + L"hires\\"});
    Log("hires: pages: %zu game pages on the warm list (pst_forever\\cache\\pvrz_warm.txt, else the shipped "
        "assets\\pvrz_warm.txt): inflated ahead from now",
        g_warm_old.size());
    // Test probe: a slow start of the DLL, so the threads get to work before the game's C runtime is up (tools\mp\test_start.ps1).
    if (const std::string slow = plat::EnvVar("PSTF_START_SLOW_MS"); !slow.empty())
      std::this_thread::sleep_for(std::chrono::milliseconds(std::min(atoi(slow.c_str()), 5000)));
  }
  g_pages_on = AddTickHandler(&PagesTick, "hires pages");
  Log("hires: preload_pages: each area's HD tile pages are read ahead when it shows (for the map screen)%s",
      inflate ? " and inflated ahead (CResPVR::Demand copies them)"
              : "; CResPVR::Demand's inflate differs from the manifest: the engine inflates them itself");
}

void PictureSoon(const std::string& mos) {
  if (g_pages_on) Pages().WarmPicture(mos);
}

}  // namespace pstf::hires
