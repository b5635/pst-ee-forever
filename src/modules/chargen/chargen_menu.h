// SPDX-License-Identifier: GPL-2.0-or-later
// Character maker (docs/MULTIPLAYER_PLAN.md "Character maker"): its Lua state and rules, and our buttons in the game's own menus. Pure
// text (no engine access). The rules are generated from chargen_rules.h's constants and the parsed races.tsv, so the screens
// (chargen_screens.h) and the C++ rules cannot drift. Texts: the "cg" section of core/text_en.inc.
#pragma once
#include <algorithm>
#include <cctype>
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
  // Voices 1 to 9 as in kVoices. 10 = none: only when the voice files are not installed, never offered.
  m += "pstfCgVoices = " + std::to_string(kVoiceCount) + "\npstfCgNoVoice = " + std::to_string(kVoiceCount + 1) + "\n";
  m += std::string("pstfCgHaveVoices = ") + (voices ? "true" : "false") + "\n";
  m += "pstfCgMen = 5\n";
  m += R"LUA(function pstfCgCopy(t) local c = {} for k, v in pairs(t) do c[k] = v end return c end
-- everything as it is before the first step
function pstfCgStart()
	local t = {done = 0, screen = '', about = 0, picked = {}, race = 1, cls = 1, align = 5, voice = pstfCgNoVoice,
		bought = {0, 0, 0, 0, 0, 0}, roll = pstfCgRules.least, extra = 0, rolled = false, stored = nil, stars = {0, 0, 0, 0, 0}, thief = {0, 0, 0, 0}, known = {}, mem = {}, keeps = {}, msg = ''}
	if pstfCgHaveVoices and pstfCgRaces and pstfCgRaces[1] then t.voice = pstfCgRaces[1].voice end
	return t
end
function pstfCgFresh()
	pstfCg = pstfCgStart()
	pstfCgName = ''
