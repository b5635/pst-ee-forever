// SPDX-License-Identifier: GPL-2.0-or-later
// pst_forever_config.exe: the options window, deployed next to Torment.exe.
// Edits <game>\pst_forever\pst_forever.ini (schema, defaults and help = the shipped ini, embedded as
// a resource) and the engine options we recommend in Baldur.lua (Disable Cosmetic Attacks).
//
// Command line (no window):
//   --game DIR          game folder (default: the folder of this exe)
//   --upgrade           rewrite the ini in this build's layout, keeping the user's values (deploy)
//   --set S.K=V         set an ini value (repeatable), then save
//   --lua S/K=V         set a Baldur.lua value (repeatable), then save
//   --keymap            apply the recommended key bindings (WASD camera) to Baldur.lua
//   --lua-path FILE     use this Baldur.lua (or its folder) and remember it (Wine/Proton: the game's prefix, e.g.
//                       /home/me/.steam/steam/steamapps/compatdata/466300/pfx/drive_c/users/steamuser/Documents/
//                       Planescape Torment - Enhanced Edition). Env PSTF_BALDUR_LUA does the same for one run.
//   --where-lua         print which Baldur.lua is used (exit 0 found, 5 not found)
//   --shot FILE.bmp     open the window, save a picture of it, exit. With: --page ID (start, combat, hd, light, fx, motion,
//                       rolls, party, audio, game, advanced), --theme light|dark, --scroll PX, --search TEXT
//                       --click X,Y (client px, repeatable): click there first, to test the layout
//                       --open FEATURE (the details view of that feature, e.g. tbc.maneuvers; whats_new = the update's
//                       release notes, with env PSTF_FAKE_VERSION=v0.2.0), --adv (Advanced parts open)
//   --start-choice      the window the game opens before its first start with the mod (core/start_choice.h): Vanilla with
//                       enhanced graphics or Recommended, the bigger party; works with --shot and --click too
//   --bench FILE.txt    open the window (same --page/--size/--open/--scroll), run it --bench-ms MS (default 6000), write the
//                       video decode and paint timings to FILE, exit
//   --check-update      ask GitHub for the latest release and print it and the notes since this build (exit 0, 6 = no answer)
//   --install-zip FILE  install a release zip from disk into the game folder, as the update button does (exit 0 / 4)
//   --version           print this build's version
//   --check             print the install warnings (wrong Torment.exe, lighting on without its files)
//   --installed         print what the install check sees of the downloads, as the window would at this start
// Exit code 0 = done; 2 = no game folder; 3 = bad argument; 4 = write failed; 5 = --check found warnings.
// The window shows the same warnings in a band at the top; any CLI run prints them too.
#include <windows.h>
#include <shellapi.h>

#include <string>
#include <vector>

#include "config_model.h"
#include "core/ini.h"
#include "core/ini_doc.h"
#include "core/install_check.h"
#include "core/lua_locate.h"
#include "core/options_catalog.h"
#include "core/text_load.h"
#include "ui.h"
#include "updater.h"

using namespace pstf;
using namespace cfg;

