// SPDX-License-Identifier: GPL-2.0-or-later
#include "config_model.h"

#include <shlobj.h>
#include <tlhelp32.h>

#include <algorithm>
#include <fstream>
#include <sstream>

#include "core/ini.h"
#include "core/lua_locate.h"
#include "core/options_catalog.h"
#include "platform/files.h"

namespace cfg {

using namespace pstf;

constexpr int kResTemplate = 101;


const LuaOption kLuaOptions[] = {
    {"Program Options", "Disable Cosmetic Attacks", "1", "0", T::win_lua_cosmetic},
    {"Game Options", "Always Run", "1", "0", T::win_lua_run},
    {"Game Options", "Allow Spacebar In Dialog", "0", "0", T::win_lua_spacebar},
    {"Game Options", "Disable Foot Steps During Combat", "0", "1", T::win_lua_footsteps},
};
const size_t kLuaOptionCount = sizeof(kLuaOptions) / sizeof(kLuaOptions[0]);

std::wstring g_game, g_ini, g_lua;
std::string g_tmpl, g_user_ini_text, g_lua_text;
bool g_lua_found = false;
std::vector<Row> g_rows;
bool g_wasd_want = false;
Install g_inst;

std::wstring W(std::string_view s) {
  if (s.empty()) return {};
  int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
  std::wstring w(n, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
  return w;
}
std::string U8(std::wstring_view w) {
  if (w.empty()) return {};
  int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
  std::string s(n, '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
  return s;
}
bool ReadText(const std::wstring& path, std::string* out) {
  std::ifstream f(pstf::plat::Local(path), std::ios::binary);
  if (!f) return false;
  std::stringstream ss;
  ss << f.rdbuf();
  *out = ss.str();
  return true;
}
bool WriteFileAtomic(const std::wstring& path, const std::string& text) {
  const std::wstring tmp = path + L".tmp";
  {
    std::ofstream f(pstf::plat::Local(tmp), std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(text.data(), static_cast<std::streamsize>(text.size()));
    if (!f) return false;
  }
  return MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

bool LoadTemplate() {
  HRSRC res = FindResourceW(nullptr, MAKEINTRESOURCEW(kResTemplate), RT_RCDATA);
  if (!res) return false;
  HGLOBAL h = LoadResource(nullptr, res);
  const char* p = static_cast<const char*>(LockResource(h));
  if (!p) return false;
  g_tmpl.assign(p, SizeofResource(nullptr, res));
  return true;
}

std::wstring ExeDir() {
  wchar_t buf[MAX_PATH];
  DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
  std::wstring s(buf, n);
  return s.substr(0, s.find_last_of(L"\\/"));
}

static std::wstring Env(const wchar_t* name) {
  wchar_t buf[2048];
  const DWORD n = GetEnvironmentVariableW(name, buf, 2048);
  return n > 0 && n < 2048 ? std::wstring(buf, n) : L"";
}
static bool FileExists(const std::wstring& p) {
  const DWORD a = GetFileAttributesW(p.c_str());
  return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring FindBaldurLua() {
  pstf::LuaLocateInput in;
  PWSTR docs = nullptr;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &docs))) in.documents = docs;
  CoTaskMemFree(docs);
  in.env_override = Env(L"PSTF_BALDUR_LUA");
  in.saved = W(UiGet("baldur_lua", ""));
  in.game_dir = g_game;
#ifndef _WIN32
  in.native = true;
#endif
  HMODULE nt = GetModuleHandleW(L"ntdll.dll");
  in.wine = nt && GetProcAddress(nt, "wine_get_version");
  if (in.wine) {
    in.compat_data = Env(L"STEAM_COMPAT_DATA_PATH");
    in.wine_prefix = Env(L"WINEPREFIX");
    in.home = Env(L"HOME");
    in.user = Env(L"USER");
  }
  const std::vector<std::wstring> c = pstf::BaldurLuaCandidates(in);
  for (const std::wstring& p : c)
    if (FileExists(p)) return p;
  if (in.wine) {  // a non-Steam game added to Steam gets its own app id: any prefix of the game's library
    const std::wstring cd = pstf::CompatDataOf(g_game);
    WIN32_FIND_DATAW fd;
    HANDLE f = cd.empty() ? INVALID_HANDLE_VALUE : FindFirstFileW((cd + L"\\*").c_str(), &fd);
    std::wstring hit;
    if (f != INVALID_HANDLE_VALUE) {
      do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
        std::vector<std::wstring> one;
        pstf::AddPrefix(&one, cd + L"\\" + fd.cFileName + L"\\pfx", in.user);
        for (const std::wstring& p : one)
          if (hit.empty() && FileExists(p)) hit = p;
      } while (hit.empty() && FindNextFileW(f, &fd));
      FindClose(f);
    }
    if (!hit.empty()) return hit;
  }
  return in.documents.empty() ? (c.empty() ? L"" : c.front()) : pstf::JoinPath(in.documents, pstf::kLuaSubPath);
}

bool UseBaldurLua(const std::wstring& path) {
#ifdef _WIN32
  const std::wstring p = pstf::LuaFileFromPick(path);
#else
  const std::wstring p = pstf::LuaFileFromPick(path, true);
#endif
  std::string text;
  if (p.empty() || !ReadText(p, &text)) return false;
  UiSet("baldur_lua", U8(p).c_str());
  g_lua = p;
  g_lua_text = text;
  g_lua_found = true;
  for (Row& r : g_rows) {
    if (r.lua_section.empty()) continue;
    r.available = true;
    r.value = r.saved = LuaProfileGet(g_lua_text, r.lua_section, r.key, r.unset);
  }
  g_wasd_want = WasdApplied();
  return true;
}

bool GameRunning() {
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap == INVALID_HANDLE_VALUE) return false;
  PROCESSENTRY32W pe{sizeof(pe)};
  bool found = false;
  for (BOOL ok = Process32FirstW(snap, &pe); ok && !found; ok = Process32NextW(snap, &pe))
    found = _wcsicmp(pe.szExeFile, kGameExe) == 0;
  CloseHandle(snap);
  return found;
}

bool WasdApplied() { return g_lua_found && KeymapApplied(g_lua_text, RecommendedKeymap()); }

void LoadModel() {
  g_rows.clear();
  g_lua_found = ReadText(g_lua, &g_lua_text);
  for (size_t i = 0; i < kLuaOptionCount; ++i) {
    const LuaOption& o = kLuaOptions[i];
    Row r;
    r.section = "game";
    r.key = o.key;
    r.lua_section = o.section;
    r.help = Tx(o.help);
    r.kind = IniKind::Bool;
    r.def = o.recommended;
    r.unset = o.unset;
    r.available = g_lua_found;
    r.value = r.saved = g_lua_found ? LuaProfileGet(g_lua_text, o.section, o.key, o.unset) : o.unset;
    g_rows.push_back(r);
  }
  g_user_ini_text.clear();
  ReadText(g_ini, &g_user_ini_text);
  const IniMap user = UpgradeValues(ParseIni(g_user_ini_text), g_tmpl);
  const std::vector<IniEntry> entries = ParseIniEntries(g_tmpl);
  for (size_t i = 0; i < entries.size(); ++i) {
    const IniEntry& e = entries[i];
    Row r;
    r.section = e.section;
    r.key = e.key;
    r.help = LocalizedIniHelp(entries, i);
    r.kind = e.kind;
    r.def = e.value;
    auto it = user.find(e.Id());
    r.value = r.saved = it != user.end() ? it->second : e.value;
    g_rows.push_back(r);
  }
  g_wasd_want = WasdApplied();
}

bool Dirty() {
  for (const Row& r : g_rows)
    if (r.value != r.saved) return true;
  return g_lua_found && g_wasd_want != WasdApplied();
}

bool ApplyKeymapToLua(std::wstring* err) {
  const std::string lua = ApplyKeymap(g_lua_text, RecommendedKeymap());
  if (lua == g_lua_text) return true;
  CopyFileW(g_lua.c_str(), (g_lua + L".bak").c_str(), FALSE);
  if (!WriteFileAtomic(g_lua, lua)) {
    *err = L"Could not write " + g_lua;
    return false;
  }
  g_lua_text = lua;
  return true;
}

// Back to the engine's own bindings for the keys we move.
static bool RevertKeymapInLua(std::wstring* err) {
  std::string lua = g_lua_text;
  for (const KeyBinding& b : RecommendedKeymap()) lua = LuaProfileSet(lua, b.section, b.key, std::to_string(b.engine_default));
  if (lua == g_lua_text) return true;
  CopyFileW(g_lua.c_str(), (g_lua + L".bak").c_str(), FALSE);
  if (!WriteFileAtomic(g_lua, lua)) {
    *err = L"Could not write " + g_lua;
    return false;
  }
  g_lua_text = lua;
  return true;
}

bool SaveModel(std::wstring* err) {
  IniMap values = UpgradeValues(ParseIni(g_user_ini_text), g_tmpl);  // keeps keys this build does not know
  bool ini_dirty = g_user_ini_text.empty();
  for (const Row& r : g_rows) {
    if (!r.lua_section.empty()) continue;
    values[r.section + "." + r.key] = r.value;
    ini_dirty |= r.value != r.saved;
  }
  const std::string merged = MergeIni(g_tmpl, values);
  if (ini_dirty || merged != g_user_ini_text) {
    CreateDirectoryW((g_game + L"\\pst_forever").c_str(), nullptr);
    if (!g_user_ini_text.empty()) CopyFileW(g_ini.c_str(), (g_ini + L".bak").c_str(), FALSE);
    if (!WriteFileAtomic(g_ini, merged)) {
      *err = L"Could not write " + g_ini;
      return false;
    }
    g_user_ini_text = merged;
  }
  std::string lua = g_lua_text;
  bool lua_dirty = false;
  for (const Row& r : g_rows) {
    if (r.lua_section.empty() || r.value == r.saved || !r.available) continue;
    lua = LuaProfileSet(lua, r.lua_section, r.key, r.value);
    lua_dirty = true;
  }
  if (lua_dirty) {
    CopyFileW(g_lua.c_str(), (g_lua + L".bak").c_str(), FALSE);
    if (!WriteFileAtomic(g_lua, lua)) {
      *err = L"Could not write " + g_lua;
      return false;
    }
    g_lua_text = lua;
  }
  if (g_lua_found && g_wasd_want != WasdApplied()) {
    if (g_wasd_want ? !ApplyKeymapToLua(err) : !RevertKeymapInLua(err)) return false;
  }
  const std::vector<IniEntry> entries = ParseIniEntries(g_tmpl);
  for (Row& r : g_rows) {
    if (r.value != r.saved) AnswerOffer(MarkFor(RecChanges(), entries, r.Id()));  // the player's own pick
    r.saved = r.value;
  }
  return true;
}

Row* FindRow(std::string_view section, std::string_view key, bool lua) {
  for (Row& r : g_rows) {
    if (lua != !r.lua_section.empty()) continue;
    const std::string s = lua ? r.lua_section : r.section;
    if (_stricmp(s.c_str(), std::string(section).c_str()) == 0 &&
        _stricmp(r.key.c_str(), std::string(key).c_str()) == 0)
      return &r;
  }
  return nullptr;
}

Row* FindById(std::string_view id) {
  if (id.substr(0, 4) == "lua:") {
    id.remove_prefix(4);
    const size_t sl = id.find('/');
    return sl == std::string_view::npos ? nullptr : FindRow(id.substr(0, sl), id.substr(sl + 1), true);
  }
  const size_t dot = id.find('.');
  return dot == std::string_view::npos ? nullptr : FindRow(id.substr(0, dot), id.substr(dot + 1), false);
}

std::string ShowValue(const Row& r, const std::string& v) {
  if (r.kind == IniKind::Bool) return v == "1" ? "on" : v == "0" ? "off" : v;
  return v.empty() ? "(empty)" : v;
}

// ---- install facts ----
static int CountFiles(const std::wstring& pattern, int cap, bool (*skip)(const std::wstring&) = nullptr) {
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW(pattern.c_str(), &fd);
  if (h == INVALID_HANDLE_VALUE) return 0;
  int n = 0;
  do {
    if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(skip && skip(fd.cFileName)) && ++n >= cap) break;
  } while (FindNextFileW(h, &fd));
  FindClose(h);
  return n;
}

