// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/menu/menu_title.h"

#include <windows.h>

#include <string>

#include "core/log.h"
#include "engine/hires_tiles.h"

namespace pstf::menu {

void InstallMenuTitle(const IniMap& ini) {
  if (!IniBool(ini, "menu.title", false)) {
    Log("menu: title disabled in ini");
    return;
  }
  wchar_t exe[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  const std::wstring game(exe);
  const std::wstring dir = game.substr(0, game.find_last_of(L"\\/") + 1) + L"pst_forever\\assets\\menu\\";
  // Both or nothing: a STARTBG.MOS without its page would leave a hole in the picture.
  for (const wchar_t* f : {L"STARTBG.MOS", L"MOS9500.PVRZ"}) {
    if (GetFileAttributesW((dir + f).c_str()) == INVALID_FILE_ATTRIBUTES) {
      Log("menu: %ls is missing in pst_forever\\assets\\menu; the game's own title stays", f);
      return;
    }
  }
  if (!engine::InstallHiresFolder("pstf_menu", "install:/pst_forever/assets/menu")) return;
  Log("menu: title on (STARTBG.MOS, MOS9500.PVRZ)");
}

}  // namespace pstf::menu