end
)LUA";
  m += "pstfCgRules = { base = " + std::to_string(kBase) + ", least = " + std::to_string(kRollLeast) + ", low = " + std::to_string(kScoreMin) +
       ", high = " + std::to_string(kScoreMax) + ", prime = " + std::to_string(kPrimeLeast) + ", min = " + std::to_string(kFinalMin) + ", max = " + std::to_string(kFinalMax) + " }\n";
  // own = the letter in a hero's file names; face = the portrait that goes with the look, faceNo = its number for PSTF_CgCreate
  auto own = [&](const Race& r) {
    const int h = HeroOf(BodyOf(static_cast<int>(r.anim))), face = h < 0 ? 1 : FaceOfHero(h);
    return (h < 0 ? std::string() : std::string(", own = '") + kHeroes[h].letter + "'") + ", face = 'WMP" + kFaces[face - 1].code +
           "', voice = " + std::to_string(h < 0 ? (r.gender == 2 ? 6 : 1) : kHeroes[h].voice) + ", faceNo = " + std::to_string(face) + ", doll = 'IVP" + kFaces[face - 1].sheet + "'";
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
  // kStartLevel's thief points and spells (chargen_rules.h): the known spells a mage picks per level, a priest's wisdom bonus per score
  m += "pstfCgThief = { points = " + std::to_string(kThiefPoints) + ", step = " + std::to_string(kThiefStep) + ", keys = " +
       list(kThiefSkills, [](int i) { return std::string("'") + kThiefKeys[i] + "'"; }) + " }\n";
  m += "pstfCgKnownMost = " + list(kClasses, [&](int c) {
         const auto k = KnownMost(static_cast<Class>(c));
         return list(kSpellLevels, [&](int l) { return std::to_string(k[l]); });
       }) + "\n";
  m += "pstfCgWisBonus = " + list(kFinalMax + 1, [&](int w) { return "{" + std::to_string(PriestBonus(w, 1)) + ", " + std::to_string(PriestBonus(w, 2)) + "}"; }) +
       " -- [wisdom + 1]\n";
  m += "pstfCgSkillRules = " + list(kClasses, [&](int c) {
         const SkillRule& r = SkillsOf(static_cast<Class>(c));
         return "{ points = " + std::to_string(r.points) + ", most = " + list(kSkills, [&](int i) { return std::to_string(r.most[i]); }) + " }";
       }) + "\n";
  m += R"LUA(pstfCgFresh()
pstfCgAbilities = {'str', 'dex', 'con', 'int', 'wis', 'cha'}
pstfCgClasses = {'fighter', 'thief', 'mage', 'priest'}
pstfCgPrime = {1, 2, 4, 5}
function pstfCgRace() return pstfCgRaces[pstfCg.race] end
-- bought = what each ability has over 9; roll = the total of the dice, which the plus and minus buttons only move about
function pstfCgSum()
	local n = 0
	for i = 1, 6 do n = n + pstfCgRules.base + pstfCg.bought[i] end
	return n
end
function pstfCgLeft() return pstfCg.roll - pstfCgSum() end
function pstfCgLowest(a) return a == pstfCgPrime[pstfCg.cls] and pstfCgRules.prime or pstfCgRules.low end
function pstfCgFinal(a)
	local v = pstfCgRules.base + pstfCg.bought[a] + pstfCgRace().adj[a]
	if v < pstfCgRules.min then return pstfCgRules.min end
	if v > pstfCgRules.max then return pstfCgRules.max end
	return v
end
-- strength as the game writes it: a fighter's 18 has the roll's 1 to 100 behind it (100 = 18/00)
function pstfCgScore(a)
	local v = pstfCgFinal(a)
	if a == 1 and v == 18 and pstfCg.cls == 1 and pstfCg.extra > 0 then return string.format('18/%02d', pstfCg.extra % 100) end
	return tostring(v)
end
function pstfCgCanRaise(a) return pstfCgLeft() > 0 and pstfCgRules.base + pstfCg.bought[a] < pstfCgRules.high end
function pstfCgCanLower(a) return pstfCgRules.base + pstfCg.bought[a] > pstfCgLowest(a) end
function pstfCgReroll()
	local r = {PSTF_CgRoll(pstfCg.cls)}
	pstfCg.bought, pstfCg.roll = {}, 0
	for i = 1, 6 do pstfCg.bought[i], pstfCg.roll = r[i] - pstfCgRules.base, pstfCg.roll + r[i] end
	pstfCg.extra, pstfCg.rolled = r[7], true
end
-- Store keeps the abilities as they stand, Recall brings them back, as often as wanted
function pstfCgStore() pstfCg.stored = {bought = pstfCgCopy(pstfCg.bought), roll = pstfCg.roll, extra = pstfCg.extra} end
function pstfCgRecall()
	local k = pstfCg.stored
	if k then pstfCg.bought, pstfCg.roll, pstfCg.extra = pstfCgCopy(k.bought), k.roll, k.extra end
end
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
function pstfCgVoiceOk(v) return pstfCgHaveVoices and v >= 1 and v <= pstfCgVoices end
-- a thief's points (multiples of pstfCgThief.step), the class's only
function pstfCgThiefLeft()
	if pstfCg.cls ~= 2 then return 0 end
	local used = 0
	for i = 1, #pstfCgThief.keys do used = used + pstfCg.thief[i] end
	return pstfCgThief.points - used
end
function pstfCgThiefMore(i) if pstfCgThiefLeft() >= pstfCgThief.step then pstfCg.thief[i] = pstfCg.thief[i] + pstfCgThief.step end end
function pstfCgThiefLess(i) if pstfCg.thief[i] >= pstfCgThief.step then pstfCg.thief[i] = pstfCg.thief[i] - pstfCgThief.step end end
-- spells: known (a mage's picks) and mem (one entry per memorised copy), resrefs; the level is the fifth letter (SPWI107 -> 1)
function pstfCgSpellLevel(res) return tonumber(string.sub(res, 5, 5)) or 0 end
function pstfCgCount(list, level)
	local n = 0
	for _, r in ipairs(list) do if pstfCgSpellLevel(r) == level then n = n + 1 end end
	return n
end
function pstfCgSlots(level)
	if pstfCg.cls == 3 then return level == 1 and 2 or 1 end
	if pstfCg.cls ~= 4 then return 0 end
	local w = pstfCgWisBonus[pstfCgFinal(5) + 1] or {0, 0}
	return (level == 1 and 2 or 1) + w[level]
end
function pstfCgKnownLeft(level) return pstfCgKnownMost[pstfCg.cls][level] - pstfCgCount(pstfCg.known, level) end
function pstfCgMemLeft(level) return pstfCgSlots(level) - pstfCgCount(pstfCg.mem, level) end
function pstfCgSpellsLeft() return pstfCgKnownLeft(1) + pstfCgKnownLeft(2) + pstfCgMemLeft(1) + pstfCgMemLeft(2) end
function pstfCgAlignOk(a) return pstfCg.cls ~= 2 or a % 3 ~= 1 end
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
	-- another look brings its own voice
	if key == 'race' and pstfCgRace() ~= was then
		if pstfCg.voice ~= pstfCgNoVoice then pstfCg.voice = pstfCgRace().voice end
	end
	if not pstfCgClassOk(pstfCg.cls) then pstfCg.cls = 1 end
	if pstfCg.cls ~= before then pstfCg.stars, pstfCg.thief, pstfCg.known, pstfCg.mem = {0, 0, 0, 0, 0}, {0, 0, 0, 0}, {}, {} end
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
	if pstfCgThiefLeft() > 0 then return 'thief_left', 5 end
	if pstfCgSpellsLeft() > 0 then return 'spells_left', 5 end
	if string.find(pstfCgName, '%S') == nil then return 'no_name', 7 end
	return '', 0
end
function pstfCgNamed(key, v)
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
-- PSTF_CgCreate, and the other players are told: race id, class, face, name, six bought[, alignment, five stars, voice 0..9, thief points,
-- known spells, memorised spells (each a list with commas), the 18/xx]. A guest's
-- game can't make a creature: it asks the host's (PSTF_CgAsk), and the second answer is true then.
function pstfCgMake(...)
	local a = {...}
	if e:IsMultiplayer() and not e:IsHosting() then
		table.insert(a, 11, 0)
		local why, line = PSTF_CgAsk((table.unpack or unpack)(a))
		if why == '' and line ~= nil and line ~= '' then PSTF_CgSend(line) end
		return why, true
	end
	table.insert(a, 11, e:IsMultiplayer() and 1 or 0)
	local why, line = PSTF_CgCreate((table.unpack or unpack)(a))
	if why == '' and line ~= nil and line ~= '' then PSTF_CgSend(line) end
	return why
end
function pstfCgCreate()
	if pstfCgProblem() ~= '' then return end
	local b, s = pstfCg.bought, pstfCg.stars
	local name = pstfCgName
	local why, asked = pstfCgMake(pstfCgRace().id, pstfCg.cls, pstfCgRace().faceNo, pstfCgName, b[1], b[2], b[3], b[4], b[5], b[6], pstfCg.align, s[1], s[2], s[3], s[4], s[5], pstfCg.voice % pstfCgNoVoice,
		table.concat(pstfCg.thief, ','), table.concat(pstfCg.known, ','), table.concat(pstfCg.mem, ','), pstfCg.extra)
	if why ~= '' then
		pstfCg.msg = pstfTx('cg.' .. why)
		return
	end
	if asked then Infinity_DisplayString(pstfTx('cg.asked', name)) end
	pstfCgFresh()
	Infinity_PopMenu('PSTF_CHARGEN')
end
)LUA";
  return m;
}

