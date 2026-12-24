// SPDX-License-Identifier: GPL-2.0-or-later
// Character maker (docs/MULTIPLAYER_PLAN.md "Character maker"): its Lua state and rules, and our buttons in the game's own menus. Pure
// text (no engine access). The rules are generated from chargen_rules.h's constants and the parsed races.tsv, so the screens
// (chargen_screens.h) and the C++ rules cannot drift. Texts: the "cg" section of core/text_en.inc.
#pragma once
#include <string>
#include <vector>

#include "modules/chargen/chargen_body.h"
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

inline std::string PanelLua(const std::vector<Race>& races, bool voices = false) {
  auto list = [](int n, auto&& f) {
    std::string t = "{";
    for (int i = 0; i < n; ++i) t += (i ? ", " : "") + f(i);
    return t + "}";
  };
  std::string m = "pstfCgName = ''\n";
  // Voices 1 to 9 as in kVoices, 10 = none.
  m += std::string("pstfCgNoVoice = 10\npstfCgHaveVoices = ") + (voices ? "true" : "false") + "\n";
  m += "pstfCgMen = 5\n";
  m += R"LUA(-- everything as it is before the first step
function pstfCgStart()
	local t = {done = 0, screen = '', about = 0, picked = {}, race = 1, cls = 1, align = 5, voice = pstfCgNoVoice,
		bought = {0, 0, 0, 0, 0, 0}, stars = {0, 0, 0, 0, 0}, msg = ''}
	if pstfCgHaveVoices and pstfCgRaces and pstfCgRaces[1] then t.voice = pstfCgRaces[1].woman and pstfCgMen + 1 or 1 end
	return t
end
function pstfCgFresh()
	pstfCg = pstfCgStart()
	pstfCgName = ''
end
)LUA";
  m += "pstfCgRules = { base = " + std::to_string(kBase) + ", pool = " + std::to_string(kPool) + ", buyMax = " +
       std::to_string(kBuyMax) + ", min = " + std::to_string(kFinalMin) + ", max = " + std::to_string(kFinalMax) + " }\n";
  // own = the letter in a hero's file names; face = the portrait that goes with the look, faceNo = its number for PSTF_CgCreate
  auto own = [&](const Race& r) {
    const int h = HeroOf(BodyOf(static_cast<int>(r.anim))), face = h < 0 ? 1 : FaceOfHero(h);
    return (h < 0 ? std::string() : std::string(", own = '") + kHeroes[h].letter + "'") + ", face = 'WMP" + kFaces[face - 1].code +
           "', faceNo = " + std::to_string(face) + ", doll = 'IVP" + kFaces[face - 1].sheet + "'";
  };
  m += "pstfCgRaces = {\n";
  for (const Race& r : races) {
    m += "\t{ id = " + LuaQuote(r.id) + ", casts = " + (r.casts ? "true" : "false") + ", fighter = " + (r.fighter_only ? "true" : "false") +
         ", woman = " + (r.gender == 2 ? "true" : "false") + own(r) + ", adj = " +
         list(kAbilities, [&](int a) { return std::to_string(r.adj[a]); }) + " },\n";
  }
  m += "}\n";
  m += "pstfCgSkills = " + list(kSkills, [](int i) { return std::string("'") + kSkillFacts[i].key + "'"; }) + "\n";
  m += "pstfCgAligns = " + list(9, [](int i) { return std::string("'") + kAlignmentKeys[i] + "'"; }) + "\n";
  m += "pstfCgSkillRules = " + list(kClasses, [&](int c) {
         const SkillRule& r = SkillsOf(static_cast<Class>(c));
         return "{ points = " + std::to_string(r.points) + ", most = " + list(kSkills, [&](int i) { return std::to_string(r.most[i]); }) + " }";
       }) + "\n";
  m += R"LUA(pstfCgFresh()
pstfCgAbilities = {'str', 'dex', 'con', 'int', 'wis', 'cha'}
pstfCgClasses = {'fighter', 'thief', 'mage', 'priest'}
pstfCgPrime = {1, 2, 4, 5}
function pstfCgRace() return pstfCgRaces[pstfCg.race] end
function pstfCgLeft()
	local used = 0
	for i = 1, 6 do used = used + pstfCg.bought[i] end
	return pstfCgRules.pool - used
