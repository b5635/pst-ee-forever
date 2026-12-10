// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/hires/hires_module.h"

#include <windows.h>

#include <cstdio>

#include "core/log.h"
#include "core/tick.h"
#include "engine/combat.h"
#include "engine/gl_world.h"
#include "engine/hires_tiles.h"
#include "engine/lua.h"
#include "modules/dev/lua_bridge.h"
#include "modules/hires/hires_sprites.h"
#include "modules/hires/page_preload.h"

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

int CountFiles(const std::wstring& dir, const wchar_t* pattern) {
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW((dir + pattern).c_str(), &fd);
  if (h == INVALID_HANDLE_VALUE) return 0;
  int n = 0;
  do ++n;
  while (FindNextFileW(h, &fd));
  FindClose(h);
  return n;
}

PageReadAhead& Pages() {
  static PageReadAhead* p = new PageReadAhead();  // never destroyed: its thread lives as long as the game
  return *p;
}
bool g_pages_on = false;

// Twice a second: a new area shown -> its HD pages are read ahead; a finished read is logged here (game thread).
void PagesTick(uint64_t) {
  static DWORD next = 0;
  static std::string last;
  static int logged = 0;
  const DWORD now = GetTickCount();
  if (static_cast<int32_t>(now - next) < 0) return;
  next = now + 500;
  const std::string wed = engine::AreaWed(engine::VisibleAreaKey());
  if (!wed.empty() && wed != last) {
    last = wed;
    Pages().Ask(wed);
  }
  const PageReadAhead::Stats s = Pages().stats();
  if (!s.busy && s.areas + (s.dropped ? 1 : 0) > logged) {
    logged = s.areas + (s.dropped ? 1 : 0);
    if (s.total > 0)
      Log("hires: pages: %s: %d of %d HD tile pages (%.1f MB) read ahead in %.0f ms%s", s.area.c_str(), s.files, s.total,
          double(s.bytes) / 1048576.0, s.ms, s.dropped ? ", the rest dropped: another area came first" : "");
  }
}

// PSTF_HiresPages() -> on, area, pages read, its pages, MB, ms, busy, areas read to the end, engine file loads, loads
// that waited for the reader, longest wait ms.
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
  Log("lua: PSTF_HiresPages -> on %d, %s: %d of %d pages, %.1f MB, %.0f ms, busy %d, areas %d; engine file loads %llu, "
      "%llu waited for the reader (longest %.1f ms)", g_pages_on ? 1 : 0, s.area.c_str(), s.files, s.total,
      double(s.bytes) / 1048576.0, s.ms, s.busy ? 1 : 0, s.areas, static_cast<unsigned long long>(t.engine_loads),
      static_cast<unsigned long long>(t.waits), t.wait_ms_max);
  return 11;
}

std::wstring HiresDir() {
  wchar_t exe[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  const std::wstring game(exe);
  return game.substr(0, game.find_last_of(L"\\/") + 1) + L"pst_forever\\assets\\hires\\";
}

// Paperdolls, character sheet portraits and the bottom bar's faces: bigger MOS / BAM V2 files with the same names
// (tools/hires/portraits.py). The engine stretches all three into their UI rectangle (lin drawItem: CVidDrawable::Render and
// CVidCell::Render with flag 0x8000; win 1404AE2E0, 1404AE640), so the folder is all they need.
void InstallPortraits(const IniMap& ini) {
  if (!IniBool(ini, "hires.portraits", false)) {
    Log("hires: HD portraits disabled in ini");
    return;
  }
  const std::wstring dir = HiresDir() + L"portraits\\";
  const int mos = CountFiles(dir, L"*.MOS"), bam = CountFiles(dir, L"*.BAM");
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
  // One run without any HD art: tools\launch.ps1 -NoHires.
  char env[8] = {};
  if (GetEnvironmentVariableA("PSTF_HIRES", env, sizeof env) && env[0] == '0') {
    for (const char* key : {"hires.areas", "hires.portraits", "hires.sprites", "hires.effects", "hires.animations"}) ini[key] = "0";
    Log("hires: PSTF_HIRES=0, all HD art off for this run");
  }
  InstallHiresSprites(ini);
  InstallPortraits(ini);
  if (!IniBool(ini, "hires.areas", false)) {
    Log("hires: HD areas disabled in ini");
    return;
  }
  const std::wstring dir = HiresDir();
  const int tis = CountFiles(dir, L"*.TIS"), pvrz = CountFiles(dir, L"*.PVRZ");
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
  Pages().Start(dir, &engine::EngineFileMutex());
  g_pages_on = AddTickHandler(&PagesTick, "hires pages");
  Log("hires: preload_pages: each area's HD tile pages are read ahead when it shows (for the map screen)");
}

}  // namespace pstf::hires