struct ChargenEdit {
  std::string text;
  bool button = false, sheet = false, customize = false;
};

// Reading UI.MENU's blocks: a keyword at a line's start, then { .. }. Text in "..", '..', the Lua parts in `..` and what follows -- are
// skipped when braces are counted.
namespace menu_text {

// Where the quoted text that starts at `q` ends (after its closing quote); npos if it never does.
inline size_t QuoteEnd(const std::string& t, size_t q) {
  const size_t e = t.find(t[q], q + 1);
  return e == std::string::npos ? e : e + 1;
}
// The position after the '}' that closes the block whose '{' is the first one at or after `from`; npos if none.
inline size_t BlockEnd(const std::string& t, size_t from) {
  int depth = 0;
  for (size_t i = from; i < t.size(); ++i) {
    const char c = t[i];
    if (c == '"' || c == '\'' || c == '`') {  // ` .. `: a Lua part of the file
      i = QuoteEnd(t, i);
      if (i == std::string::npos) return i;
      --i;
    } else if (c == '-' && i + 1 < t.size() && t[i + 1] == '-') {
      i = t.find('\n', i);
      if (i == std::string::npos) return i;
    } else if (c == '{') {
      ++depth;
    } else if (c == '}' && depth > 0 && --depth == 0) {
      return i + 1;
    }
  }
  return std::string::npos;
}
// Lines in [a, b) whose first word is `word` (not inside a quoted text that runs over several lines): their word's position.
inline std::vector<size_t> Keywords(const std::string& t, size_t a, size_t b, const std::string& word) {
  std::vector<size_t> out;
  bool line_start = true;
  for (size_t i = a; i < b && i < t.size(); ++i) {
    const char c = t[i];
    if (c == '\n') {
      line_start = true;
      continue;
    }
    if (c == ' ' || c == '\t' || c == '\r') continue;
    if (line_start && t.compare(i, word.size(), word) == 0) {
      const char n = i + word.size() < t.size() ? t[i + word.size()] : '\n';
      if (n == ' ' || n == '\t' || n == '\r' || n == '\n' || n == '"' || n == '\'' || n == '{') out.push_back(i);
    }
    line_start = false;
    if (c == '"' || c == '\'' || c == '`') {
      const size_t e = QuoteEnd(t, i);
      if (e == std::string::npos) break;
      i = e - 1;
    } else if (c == '-' && i + 1 < t.size() && t[i + 1] == '-') {
      const size_t e = t.find('\n', i);
      if (e == std::string::npos) break;
      i = e - 1;
    }
  }
  return out;
}
struct Block {
  size_t at, end;  // the keyword, after the closing brace
};
inline std::vector<Block> Blocks(const std::string& t, size_t a, size_t b, const std::string& word) {
  std::vector<Block> out;
  for (size_t k : Keywords(t, a, b, word))
    if (const size_t e = BlockEnd(t, k); e != std::string::npos && e <= b) out.push_back({k, e});
  return out;
}
// A property line of a block: `key "text"`, `key lua "text"`, `key 'text'`. [value from, value to) covers "lua" and the quotes.
struct Property {
  size_t key = std::string::npos, from = 0, to = 0;
  std::string value;  // without the quotes
};
inline Property Find(const std::string& block, const std::string& key) {
  Property p;
  const size_t open = block.find('{');
  if (open == std::string::npos) return p;
  for (size_t k : Keywords(block, open + 1, block.size(), key)) {
    size_t v = block.find_first_not_of(" \t\r\n", k + key.size());
    if (v == std::string::npos) continue;
    const size_t from = v;
    if (block.compare(v, 3, "lua") == 0) v = block.find_first_not_of(" \t\r\n", v + 3);
    if (v == std::string::npos || (block[v] != '"' && block[v] != '\'')) continue;  // "text style", "text align": not the text
    const size_t e = QuoteEnd(block, v);
    if (e == std::string::npos) continue;
    p.key = k, p.from = from, p.to = e, p.value = block.substr(v + 1, e - v - 2);
    return p;
  }
  return p;
}
// The indentation of the line `at` is on.
inline std::string IndentOf(const std::string& t, size_t at) {
  const size_t a = t.rfind('\n', at);
  const size_t s = a == std::string::npos ? 0 : a + 1;
  return t.substr(s, t.find_first_not_of(" \t", s) - s);
}
// Sets `key` to `value` (written as it is), or adds the line right after the opening brace.
inline void Set(std::string* block, const std::string& key, const std::string& value) {
  const Property p = Find(*block, key);
  if (p.key != std::string::npos) {
    block->replace(p.from, p.to - p.from, value);
    return;
  }
  const size_t open = block->find('{');
  const std::string nl = block->find("\r\n") != std::string::npos ? "\r\n" : "\n";
  const size_t eol = block->find('\n', open);
  const std::string indent = eol == std::string::npos ? "\t\t" : IndentOf(*block, block->find_first_not_of(" \t\r\n", eol + 1));
  block->insert(open + 1, nl + (indent.empty() ? "\t\t" : indent) + key + " " + value);
}

}  // namespace menu_text