end
function pstfCgFinal(a)
	local v = pstfCgRules.base + pstfCg.bought[a] + pstfCgRace().adj[a]
	if v < pstfCgRules.min then return pstfCgRules.min end
	if v > pstfCgRules.max then return pstfCgRules.max end
	return v
end
function pstfCgCanRaise(a) return pstfCgLeft() > 0 and pstfCgRules.base + pstfCg.bought[a] < pstfCgRules.buyMax end
function pstfCgCanLower(a) return pstfCg.bought[a] > 0 end
function pstfCgRaise(a) if pstfCgCanRaise(a) then pstfCg.bought[a] = pstfCg.bought[a] + 1 end end
function pstfCgLower(a) if pstfCgCanLower(a) then pstfCg.bought[a] = pstfCg.bought[a] - 1 end end
function pstfCgStarsLeft()
	local used = 0
	for i = 1, #pstfCgSkills do used = used + pstfCg.stars[i] end
	return pstfCgSkillRules[pstfCg.cls].points - used
end
function pstfCgCanLearn(i) return pstfCgStarsLeft() > 0 and pstfCg.stars[i] < pstfCgSkillRules[pstfCg.cls].most[i] end
function pstfCgCanForget(i) return pstfCg.stars[i] > 0 end
function pstfCgLearn(i) if pstfCgCanLearn(i) then pstfCg.stars[i] = pstfCg.stars[i] + 1 end end
function pstfCgForget(i) if pstfCgCanForget(i) then pstfCg.stars[i] = pstfCg.stars[i] - 1 end end
function pstfCgClassOk(c)
	if c ~= 1 and pstfCgRace().fighter then return false end
	return c < 3 or pstfCgRace().casts -- mage and priest
end
function pstfCgVoiceOk(v) return pstfCgHaveVoices or v == pstfCgNoVoice end
function pstfCgAlignOk(a) return pstfCg.cls ~= 2 or a > 3 end
-- a choice that rules out a later one puts that one back
function pstfCgPick(key, v)
	if key == 'cls' and not pstfCgClassOk(v) then return end
	if key == 'align' and not pstfCgAlignOk(v) then return end
	local before = pstfCg.cls
	local was = pstfCgRace()
	if key == 'voice' and not pstfCgVoiceOk(v) then return end
	pstfCg[key] = v
	pstfCg.msg = ''
	if key == 'voice' then PSTF_CgVoice(v) end
	-- another look brings a man's or a woman's voice
	if key == 'race' and pstfCgRace() ~= was then
		if pstfCgRace().woman ~= was.woman and pstfCg.voice ~= pstfCgNoVoice then pstfCg.voice = pstfCgRace().woman and pstfCgMen + 1 or 1 end
	end
	if not pstfCgClassOk(pstfCg.cls) then pstfCg.cls = 1 end
	if pstfCg.cls ~= before then pstfCg.stars = {0, 0, 0, 0, 0} end
	if not pstfCgAlignOk(pstfCg.align) then pstfCg.align = 5 end
end
-- what is still wrong, and the step it belongs to
function pstfCgProblem()
	if pstfCg.cls >= 3 and not pstfCgRace().casts then return 'no_caster', 2 end
	if pstfCg.cls ~= 1 and pstfCgRace().fighter then return 'fighter_only', 2 end
	if not pstfCgAlignOk(pstfCg.align) then return 'no_lawful', 3 end
	if pstfCgLeft() > 0 then return 'points_left', 4 end
	if pstfCgFinal(pstfCgPrime[pstfCg.cls]) < 9 then return 'prime', 4 end
	if pstfCgStarsLeft() > 0 then return 'stars_left', 5 end
	if string.find(pstfCgName, '%S') == nil then return 'no_name', 7 end
	return '', 0
end
function pstfCgNamed(key, v)
	if key == 'race' then return pstfTx('cg.race_' .. pstfCgRaces[v].id) end
	if key == 'cls' then return pstfTx('cg.' .. pstfCgClasses[v]) end
	if key == 'voice' then
		if v == pstfCgNoVoice then return pstfTx('cg.voice_none') end
		return v > pstfCgMen and pstfTx('cg.voice_female', v - pstfCgMen) or pstfTx('cg.voice_male', v)
	end
	return pstfTx('cg.align_' .. pstfCgAligns[v])
