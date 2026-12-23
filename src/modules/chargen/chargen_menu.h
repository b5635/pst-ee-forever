// SPDX-License-Identifier: GPL-2.0-or-later
// Character maker panel (docs/MULTIPLAYER_PLAN.md "Character maker"): pure .menu text (no engine access), first
// draft. The Lua state and rules are generated from chargen_rules.h's constants and the parsed races.tsv, so the
// panel and the C++ rules cannot drift. Not wired in yet: the module that appends it (engine::AddMenuText), the
// button that opens it, and Create (spawn + join) are the next steps. Plain English labels for now (no core/text ids).
#pragma once
#include <string>
#include <vector>

#include "modules/chargen/chargen_rules.h"

namespace pstf::chargen {

inline std::string LuaQuote(const std::string& s) {
  std::string o = "'";
  for (char c : s) {
    if (c == '\'' || c == '\\') o += '\\';
    if (c == '\n' || c == '\r' || c == '"' || c == '`') continue;  // would end the menu string or the Lua block
    o += c;
  }
  return o + "'";
}

inline std::string PanelLua(const std::vector<Race>& races) {
  std::string m = "`\npstfCg = { race = 1, cls = 1, bought = {0, 0, 0, 0, 0, 0} }\n";
  m += "pstfCgRules = { base = " + std::to_string(kBase) + ", pool = " + std::to_string(kPool) + ", buyMax = " +
       std::to_string(kBuyMax) + ", min = " + std::to_string(kFinalMin) + ", max = " + std::to_string(kFinalMax) + " }\n";
  m += "pstfCgRaces = {\n";
  for (const Race& r : races) {
    m += "\t{ id = " + LuaQuote(r.id) + ", name = " + LuaQuote(r.name) + ", anim = " + std::to_string(r.anim) +
         ", weapons = " + LuaQuote(r.weapons) + ", casts = " + (r.casts ? "true" : "false") + ", adj = {";
    for (int a = 0; a < kAbilities; ++a) m += (a ? ", " : "") + std::to_string(r.adj[a]);
    m += "} },\n";
  }
  m += "}\n";
  m += R"LUA(pstfCgAbilities = {'Strength', 'Dexterity', 'Constitution', 'Intelligence', 'Wisdom', 'Charisma'}
pstfCgClasses = {'Fighter', 'Thief', 'Mage'}
pstfCgPrime = {1, 2, 4}
function pstfCgLeft()
	local used = 0
	for i = 1, 6 do used = used + pstfCg.bought[i] end
	return pstfCgRules.pool - used
end
function pstfCgFinal(a)
	local v = pstfCgRules.base + pstfCg.bought[a] + pstfCgRaces[pstfCg.race].adj[a]
	if v < pstfCgRules.min then return pstfCgRules.min end
	if v > pstfCgRules.max then return pstfCgRules.max end
	return v
end
function pstfCgCanRaise(a) return pstfCgLeft() > 0 and pstfCgRules.base + pstfCg.bought[a] < pstfCgRules.buyMax end
function pstfCgCanLower(a) return pstfCg.bought[a] > 0 end
function pstfCgRaise(a) if pstfCgCanRaise(a) then pstfCg.bought[a] = pstfCg.bought[a] + 1 end end
function pstfCgLower(a) if pstfCgCanLower(a) then pstfCg.bought[a] = pstfCg.bought[a] - 1 end end
function pstfCgNextRace() pstfCg.race = pstfCg.race % #pstfCgRaces + 1 end
function pstfCgNextClass() pstfCg.cls = pstfCg.cls % 3 + 1 end
function pstfCgProblem()
	if pstfCgLeft() > 0 then return 'Points left to spend' end
	if pstfCgFinal(pstfCgPrime[pstfCg.cls]) < 9 then return 'The class needs its main ability at 9' end
	if pstfCg.cls == 3 and not pstfCgRaces[pstfCg.race].casts then return 'This race cannot be a mage' end
	return ''
end
function pstfCgRow(a) return pstfCgAbilities[a] .. ': ' .. pstfCgFinal(a) end
`
)LUA";
  return m;
}

// One ability row: name and value, then - and + buttons. y in the panel's own px.
inline std::string AbilityRow(int a, int y) {
  const std::string i = std::to_string(a + 1), ys = std::to_string(y);
  return "\tlabel\n\t{\n\t\tarea 30 " + ys + " 220 28\n\t\ttext lua \"pstfCgRow(" + i +
         ")\"\n\t\ttext style \"label\"\n\t\talign left center\n\t}\n"
         "\tbutton\n\t{\n\t\tarea 260 " + ys + " 40 28\n\t\tbam \"shrtbutt\"\n\t\tsequence 0\n\t\ttext lua \"'-'\"\n"
         "\t\ttext style \"button\"\n\t\tclickable lua \"pstfCgCanLower(" + i + ")\"\n\t\taction \"pstfCgLower(" + i + ")\"\n\t}\n"
         "\tbutton\n\t{\n\t\tarea 305 " + ys + " 40 28\n\t\tbam \"shrtbutt\"\n\t\tsequence 0\n\t\ttext lua \"'+'\"\n"
         "\t\ttext style \"button\"\n\t\tclickable lua \"pstfCgCanRaise(" + i + ")\"\n\t\taction \"pstfCgRaise(" + i + ")\"\n\t}\n";
}

inline std::string PanelMenu(const std::vector<Race>& races) {
  std::string m = PanelLua(races);
  m += "menu\n{\n\tname 'PSTF_CHARGEN'\n\tmodal\n\talign center center\n\tignoreEsc\n";
  m += "\tlabel\n\t{\n\t\tarea 30 20 400 30\n\t\ttext lua \"'Race: ' .. pstfCgRaces[pstfCg.race].name\"\n\t\ttext style \"label\"\n\t}\n";
  m += "\tbutton\n\t{\n\t\tarea 300 20 110 30\n\t\tbam \"shrtbutt\"\n\t\tsequence 0\n\t\ttext lua \"'Next race'\"\n"
       "\t\ttext style \"button\"\n\t\taction \"pstfCgNextRace()\"\n\t}\n";
  m += "\tlabel\n\t{\n\t\tarea 30 55 400 30\n\t\ttext lua \"'Class: ' .. pstfCgClasses[pstfCg.cls]\"\n\t\ttext style \"label\"\n\t}\n";
  m += "\tbutton\n\t{\n\t\tarea 300 55 110 30\n\t\tbam \"shrtbutt\"\n\t\tsequence 0\n\t\ttext lua \"'Next class'\"\n"
       "\t\ttext style \"button\"\n\t\taction \"pstfCgNextClass()\"\n\t}\n";
  for (int a = 0; a < kAbilities; ++a) m += AbilityRow(a, 100 + a * 34);
  m += "\tlabel\n\t{\n\t\tarea 30 310 400 28\n\t\ttext lua \"'Points left: ' .. pstfCgLeft() .. '   ' .. pstfCgProblem()\"\n"
       "\t\ttext style \"label\"\n\t}\n";
  m += "\tbutton\n\t{\n\t\tarea 300 350 110 36\n\t\tbam \"shrtbutt\"\n\t\tsequence 0\n\t\ttext lua \"'Close'\"\n"
       "\t\ttext style \"button\"\n\t\taction \"Infinity_PopMenu('PSTF_CHARGEN')\"\n\t}\n";
  m += "}\n";
  return m;
}

}  // namespace pstf::chargen