// The record screen's Biography button: our characters get Customize there instead (appearance and voice set,
// PSTF_CG_CUSTOM); everyone else keeps the Biography button as it is. The button is found in the record screen's menu (the one
// with the sheet picture) by the word "biograph" in it, or else anywhere as the button that opens CHARACTER_BIOGRAPHY. A copy of
// it stands in its place for our characters: its area, art and look, our text and action. "" = done, otherwise why not.
inline std::string AddCustomize(std::string* ui) {
  using namespace menu_text;
  std::string& t = *ui;
  std::vector<Block> found;
  size_t sheet = t.find("characters[currentID].pstPortrait");
  if (sheet == std::string::npos) sheet = t.find("PSTF_CgSheet(currentID");
  if (sheet != std::string::npos)
    for (const Block& m : Blocks(t, 0, t.size(), "menu")) {
      if (sheet < m.at || sheet >= m.end) continue;
      for (const Block& b : Blocks(t, m.at, m.end, "button")) {
        std::string low = t.substr(b.at, b.end - b.at);
        for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (low.find("biograph") != std::string::npos) found.push_back(b);
      }
    }
  if (found.empty()) {
    std::vector<Block> menus = Blocks(t, 0, t.size(), "menu");
    for (const Block& b : Blocks(t, 0, t.size(), "button")) {
      const std::string block = t.substr(b.at, b.end - b.at);
      if (Find(block, "action").value.find("CHARACTER_BIOGRAPHY") == std::string::npos) continue;
      const bool own = std::any_of(menus.begin(), menus.end(), [&](const Block& m) {
        return b.at > m.at && b.end <= m.end && Find(t.substr(m.at, m.end - m.at), "name").value == "CHARACTER_BIOGRAPHY";
      });
      if (!own) found.push_back(b);
    }
  }
  if (found.empty()) return "no Biography button";
  if (found.size() > 1) return std::to_string(found.size()) + " Biography buttons";
  const Block b = found[0];
  std::string bio = t.substr(b.at, b.end - b.at), ours = bio;
  const Property on = Find(bio, "enabled");
  const std::string was = on.key == std::string::npos ? "" : on.value;
  Set(&bio, "enabled", "\"" + (was.empty() ? std::string() : "(" + was + ") and ") + "not pstfCgCustomizable()\"");
  Set(&ours, "name", "\"PSTF_CG_CUSTOMIZE\"");
  Set(&ours, "enabled", "\"" + (was.empty() ? std::string() : "(" + was + ") and ") + "pstfCgCustomizable()\"");
  Set(&ours, "text", "lua \"pstfTx('cg.customize')\"");
  if (Find(ours, "tooltip").key != std::string::npos) Set(&ours, "tooltip", "lua \"pstfTx('cg.customize')\"");
  Set(&ours, "action", "\"pstfCgCustomOpen()\"");
  const std::string nl = t.find("\r\n") != std::string::npos ? "\r\n" : "\n";
  t.replace(b.at, b.end - b.at, bio + nl + IndentOf(t, b.at) + ours);
  return "";
}

