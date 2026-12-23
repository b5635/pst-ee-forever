// SPDX-License-Identifier: GPL-2.0-or-later
// Character maker panel (docs/MULTIPLAYER_PLAN.md "Character maker"): pure .menu text (no engine access). The Lua state
// and rules are generated from chargen_rules.h's constants and the parsed races.tsv, so the panel and the C++ rules
// cannot drift. Texts: the "cg" section of core/text_en.inc.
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
  std::string m = "`\npstfCg = { race = 1, cls = 1, face = 1, bought = {0, 0, 0, 0, 0, 0}, msg = '' }\npstfCgName = ''\n";
  m += "pstfCgRules = { base = " + std::to_string(kBase) + ", pool = " + std::to_string(kPool) + ", buyMax = " +
       std::to_string(kBuyMax) + ", min = " + std::to_string(kFinalMin) + ", max = " + std::to_string(kFinalMax) + " }\n";
  m += "pstfCgRaces = {\n";
  for (const Race& r : races) {
    m += "\t{ id = " + LuaQuote(r.id) + ", casts = " + (r.casts ? "true" : "false") + ", adj = {";
    for (int a = 0; a < kAbilities; ++a) m += (a ? ", " : "") + std::to_string(r.adj[a]);
    m += "} },\n";
  }
  m += "}\npstfCgFaces = {";
  for (int i = 0; i < kFaceCount; ++i) m += std::string(i ? ", " : "") + "'WMP" + kFaces[i].code + "'";
  m += "}\n";
  m += R"LUA(pstfCgAbilities = {'str', 'dex', 'con', 'int', 'wis', 'cha'}
pstfCgClasses = {'fighter', 'thief', 'mage'}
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
function pstfCgTurn(key, n, by)
	pstfCg[key] = (pstfCg[key] - 1 + by) % n + 1
	pstfCg.msg = ''
end
function pstfCgProblem()
	if pstfCgLeft() > 0 then return 'points_left' end
	if pstfCgFinal(pstfCgPrime[pstfCg.cls]) < 9 then return 'prime' end
	if pstfCg.cls == 3 and not pstfCgRaces[pstfCg.race].casts then return 'no_mage' end
	if string.find(pstfCgName, '%S') == nil then return 'no_name' end
	return ''
end
function pstfCgNote()
	local p = pstfCgProblem()
	if p ~= '' then return pstfTx('cg.' .. p) end
	return pstfCg.msg
end
function pstfCgRow(a) return pstfTx('cg.' .. pstfCgAbilities[a]) .. ': ' .. pstfCgFinal(a) end
function pstfCgOpen()
	pstfCg.msg = ''
	Infinity_PushMenu('PSTF_CHARGEN')
	Infinity_FocusTextEdit('pstfCgNameEdit')
end
-- every chat line that comes in: the host's new character
local pstfCgChat = mpOnChatMessage
function mpOnChatMessage(message)
	if pstfCgChat ~= nil then pstfCgChat(message) end
	PSTF_CgReceive(message)
end
-- PSTF_CgCreate, and the other players are told
function pstfCgMake(...)
	local a = {...}
	a[11] = e:IsMultiplayer() and 1 or 0
	local why, line = PSTF_CgCreate(a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8], a[9], a[10], a[11])
	if why == '' and line ~= nil and line ~= '' then Infinity_SendChatMessage(pstfTx('cg.announce', a[4]) .. ' ' .. line, true) end
	return why
end
function pstfCgCreate()
	if pstfCgProblem() ~= '' then return end
	if e:IsMultiplayer() and not e:IsHosting() then
		pstfCg.msg = pstfTx('cg.host_only')
		return
	end
	local b = pstfCg.bought
	local why = pstfCgMake(pstfCgRaces[pstfCg.race].id, pstfCg.cls, pstfCg.face, pstfCgName, b[1], b[2], b[3], b[4], b[5], b[6])
	if why ~= '' then
		pstfCg.msg = pstfTx('cg.' .. why)
		return
	end
	pstfCgName = ''
	pstfCg.bought = {0, 0, 0, 0, 0, 0}
	Infinity_PopMenu('PSTF_CHARGEN')
