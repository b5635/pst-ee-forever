// SPDX-License-Identifier: GPL-2.0-or-later
// [sound] needle_sound: the Needle and Thread plays a sound, by the game's own means: opcode 174 (play sound) in the item, as
// Bandages and the charms have it. NEEDLE.ITM with that effect and its sound (tools/make_needle.py) live in
// pst_forever\assets\needle, which becomes an engine override folder only while the switch is on: off, the engine reads its own
// silent item. No engine code is changed. Our folders go over override\, so another mod's NEEDLE.ITM there keeps ours out.
#include "modules/sound/needle_sound.h"

#include <string>

#include "core/log.h"
#include "engine/hires_tiles.h"
#include "engine/lua.h"
#include "modules/dev/lua_bridge.h"
#include "platform/files.h"
#include "platform/platform.h"

namespace pstf::sound {
namespace {

bool g_on = false;       // the folder was handed to the engine
bool g_foreign = false;  // override\NEEDLE.ITM is another mod's: ours stays out

// Probe: PSTF_NeedleSound() -> on (our folder handed to the engine at start), another mod's NEEDLE.ITM is in override.
int __cdecl LuaNeedleSound(engine::LuaState* L) {
  engine::LuaPushNumber(L, g_on ? 1 : 0);
  engine::LuaPushNumber(L, g_foreign ? 1 : 0);
  return 2;
}

}  // namespace

void InstallNeedleSound(const IniMap& ini) {
  dev::AddLuaFunction("PSTF_NeedleSound", &LuaNeedleSound);
  const std::wstring dir = plat::GameDir().wstring() + L"\\";
  g_foreign = plat::Exists(dir + L"override\\NEEDLE.ITM");
  if (IniInt(ini, "sound.needle_sound", 1) == 0) {
    Log("sound: needle_sound 0: the Needle and Thread is silent, as in vanilla PST");
    return;
  }
  if (g_foreign) {
    Log("sound: override\\NEEDLE.ITM is there (another mod's): it is left as it is, needle_sound does nothing");
    return;
  }
  if (!plat::Exists(dir + L"pst_forever\\assets\\needle\\NEEDLE.ITM")) {
    Log("sound: pst_forever\\assets\\needle\\NEEDLE.ITM is missing; the Needle and Thread stays silent");
    return;
  }
  if (!engine::InstallHiresFolder("pstf_needle", "install:/pst_forever/assets/needle")) {
    Log("sound: the resource folder hook is not in; the Needle and Thread stays silent");
    return;
  }
  g_on = true;
  Log("sound: the Needle and Thread has a sound (NEEDLE.ITM from pst_forever\\assets\\needle)");
}

}  // namespace pstf::sound