end
-- the picture: bare hands, whatever they will carry
function pstfCgDoll()
	if pstfCgRace().own then return 'IVP' .. pstfCgRace().own .. 'LF' end
	return pstfCgRace().doll
end
-- every chat line that comes in: the host's new character
local pstfCgChat = mpOnChatMessage
function mpOnChatMessage(message)
	if pstfCgChat ~= nil then pstfCgChat(message) end
	PSTF_CgReceive(message)
end
-- PSTF_CgCreate, and the other players are told: race id, class, face, name, six bought[, alignment, five stars, voice 0..9]
function pstfCgMake(...)
	local a = {...}
	table.insert(a, 11, e:IsMultiplayer() and 1 or 0)
	local why, line = PSTF_CgCreate((table.unpack or unpack)(a))
	if why == '' and line ~= nil and line ~= '' then Infinity_SendChatMessage(pstfTx('cg.announce', a[4]) .. ' ' .. line, true) end
	return why
end
function pstfCgCreate()
	if pstfCgProblem() ~= '' then return end
	if e:IsMultiplayer() and not e:IsHosting() then
		pstfCg.msg = pstfTx('cg.host_only')
		return
	end
	local b, s = pstfCg.bought, pstfCg.stars
	local why = pstfCgMake(pstfCgRace().id, pstfCg.cls, pstfCgRace().faceNo, pstfCgName, b[1], b[2], b[3], b[4], b[5], b[6], pstfCg.align, s[1], s[2], s[3], s[4], s[5], pstfCg.voice % pstfCgNoVoice)
	if why ~= '' then
		pstfCg.msg = pstfTx('cg.' .. why)
		return
	end
	pstfCgFresh()
	Infinity_PopMenu('PSTF_CHARGEN')
end
)LUA";
  return m;
}

struct ChargenEdit {
  std::string text;
  bool button = false, sheet = false, start = false;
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
  // The start screen: a button, and who is waiting for a game. Before its closing brace, a "}" alone at the line's start.
  size_t main = e.text.find("name 'START_MAIN'");
  while (main != std::string::npos) {
    main = e.text.find("\n}", main);
    if (main == std::string::npos) break;
    const char c = main + 2 < e.text.size() ? e.text[main + 2] : '\n';
    if (c == '\n' || c == '\r') {
      e.text.insert(main,
                    "\n\tbutton -- pst_forever: the character maker\n\t{\n\t\tname \"PSTF_CHARGEN_START\"\n\t\tenabled \"#pstfCgRaces > 0\"\n"
                    "\t\tarea 748 674 170 40\n\t\tbam SHRTBUTT\n\t\tsequence 0\n\t\ttext lua \"pstfTx('cg.button')\"\n\t\ttext style \"button\"\n"
                    "\t\taction \"pstfCgOpen(true)\"\n\t}\n\tlabel\n\t{\n\t\tenabled \"pstfCgWaiting\"\n\t\tarea 592 716 420 24\n"
                    "\t\ttext lua \"pstfCgStartLine()\"\n\t\ttext style \"label\"\n\t\ttext align center center\n\t\tignoreEvents\n\t}");
      e.start = true;
      break;
    }
    ++main;
  }
  const size_t at = e.text.find("name \"ESC_MENU\"");
  if (at == std::string::npos) return e;
  for (size_t p = e.text.find("\n}", at); p != std::string::npos; p = e.text.find("\n}", p + 1)) {
    const char c = p + 2 < e.text.size() ? e.text[p + 2] : '\n';
    if (c != '\n' && c != '\r') continue;
    e.text.insert(p,
                  "\n\tbutton -- pst_forever: the character maker\n\t{\n\t\tname \"PSTF_CHARGEN_BUTTON\"\n"
                  "\t\tenabled \"#pstfCgRaces > 0 and not optionsFromStart()\"\n\t\tarea 30 598 104 102\n\t\tbam OPTBUTT\n\t\tsequence 0\n"
                  "\t\ttext lua \"pstfTx('cg.button')\"\n\t\ttext style \"button\"\n\t\ttext point 16\n\t\tpad 16 16 16 16\n"
                  "\t\taction \"pstfCgOpen()\"\n\t}");
    e.button = true;
    break;
  }
  return e;
}

}  // namespace pstf::chargen
