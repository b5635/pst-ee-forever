// SPDX-License-Identifier: GPL-2.0-or-later
// [sound] container_sounds: opening and closing a container plays BG2:EE's sounds. PST:EE's engine already does it
// (CScreenWorld::StartContainer / StopContainer look the container's type up in CONTAINR.2DA and play its SOUND / CLOSE
// on the GUI channel); it is silent only because PST ships no CONTAINR.2DA. Ours (type -> PFCS01..12, the sounds in
// override\) lives in pst_forever\assets\containers, which becomes an engine override folder only while the switch is
// on: off, the engine finds no CONTAINR.2DA and containers stay silent, as in vanilla. No engine code is changed.
// 0.2.8 to 0.3.0 shipped the table in override\, where it is always found: that copy is taken out here
// (IsOurContainerTable), so the switch works after an update too.
#include "modules/sound/container_sounds.h"

#include <windows.h>

#include <fstream>
#include <sstream>
#include <string>

#include "core/log.h"
#include "engine/hires_tiles.h"
#include "engine/lua.h"
#include "modules/dev/lua_bridge.h"
#include "modules/sound/sound_logic.h"

namespace pstf::sound {
namespace {

bool g_on = false;        // the folder was handed to the engine
bool g_removed = false;   // an older version's override\CONTAINR.2DA was taken out at this start
bool g_foreign = false;   // override\CONTAINR.2DA is someone else's: it plays whatever the switch says

std::wstring GameDir() {
  wchar_t exe[MAX_PATH] = {};
  const std::wstring path(exe, GetModuleFileNameW(nullptr, exe, MAX_PATH));
  return path.substr(0, path.find_last_of(L"\\/") + 1);
}

bool Exists(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

// 0.2.8 to 0.3.0 put our table in override\: there the engine reads it whatever the switch says.
void TakeOutOldTable(const std::wstring& dir) {
  const std::wstring old = dir + L"override\\CONTAINR.2DA";
  if (!Exists(old)) return;
  std::ifstream f(old, std::ios::binary);  // wide path: MSVC (as gameres.cpp)
  std::stringstream ss;
  ss << f.rdbuf();
  f.close();
  if (!IsOurContainerTable(ss.str())) {
    g_foreign = true;
    Log("sound: override\\CONTAINR.2DA is not ours (another mod's?): containers play what it names, "
        "whatever container_sounds says");
    return;
  }
  if (DeleteFileW(old.c_str())) {
    g_removed = true;
    Log("sound: took out override\\CONTAINR.2DA of an older version (the table now lives in "
        "pst_forever\\assets\\containers and follows container_sounds)");
  } else {
    Log("sound: override\\CONTAINR.2DA of an older version could not be taken out (error %lu): containers keep their "
        "sounds whatever container_sounds says; delete it by hand", GetLastError());
  }
}

// Probe: PSTF_ContainerSounds() -> on (our folder handed to the engine at start), an older override\CONTAINR.2DA taken
// out at this start, override\CONTAINR.2DA is someone else's.
int __cdecl LuaContainerSounds(engine::LuaState* L) {
  engine::LuaPushNumber(L, g_on ? 1 : 0);
  engine::LuaPushNumber(L, g_removed ? 1 : 0);
  engine::LuaPushNumber(L, g_foreign ? 1 : 0);
  return 3;
}

}  // namespace

void InstallContainerSounds(const IniMap& ini) {
  dev::AddLuaFunction("PSTF_ContainerSounds", &LuaContainerSounds);
  const std::wstring dir = GameDir();
  TakeOutOldTable(dir);
  if (IniInt(ini, "sound.container_sounds", 1) == 0) {
    Log("sound: container_sounds 0: containers open and close silently, as in vanilla PST");
    return;
  }
  if (!Exists(dir + L"pst_forever\\assets\\containers\\CONTAINR.2DA")) {
    Log("sound: pst_forever\\assets\\containers\\CONTAINR.2DA is missing; containers stay silent");
    return;
  }
  if (!engine::InstallHiresFolder("pstf_containers", "install:/pst_forever/assets/containers")) {
    Log("sound: the resource folder hook is not in; containers stay silent");
    return;
  }
  g_on = true;
  Log("sound: container sounds on (CONTAINR.2DA from pst_forever\\assets\\containers, BG2:EE's sounds as PFCS*.WAV)");
}

}  // namespace pstf::sound
