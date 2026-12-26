// SPDX-License-Identifier: GPL-2.0-or-later
// Where the options window looks for Baldur.lua (core/lua_locate.h), incl. Steam Proton / Wine prefixes.
#include <string>
#include <vector>

#include "core/lua_locate.h"
#include "mini_test.h"

using namespace pstf;

namespace {
bool Has(const std::vector<std::wstring>& v, const std::wstring& p) {
  for (const std::wstring& q : v)
    if (q == p) return true;
  return false;
}
const std::wstring kTail = L"\\Documents\\Planescape Torment - Enhanced Edition\\Baldur.lua";
}  // namespace

TEST_CASE("lua locate: Unix paths become Wine Z: paths, a pick may name the file or its folder") {
  CHECK(UnixToWine(L"/home/u/a b") == L"Z:\\home\\u\\a b");
  CHECK(UnixToWine(L"C:\\x") == L"C:\\x");
  CHECK(LuaFileFromPick(L"\"C:\\Docs\\PST\\Baldur.lua\" ") == L"C:\\Docs\\PST\\Baldur.lua");
  CHECK(LuaFileFromPick(L"C:\\Docs\\PST\\") == L"C:\\Docs\\PST\\Baldur.lua");
  CHECK(LuaFileFromPick(L"/home/u/pfx/BALDUR.LUA") == L"Z:\\home\\u\\pfx\\BALDUR.LUA");
  CHECK(LuaFileFromPick(L"") == L"");
  CHECK(LuaFileFromPick(L"/home/u/save/BALDUR.LUA", true) == L"/home/u/save/BALDUR.LUA");  // the Linux game's window: no Z:
  CHECK(LuaFileFromPick(L" /home/u/save/ ", true) == L"/home/u/save\\Baldur.lua");
}

TEST_CASE("lua locate: Windows = Documents only, overrides first") {
  LuaLocateInput in;
  in.documents = L"C:\\Users\\me\\Documents";
  in.game_dir = L"C:\\GOG Games\\Planescape Torment - Enhanced Edition";
  in.home = L"/home/u";  // ignored without Wine
  auto c = BaldurLuaCandidates(in);
  CHECK(c.size() == 1);
  CHECK(c[0] == L"C:\\Users\\me\\Documents\\Planescape Torment - Enhanced Edition\\Baldur.lua");
  in.saved = L"D:\\x";
  in.env_override = L"E:\\y\\Baldur.lua";
  c = BaldurLuaCandidates(in);
  CHECK(c.size() == 3);
  CHECK(c[0] == L"E:\\y\\Baldur.lua");
  CHECK(c[1] == L"D:\\x\\Baldur.lua");
}

TEST_CASE("lua locate: Proton prefix from the game folder and from Wine's environment") {
  LuaLocateInput in;
  in.wine = true;
  in.documents = L"C:\\users\\u\\Documents";  // ~/.wine: the wrong prefix
  in.game_dir = L"Z:\\home\\u\\.local\\share\\Steam\\SteamApps\\common\\Project P";
  in.home = L"/home/u";
  in.user = L"u";
  in.wine_prefix = L"/games/pst/prefix";
  in.compat_data = L"/mnt/lib/steamapps/compatdata/466300";
  const auto c = BaldurLuaCandidates(in);
  CHECK(c[0] == L"C:\\users\\u\\Documents\\Planescape Torment - Enhanced Edition\\Baldur.lua");
  CHECK(c[1] == L"Z:\\mnt\\lib\\steamapps\\compatdata\\466300\\pfx\\drive_c\\users\\steamuser" + kTail);
  CHECK(Has(c, L"Z:\\games\\pst\\prefix\\drive_c\\users\\u" + kTail));  // Lutris/Heroic: the Linux user
  CHECK(Has(c, L"Z:\\home\\u\\.local\\share\\Steam\\SteamApps\\compatdata\\466300\\pfx\\drive_c\\users\\steamuser" + kTail));
  CHECK(Has(c, L"Z:\\home\\u\\.steam\\steam\\steamapps\\compatdata\\466300\\pfx\\drive_c\\users\\steamuser" + kTail));
  CHECK(Has(c, L"Z:\\home\\u" + kTail));
  // the game folder's library and ~/.local/share/Steam name the same prefix (case aside): listed once
  int same = 0;
  for (const std::wstring& p : c)
    same += SamePathText(p, L"Z:\\home\\u\\.local\\share\\Steam\\steamapps\\compatdata\\466300\\pfx\\drive_c\\users\\steamuser" + kTail);
  CHECK(same == 1);
  CHECK(CompatDataOf(in.game_dir) == L"Z:\\home\\u\\.local\\share\\Steam\\SteamApps\\compatdata");
  CHECK(CompatDataOf(L"C:\\GOG Games\\PST") == L"");
}