// UI.MENU: the button on the options screen (none on the main menu), Customize in place of Biography for our characters, and the record screen's picture asking us first (the engine makes it from
// the body's letters, and most bodies have none).
inline ChargenEdit EditMenu(const std::string& ui, std::string* customize_why = nullptr) {
  ChargenEdit e{ui};
  const std::string why = AddCustomize(&e.text);
  e.customize = why.empty();
  if (customize_why) *customize_why = why;
  const std::string sheet = "mosaic lua \"characters[currentID].pstPortrait\"";
  if (const size_t p = e.text.find(sheet); p != std::string::npos) {
    e.text.replace(p, sheet.size(), "mosaic lua \"PSTF_CgSheet(currentID, characters[currentID].pstPortrait)\"");
    e.sheet = true;
  }
  // No button on the start screen (the user's call, 2026-12-24): new characters are made in a game, from the options screen.
  const size_t at = e.text.find("name \"ESC_MENU\"");
  if (at == std::string::npos) return e;
  for (size_t p = e.text.find("\n}", at); p != std::string::npos; p = e.text.find("\n}", p + 1)) {
    const char c = p + 2 < e.text.size() ? e.text[p + 2] : '\n';
    if (c != '\n' && c != '\r') continue;
    e.text.insert(p,
                  "\n\tbutton -- pst_forever: the character maker\n\t{\n\t\tname \"PSTF_CHARGEN_BUTTON\"\n"
                  "\t\tenabled \"#pstfCgRaces > 0 and not optionsFromStart()\"\n\t\tarea 30 598 104 102\n\t\tbam OPTBUTT\n\t\tsequence 0\n"
                  "\t\ttext lua \"pstfTx('cg.button')\"\n\t\ttext style \"button\"\n\t\ttext point 16\n\t\tpad 16 16 16 16\n"
                  "\t\tclickable lua \"pstfCgMayOpen()\"\n\t\ttooltip lua \"pstfCgButtonTip()\"\n\t\taction \"pstfCgOpen()\"\n\t}");
    e.button = true;
    break;
  }
  return e;
}

}  // namespace pstf::chargen