namespace {

void Print(const std::wstring& s) {  // to a redirected stdout, else the console that started us, if any
  static HANDLE out = [] {
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    if (h && h != INVALID_HANDLE_VALUE) return h;
    return AttachConsole(ATTACH_PARENT_PROCESS) ? GetStdHandle(STD_OUTPUT_HANDLE) : INVALID_HANDLE_VALUE;
  }();
  if (!out || out == INVALID_HANDLE_VALUE) return;
  std::string u = U8(s + L"\r\n");
  DWORD n;
  WriteFile(out, u.data(), static_cast<DWORD>(u.size()), &n, nullptr);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) {
  int argc = 0;
  wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  std::wstring shot, install_zip;
  std::string page, theme, search;
  int scroll = 0;
  std::vector<POINT> clicks;
  bool upgrade = false, keymap = false, check = false, installed = false, where_lua = false;
  std::vector<std::wstring> sets, lua_sets;
  std::wstring lua_path;
  g_game = ExeDir();
  for (int i = 1; i < argc; ++i) {
    std::wstring a = argv[i];
    auto next = [&]() -> std::wstring { return i + 1 < argc ? argv[++i] : L""; };
    if (a == L"--game") g_game = next();
    else if (a == L"--upgrade") upgrade = true;
    else if (a == L"--keymap") keymap = true;
    else if (a == L"--check") check = true;
    else if (a == L"--installed") installed = true;
    else if (a == L"--set") sets.push_back(next());
    else if (a == L"--lua") lua_sets.push_back(next());
    else if (a == L"--lua-path") lua_path = next();
    else if (a == L"--where-lua") where_lua = true;
    else if (a == L"--shot") shot = next();
    else if (a == L"--page") page = U8(next());
    else if (a == L"--theme") theme = U8(next());
    else if (a == L"--search") search = U8(next());
    else if (a == L"--open") ui::g_open_feature = U8(next());
    else if (a == L"--adv") ui::g_open_adv = true;
    else if (a == L"--start-choice") ui::g_start_choice = true;
    else if (a == L"--bench") ui::g_bench = next();
    else if (a == L"--check-update") return upd::CliCheck(Print);
    else if (a == L"--version") return Print(L"pst_forever_config " + W(upd::Version())), 0;
    else if (a == L"--install-zip") install_zip = next();
    else if (a == L"--bench-ms") ui::g_bench_ms = _wtoi(next().c_str());
    else if (a == L"--size") {  // W,H outer window size (with --shot)
      const std::wstring v = next();
      const size_t c = v.find(L',');
      if (c != std::wstring::npos) ui::g_size_w = _wtoi(v.substr(0, c).c_str()), ui::g_size_h = _wtoi(v.substr(c + 1).c_str());
    } else if (a == L"--click") {  // X,Y in client pixels (with --shot)
      const std::wstring v = next();
      const size_t c = v.find(L',');
      if (c != std::wstring::npos) clicks.push_back({_wtoi(v.substr(0, c).c_str()), _wtoi(v.substr(c + 1).c_str())});
    } else if (a == L"--scroll") scroll = _wtoi(next().c_str());
    else if (a == L"--section") {  // old spelling: a number = the position in the category list
      const int n = _wtoi(next().c_str());
      const auto& cats = pstf::Categories();
      if (n >= 0 && n < static_cast<int>(cats.size())) page = cats[n].id;
    } else {
      Print(L"pst_forever_config: unknown argument " + a);
      return 3;
    }
  }
  LocalFree(argv);
  if (!install_zip.empty()) return upd::CliInstallZip(install_zip, g_game, Print);  // any folder: a test can use a scratch one
  const bool cli = upgrade || keymap || check || installed || !sets.empty() || !lua_sets.empty() || !install_zip.empty();
  g_ini = g_game + L"\\pst_forever\\pst_forever.ini";
  g_lua = FindBaldurLua();
  if (!LoadTemplate()) return 4;
  {  // the player's language (core/text.h): before the model and the window take any text
    std::string user_ini, lua_text;
    ReadText(g_ini, &user_ini);
    ReadText(g_lua, &lua_text);
    const pstf::IniMap values = pstf::ParseIni(user_ini);
    const auto it = values.find("text.language");
    pstf::LoadLanguage(g_game, it == values.end() ? "auto" : it->second, lua_text, g_tmpl);
  }
  if (GetFileAttributesW((g_game + L"\\" + kGameExe).c_str()) == INVALID_FILE_ATTRIBUTES) {
    std::wstring msg = std::wstring(kGameExe) + L" is not in " + g_game + L".\nPut " + kToolExe +
                       L" in the Planescape: Torment - Enhanced Edition folder.";
    if (cli || !shot.empty() || !ui::g_bench.empty()) Print(L"pst_forever_config: " + msg);  // no message box to wait on in scripts
    else MessageBoxW(nullptr, msg.c_str(), L"Planescape: Torment Forever options", MB_ICONERROR);
    return 2;
  }
  LoadModel();
  if (!lua_path.empty()) {
    if (!UseBaldurLua(lua_path)) {
      Print(L"pst_forever_config: --lua-path: cannot read " + pstf::LuaFileFromPick(lua_path));
      return 3;
    }
    Print(L"pst_forever_config: Baldur.lua: " + g_lua + L" (kept for next time)");
    if (!cli && !where_lua) return 0;
  }
  if (where_lua) {
    Print(L"pst_forever_config: Baldur.lua: " + g_lua + (g_lua_found ? L" (found)" : L" (not found)"));
    return g_lua_found ? 0 : 5;
  }
  ProbeInstall(check);  // --check hashes the exe again too

  if (installed) {  // what the window would say at this start (its notes and Install check)
    Print(L"pst_forever_config: installed: areas=" + std::to_wstring(g_inst.hd_areas) + L" creatures=" + std::to_wstring(g_inst.hd_sprites) +
          L" effects=" + std::to_wstring(g_inst.hd_effects) + L" animations=" + std::to_wstring(g_inst.hd_anims) + L" portraits=" +
          std::to_wstring(g_inst.hd_portraits) + L" lighting=" + std::to_wstring(g_inst.baked) + L" voices=" +
          std::to_wstring(g_inst.voice_files));
    return 0;
  }
  if (check) {
    const auto warnings = CurrentWarnings();
    for (const std::string& w : warnings) Print(L"pst_forever_config: warning: " + W(w));
    Print(L"pst_forever_config: " + std::to_wstring(warnings.size()) + L" warning(s), " + std::to_wstring(g_inst.baked) +
          L" lit areas");
    return warnings.empty() ? 0 : 5;
  }
  if (cli) {
    for (const std::wstring& s : sets) {  // section.key=value
      size_t dot = s.find(L'.'), eq = s.find(L'=');
      Row* r = dot < eq && eq != std::wstring::npos
                   ? FindRow(U8(s.substr(0, dot)), U8(s.substr(dot + 1, eq - dot - 1)), false) : nullptr;
      if (!r || !IniValueValid(r->kind, U8(s.substr(eq + 1)))) {
        Print(L"pst_forever_config: bad --set " + s);
        return 3;
      }
      r->value = U8(s.substr(eq + 1));
    }
    for (const std::wstring& s : lua_sets) {  // Section/Key=value
      size_t sl = s.find(L'/'), eq = s.find(L'=');
      if (sl == std::wstring::npos || eq == std::wstring::npos || eq < sl || !g_lua_found) {
        Print(L"pst_forever_config: bad --lua " + s + (g_lua_found ? L"" : L" (no Baldur.lua)"));
        return 3;
      }
      Row* r = FindRow(U8(s.substr(0, sl)), U8(s.substr(sl + 1, eq - sl - 1)), true);
      if (r) {
        r->value = U8(s.substr(eq + 1));
      } else {  // any other engine option
        g_lua_text = LuaProfileSet(g_lua_text, U8(s.substr(0, sl)), U8(s.substr(sl + 1, eq - sl - 1)), U8(s.substr(eq + 1)));
        if (!WriteFileAtomic(g_lua, g_lua_text)) return 4;
      }
    }
    std::wstring err;
    if (keymap) {
      if (!g_lua_found) {
        Print(L"pst_forever_config: --keymap: no Baldur.lua");
        return 3;
      }
      if (!ApplyKeymapToLua(&err)) {
        Print(L"pst_forever_config: " + err);
        return 4;
      }
      g_wasd_want = true;
    }
    if (!SaveModel(&err)) {
      Print(L"pst_forever_config: " + err);
      return 4;
    }
    for (const std::string& w : CurrentWarnings()) Print(L"pst_forever_config: warning: " + W(w));  // as saved
    Print(L"pst_forever_config: ok " + g_ini);
    return 0;
  }

  if (shot.empty() && ui::g_bench.empty() && IniForBuild(g_tmpl, g_user_ini_text) != g_user_ini_text) {
    // No ini yet (the release zip has none) or one from an older build: write this build's, values kept.
    std::wstring err;
    SaveModel(&err);  // a failure shows again on the first Save
  }
  return ui::Run(inst, show, shot, page, theme, scroll, search, clicks);
}