std::string g_inst_time;

static std::string ExeStamp() {  // size and write time: when this changes the cache is stale
  WIN32_FILE_ATTRIBUTE_DATA d{};
  if (!GetFileAttributesExW((g_game + L"\\" + kGameExe).c_str(), GetFileExInfoStandard, &d)) return "";
  return std::to_string((static_cast<unsigned long long>(d.nFileSizeHigh) << 32) | d.nFileSizeLow) + "/" +
         std::to_string((static_cast<unsigned long long>(d.ftLastWriteTime.dwHighDateTime) << 32) | d.ftLastWriteTime.dwLowDateTime);
}

static bool LoadExeCache() {
  if (UiGet("inst_checked", "0") != "1" || UiGet("inst_exe_stamp", "") != ExeStamp()) return false;
  g_inst.exe = static_cast<ExeKind>(atoi(UiGet("inst_exe", "0").c_str()));
  return true;
}

static void SaveExeCache() {
  UiSet("inst_exe", std::to_string(static_cast<int>(g_inst.exe)).c_str());
  UiSet("inst_exe_stamp", ExeStamp().c_str());
  UiSet("inst_checked", "1");
}

bool ProbeFiles() {
  const Install was = g_inst;
  g_inst.eeex = !OtherLoaders(g_game).empty();
  g_inst.baked = CountBakedAreas(g_game + L"\\pst_forever\\assets\\lighting");
  const std::wstring hd = g_game + L"\\pst_forever\\assets\\hires";
  g_inst.hd_areas = CountFiles(hd + L"\\*.TIS", 5);
  g_inst.hd_sprites = CountFiles(hd + L"\\sprites\\*.HDS", 5);
  g_inst.hd_effects = CountFiles(hd + L"\\effects\\*.HDS", 5, &ShippedHdEffect<std::wstring>);
  g_inst.hd_anims = CountFiles(hd + L"\\anims\\*.HDS", 5);
  g_inst.hd_portraits = CountFiles(hd + L"\\portraits\\*.*", 5);
  g_inst.voice_files = CountFiles(g_game + L"\\override\\VT*.WAV", 50);
  SYSTEMTIME t;
  GetLocalTime(&t);
  char buf[32];
  snprintf(buf, sizeof buf, "%04d-%02d-%02d %02d:%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute);
  g_inst_time = buf;
  return !(g_inst == was);
}

void ProbeInstall(bool force) {
  if (force || !LoadExeCache()) {
    const std::wstring exe = g_game + L"\\" + kGameExe;
    g_inst.exe = ClassifyExe(Sha256File(exe.c_str()), PeMachine(exe.c_str()));
    SaveExeCache();
  }
  ProbeFiles();
}

std::vector<std::string> CurrentWarnings() {
  const Row* light = FindRow("lighting", "enabled", false);
  return InstallWarnings(g_inst.exe, light && light->value == "1", g_inst.baked, g_inst.eeex);
}

std::vector<RecOffer> CurrentOffers() {
  return RecOffers(RecChanges(), ParseIniEntries(g_tmpl), [](const std::string& id) {
    const Row* r = FindById(id);
    return r ? r->value : std::string();
  }, UiGet("rec_answered", ""));
}

void AnswerOffer(const std::string& mark) {
  if (!mark.empty()) UiSet("rec_answered", AddAnswer(UiGet("rec_answered", ""), mark).c_str());
}

static std::wstring UiPath() { return g_game + L"\\pst_forever\\config_tool.ini"; }

std::string UiGet(const char* key, const char* fallback) {
  wchar_t buf[2048];  // a path (baldur_lua) fits
  GetPrivateProfileStringW(L"ui", W(key).c_str(), W(fallback).c_str(), buf, 2048, UiPath().c_str());
  return U8(buf);
}
void UiSet(const char* key, const char* value) {
  CreateDirectoryW((g_game + L"\\pst_forever").c_str(), nullptr);
  WritePrivateProfileStringW(L"ui", W(key).c_str(), W(value).c_str(), UiPath().c_str());
}

}  // namespace cfg
