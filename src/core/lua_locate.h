// SPDX-License-Identifier: GPL-2.0-or-later
// Where the options window looks for Baldur.lua (pure: no file access; the caller tries each path in order).
// On Windows it is Documents\Planescape Torment - Enhanced Edition\Baldur.lua. Under Wine/Proton the window may run
// in another prefix than the game (a plain `wine pst_forever_config.exe` uses ~/.wine, the game runs in Steam's
// steamapps/compatdata/<appid>/pfx), so its own Documents folder has no Baldur.lua: we also try the game's Proton
// prefix found from the game folder, the prefixes named by Wine's environment, and a path the player picked.
#pragma once

#include <cwctype>
#include <string>
#include <vector>

namespace pstf {

// Case-blind compare of two paths (_wcsicmp is MSVC's only; the unit tests build on Linux too).
inline bool SamePathText(const std::wstring& a, const std::wstring& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i)
    if (std::towlower(a[i]) != std::towlower(b[i])) return false;
  return true;
}

constexpr const wchar_t* kLuaSubPath = L"Planescape Torment - Enhanced Edition\\Baldur.lua";
constexpr const wchar_t* kPstSteamAppId = L"466300";  // Planescape: Torment: Enhanced Edition on Steam

struct LuaLocateInput {
  std::wstring env_override;  // env PSTF_BALDUR_LUA (file or folder)
  std::wstring saved;         // config_tool.ini [ui] baldur_lua (picked in the window or --lua-path)
  std::wstring documents;     // FOLDERID_Documents of this process
  std::wstring game_dir;      // the folder with Torment.exe, as Windows sees it (Z:\home\... under Wine)
  bool wine = false;          // ntdll exports wine_get_version
  bool native = false;        // the window for the Linux game: `documents` is ~/.local/share
  // Under Wine the Linux environment passes through (Unix paths):
  std::wstring compat_data;   // STEAM_COMPAT_DATA_PATH (compatdata/<appid>, prefix = +/pfx)
  std::wstring wine_prefix;   // WINEPREFIX
  std::wstring home;          // HOME
  std::wstring user;          // USER (Lutris/Heroic prefixes use the Linux user name, Proton "steamuser")
};

// "/home/u/x" -> "Z:\home\u\x" (Wine maps Z: to /). A path with a drive letter or empty stays as it is.
inline std::wstring UnixToWine(const std::wstring& p) {
  if (p.empty() || p[0] != L'/') return p;
  std::wstring w = L"Z:" + p;
  for (wchar_t& c : w)
    if (c == L'/') c = L'\\';
  return w;
}

inline std::wstring JoinPath(std::wstring a, const std::wstring& b) {
  while (!a.empty() && (a.back() == L'\\' || a.back() == L'/')) a.pop_back();
  return a.empty() ? b : a + L"\\" + b;
}

// A picked path: a .lua file stays, a folder gets "\Baldur.lua"; surrounding quotes and spaces go.
// native = the Linux game's own window: a Unix path stays one.
inline std::wstring LuaFileFromPick(std::wstring p, bool native = false) {
  while (!p.empty() && (p.back() == L' ' || p.back() == L'"' || p.back() == L'\r' || p.back() == L'\n')) p.pop_back();
  size_t s = 0;
  while (s < p.size() && (p[s] == L' ' || p[s] == L'"')) ++s;
  p = native ? p.substr(s) : UnixToWine(p.substr(s));
  if (p.empty()) return p;
  std::wstring low;
  for (wchar_t c : p) low += static_cast<wchar_t>(std::towlower(c));
  if (low.size() >= 4 && low.compare(low.size() - 4, 4, L".lua") == 0) return p;
  return JoinPath(p, L"Baldur.lua");
}

// The Wine prefix's Baldur.lua for each user folder a game may run under.
inline void AddPrefix(std::vector<std::wstring>* out, const std::wstring& prefix, const std::wstring& user) {
  if (prefix.empty()) return;
  const std::wstring users = JoinPath(prefix, L"drive_c\\users");
  out->push_back(JoinPath(users, std::wstring(L"steamuser\\Documents\\") + kLuaSubPath));
  if (!user.empty() && user != L"steamuser") out->push_back(JoinPath(users, user + L"\\Documents\\" + kLuaSubPath));
}

// The Steam library's compatdata folder when the game folder is <library>\steamapps\common\<game> (any case).
inline std::wstring CompatDataOf(const std::wstring& game_dir) {
  std::wstring low;
  for (wchar_t c : game_dir) low += static_cast<wchar_t>(std::towlower(c == L'/' ? L'\\' : c));
  const size_t at = low.rfind(L"\\steamapps\\common\\");
  if (at == std::wstring::npos) return L"";
  return game_dir.substr(0, at + 10) + L"\\compatdata";  // keeps "SteamApps" as it is: Linux names are case-sensitive
}

// Every path to try, most specific first (duplicates removed, case kept).
inline std::vector<std::wstring> BaldurLuaCandidates(const LuaLocateInput& in) {
  std::vector<std::wstring> out;
  if (!in.env_override.empty()) out.push_back(LuaFileFromPick(in.env_override, in.native));
  if (!in.saved.empty()) out.push_back(LuaFileFromPick(in.saved, in.native));
  if (!in.documents.empty()) out.push_back(JoinPath(in.documents, kLuaSubPath));
  if (in.wine) {
    if (!in.compat_data.empty()) AddPrefix(&out, JoinPath(UnixToWine(in.compat_data), L"pfx"), in.user);
    if (!in.wine_prefix.empty()) AddPrefix(&out, UnixToWine(in.wine_prefix), in.user);
    const std::wstring cd = CompatDataOf(in.game_dir);
    if (!cd.empty()) AddPrefix(&out, JoinPath(cd, std::wstring(kPstSteamAppId) + L"\\pfx"), in.user);
    if (!in.home.empty()) {
      const std::wstring home = UnixToWine(in.home);
      out.push_back(JoinPath(home, std::wstring(L"Documents\\") + kLuaSubPath));  // Wine's Documents linked to ~/Documents
      const std::wstring steam[] = {L".steam\\steam", L".local\\share\\Steam",
                                    L".var\\app\\com.valvesoftware.Steam\\.local\\share\\Steam"};
      for (const std::wstring& s : steam)
        AddPrefix(&out, JoinPath(home, s + L"\\steamapps\\compatdata\\" + kPstSteamAppId + L"\\pfx"), in.user);
    }
  }
  std::vector<std::wstring> uniq;
  for (const std::wstring& p : out) {
    bool seen = false;
    for (const std::wstring& q : uniq) seen |= SamePathText(p, q);
    if (!seen) uniq.push_back(p);
  }
  return uniq;
}

}  // namespace pstf