end
`
)LUA";
  return m;
}

namespace detail {

inline std::string Label(const std::string& area, const std::string& lua, const char* style = "label", const char* align = "left center") {
  return "\tlabel\n\t{\n\t\tarea " + area + "\n\t\ttext lua \"" + lua + "\"\n\t\ttext style \"" + style + "\"\n\t\ttext align " + align + "\n\t}\n";
}
inline std::string Button(const std::string& name, const std::string& area, const std::string& text, const std::string& action,
                          const std::string& clickable = "") {
  return "\tbutton\n\t{\n\t\tname \"" + name + "\"\n\t\tarea " + area + "\n\t\tbam SHRTBUTT\n\t\tsequence 0\n\t\ttext lua \"" + text +
         "\"\n\t\ttext style \"button\"\n" + (clickable.empty() ? "" : "\t\tclickable lua \"" + clickable + "\"\n") +
         "\t\taction \"" + action + "\"\n\t}\n";
}
// "Race: Human (man)" and < >.
inline std::string Picker(const std::string& key, int y, const std::string& text, const std::string& count) {
  const std::string ys = std::to_string(y);
  return Label("374 " + ys + " 330 40", text) +
         Button("pstfCg_" + key + "_prev", "716 " + ys + " 50 40", "'<'", "pstfCgTurn('" + key + "', " + count + ", -1)") +
         Button("pstfCg_" + key + "_next", "772 " + ys + " 50 40", "'>'", "pstfCgTurn('" + key + "', " + count + ", 1)");
}

}  // namespace detail

// Three abilities in the left stone box, three in the right one.
inline std::string AbilityRow(int a) {
  const int x = a < 3 ? 110 : 496;
  const std::string i = std::to_string(a + 1), ys = std::to_string(336 + (a % 3) * 50);
  auto at = [&](int dx, int w) { return std::to_string(x + dx) + " " + ys + " " + std::to_string(w) + " 40"; };
  return detail::Label(at(0, 210), "pstfCgRow(" + i + ")") +
         detail::Button("pstfCg_lower_" + i, at(218, 50), "'-'", "pstfCgLower(" + i + ")", "pstfCgCanLower(" + i + ")") +
         detail::Button("pstfCg_raise_" + i, at(274, 50), "'+'", "pstfCgRaise(" + i + ")", "pstfCgCanRaise(" + i + ")");
}

// Laid out on the game's own options box (OPTPOP1, 905 x 667): the face in its round frame, the rest in its stone boxes.
inline std::string PanelMenu(const std::vector<Race>& races) {
  using namespace detail;
  std::string m = PanelLua(races);
  m += "menu\n{\n\tname 'PSTF_CHARGEN'\n\tmodal\n\talign center center\n\tignoreEsc\n";
  m += "\tlabel\n\t{\n\t\tarea 0 0 905 667\n\t\tmosaic OPTPOP1\n\t}\n";
  m += "\tlabel\n\t{\n\t\tarea 109 118 100 114\n\t\tbam lua \"pstfCgFaces[pstfCg.face]\"\n\t\tsequence 0\n\t\tscaleToClip\n\t}\n";
  m += Label("374 82 100 40", "pstfTx('cg.name') .. ':'");
  m += "\tlabel\n\t{\n\t\tarea 474 82 348 40\n\t\trectangle 5\n\t\trectangle opacity 120\n\t\tenabled \"pstfCgOpen ~= nil\"\n\t}\n";
  m += "\tedit\n\t{\n\t\tname \"pstfCgNameEdit\"\n\t\tarea 482 82 336 40\n\t\tvar pstfCgName\n\t\ttext style \"edit\"\n"
       "\t\ttext point 20\n\t\ttext align left center\n\t\tmaxlines 1\n\t\tmaxchars 24\n\t}\n";
  m += Picker("race", 162, "pstfTx('cg.race') .. ': ' .. pstfTx('cg.race_' .. pstfCgRaces[pstfCg.race].id)", "#pstfCgRaces");
  m += Picker("cls", 210, "pstfTx('cg.class') .. ': ' .. pstfTx('cg.' .. pstfCgClasses[pstfCg.cls])", "#pstfCgClasses");
  m += Picker("face", 258, "pstfTx('cg.face') .. ': ' .. pstfCg.face .. ' / ' .. #pstfCgFaces", "#pstfCgFaces");
  for (int a = 0; a < kAbilities; ++a) m += AbilityRow(a);
  m += Label("110 494 340 40", "pstfTx('cg.left', pstfCgLeft())");
  m += Label("98 574 420 50", "pstfCgNote()");
  m += Button("pstfCg_create", "530 578 145 42", "pstfTx('cg.create')", "pstfCgCreate()", "pstfCgProblem() == ''");
  m += Button("pstfCg_close", "685 578 145 42", "pstfTx('cg.close')", "Infinity_PopMenu('PSTF_CHARGEN')");
  m += "}\n";
  return m;
}

struct ChargenEdit {
  std::string text;
  bool button = false, sheet = false;
};

// UI.MENU: the button on the options screen, and the record screen's picture asking us first (the engine makes it from
// the body's letters, and most bodies have none).
inline ChargenEdit EditMenu(const std::string& ui) {
  ChargenEdit e{ui};
  const std::string sheet = "mosaic lua \"characters[currentID].pstPortrait\"";
  if (const size_t p = e.text.find(sheet); p != std::string::npos) {
    e.text.replace(p, sheet.size(), "mosaic lua \"PSTF_CgSheet(currentID, characters[currentID].pstPortrait)\"");
    e.sheet = true;
  }
  const size_t at = e.text.find("name \"ESC_MENU\"");
  if (at == std::string::npos) return e;
  for (size_t p = e.text.find("\n}", at); p != std::string::npos; p = e.text.find("\n}", p + 1)) {
    const char c = p + 2 < e.text.size() ? e.text[p + 2] : '\n';
    if (c != '\n' && c != '\r') continue;
    e.text.insert(p,
                  "\n\tbutton -- pst_forever: the character maker\n\t{\n\t\tname \"PSTF_CHARGEN_BUTTON\"\n"
                  "\t\tenabled \"not optionsFromStart()\"\n\t\tarea 30 598 104 102\n\t\tbam OPTBUTT\n\t\tsequence 0\n"
                  "\t\ttext lua \"pstfTx('cg.button')\"\n\t\ttext style \"button\"\n\t\ttext point 16\n\t\tpad 16 16 16 16\n"
                  "\t\taction \"pstfCgOpen()\"\n\t}");
    e.button = true;
    break;
  }
  return e;
}

}  // namespace pstf::chargen
