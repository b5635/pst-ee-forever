// SPDX-License-Identifier: GPL-2.0-or-later
// [sound] footsteps. PST:EE's engine plays a step every few ticks of a walk by itself (CGameSprite::AIUpdateWalk, lin 51FFA0;
// GetSndWalk picks one by the floor); it is silent only because PST ships no such sounds. Ours (tools/footsteps.py) live in
// pst_forever\assets\footsteps, which becomes an engine override folder only while the switch is on: off, the engine finds
// nothing and everybody walks silently, as in vanilla. Torment's own bodies step by StepName (footstep_logic.h): IWD's step for the
// floor, with chain or plate over it by their armour type, nothing for what floats. Other bodies (BG2's, from mods) ask for
// WAL_nn by the engine's own rules; those are IWD's too. The engine has no step interval for Torment's bodies and
// would play one on every tick: they get kStepTicks, kRunStepTicks while the run
// animation shows. Its own option for footsteps (Baldur.lua 'Game Options'/'Footsteps', on unless set) silences the party only.
#include "modules/sound/footsteps.h"

#include <cstring>
#include <map>
#include <string>

#include "core/log.h"
#include "engine/engine_fixes.h"
#include "engine/hires_tiles.h"
#include "engine/lua.h"
#include "engine/sprites.h"
#include "modules/dev/lua_bridge.h"
#include "modules/sound/footstep_logic.h"
#include "platform/files.h"
#include "platform/platform.h"

namespace pstf::sound {
namespace {

bool g_on = false;  // the folder was handed to the engine
struct Steps {
  int count = 0;
  std::string last;
};
std::map<int, Steps> g_steps;  // animation id -> what the engine was told
unsigned g_roll = 1;

bool Step(int anim_id, int terrain, char* name) {
  if (anim_id < 0xF000) return false;  // 0x0B00 has a sound of its own in the engine
  g_roll = g_roll * 1103515245u + 12345u;
  const std::string s = StepName(anim_id, terrain, g_roll >> 16);
  std::memcpy(name, s.c_str(), s.size() + 1);
  Steps& st = g_steps[anim_id];
  if (++st.count == 1) Log("sound: footsteps: body %X: %s", anim_id, s.empty() ? "none" : s.c_str());
  st.last = s;
  return true;
}

// Probe: PSTF_Footsteps([creature id]) -> on (our folder handed to the engine at start), cells walked by that creature's kind of
// body, the last one's sound ("" = silent).
int __cdecl LuaFootsteps(engine::LuaState* L) {
  const int id = static_cast<int>(engine::LuaNumberArg(L, 1, -1));
  const auto it = g_steps.find(engine::SpriteAnimId(id));
  engine::LuaPushNumber(L, g_on ? 1 : 0);
  engine::LuaPushNumber(L, it == g_steps.end() ? 0 : it->second.count);
  engine::LuaPushString(L, it == g_steps.end() ? "" : it->second.last.c_str());
  return 3;
}

}  // namespace

void InstallFootsteps(const IniMap& ini) {
  dev::AddLuaFunction("PSTF_Footsteps", &LuaFootsteps);
  const std::wstring dir = plat::GameDir().wstring() + L"\\";
  if (plat::Exists(dir + L"override\\WAL_04.WAV"))
    Log("sound: override\\WAL_04.WAV is there (another mod's footsteps): with footsteps 0 the game plays those");
  if (IniInt(ini, "sound.footsteps", 1) == 0) {
    Log("sound: footsteps 0: nobody makes a sound walking, as in vanilla PST");
    return;
  }
  if (!plat::Exists(dir + L"pst_forever\\assets\\footsteps\\PFSS1.WAV")) {
    Log("sound: pst_forever\\assets\\footsteps\\PFSS1.WAV is missing; no footsteps");
    return;
  }
  if (!engine::InstallHiresFolder("pstf_footsteps", "install:/pst_forever/assets/footsteps")) {
    Log("sound: the resource folder hook is not in; no footsteps");
    return;
  }
  g_on = true;
  const bool ours = engine::InstallSteps(&Step, kStepTicks, kRunStepTicks);
  Log("sound: footsteps on (%s)", ours ? "by floor and armour" : "the bytes differ: the engine's own choice, by floor only");
}

}  // namespace pstf::sound
