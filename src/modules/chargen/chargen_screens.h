// SPDX-License-Identifier: GPL-2.0-or-later
// The character maker's screens, laid out as Icewind Dale's character generation: a main screen with the steps on the left, the
// character so far in the middle and the picture on the right; every step opens a screen of its own over it (a list with a
// description, rows with plus and minus, the picture between two arrows, the name). Art: tools/make_chargen_ui.py, in the same UI px.
// Icewind Dale's Gender and Race steps are left out: everyone made here is human, and the appearance brings the gender.
// Pure text (no engine access); rules and state: chargen_menu.h.
#pragma once
#include <string>
#include <vector>

#include "modules/chargen/chargen_menu.h"

namespace pstf::chargen {

constexpr int kSteps = 6;
// Descriptions and most names are the game's own lines (dialog.tlk): the Enhanced Edition engine's creation texts, the same ones Icewind Dale
// shows, and Torment's own descriptions where it has any (abilities, alignments). Shown by their number: always in the player's language, and
// no copy of them here. A class shows the game's whole line, its own CLASS FEATURES list too (the user's call, 2026-12-24, though that list
// tells Icewind Dale's rules); our list (cg.feat_*: PROFS, PROFSMAX, WEAPPROF, THIEFSKL, BACKSTAB, HP*.2DA) is only for a line the game file
// does not have. A few English phrases are changed (pstfCgFixes).
constexpr int kBookSlots = 36, kMemorySlots = 12;  // the spell screens' frames
constexpr int kListRows = 9;  // the longest lists: nine alignments, nine voices (there is no "None")

inline std::string ScreensLua() {
  std::string m;
  m += R"LUA(pstfCgHub = {'class', 'alignment', 'abilities', 'skills', 'race', 'name'}
pstfCgRefs = {title = 19233, intro = 68771, class = 68777, alignment = 68750, voice = 68787, skills = 68886, slot1 = 69259, slot2 = 69260, slot3 = 69261,
	classes = {68798, 68916, 68862, 68778}, aligns = {33657, 33927, 33928, 33929, 33948, 33949, 33950, 33951, 33952},
	abilities = {18489, 18487, 18491, 18488, 18490, 1903}, points = 18492,
	book = 69328, memMage = 69425, memPriest = 69426, auto = 69108, bookAbout = 68774, memAbout = 68868}
-- a line of the game's text
-- The main menu has no game that fills in "he" and "his"; put back to nothing afterwards, so a game never sees ours. A blank line between
-- paragraphs, as Icewind Dale has; lists stay together.
pstfCgWords = {PRO_HESHE = 'heshe', PRO_HISHER = 'hisher', PRO_HIMHER = 'himher', PRO_MANWOMAN = 'manwoman'}
function pstfCgRef(n)
	if pstfCgFromStart then for k, w in pairs(pstfCgWords) do Infinity_SetToken(k, pstfTx('cg.' .. w)) end end
	local s = string.gsub(Infinity_FetchString(n) or '', '\195\162\226\130\172\226\128\157', '\226\128\148') -- a dash, encoded twice in the game's file
	if pstfCgFromStart then for k in pairs(pstfCgWords) do Infinity_SetToken(k, '') end end
	return (string.gsub(string.gsub(s, '^%s+', ''), '\n+([^\n\226 ])', '\n\n%1'))
end
pstfCgFixes = {
	intro = {{'Gender', 'Class'}},
	class4 = {{'CLERIC', 'PRIEST'}, {'Cleric', 'Priest'}},
	alignment = {{' If you stray severely from your alignment during the course of the game, there will be consequences.', ''}},
	ability3 = {{", and in the Nameless One's case, a faster regeneration rate as well", ''}},
	skills = {{'up to five times', 'up to five times (three times at level 3)'}, {'; check the manual for more information', ''}, {'to his race and class', 'to his class'}},
}
function pstfCgFixed(s, key) -- plain text, every place
	for _, f in ipairs(pstfCgFixes[key] or {}) do
		s = string.gsub(s, (string.gsub(f[1], '%p', '%%%0')), (string.gsub(f[2], '%%', '%%%%')))
	end
	return s
end
function pstfCgAboutClass(c) return pstfCgFixed(pstfCgRef(pstfCgRefs.classes[c]), 'class' .. c) end -- there in all its languages
-- a button's or label's word in the game's own text (L_*.LUA); all capitals there: like the others here where that is safe to undo
function pstfCgUi(key)
	local s = getUiString(key)
	if string.find(s, '[\128-\255%l]') then return s end
	return string.sub(s, 1, 1) .. string.lower(string.sub(s, 2))
end
-- a line with <number> in it, its first paragraph (the others are about specialists and a button)
function pstfCgCountRef(n, count)
	Infinity_SetToken('number', tostring(count))
	return (string.gsub(string.gsub(pstfCgRef(n), '\n.*', ''), '<number>', tostring(count)))
end
function pstfCgIntro() -- its first paragraph (the second is about importing), for a creation that starts with the class
	return pstfCgFixed(string.gsub(pstfCgRef(pstfCgRefs.intro), '\n.*', ''), 'intro')
end
pstfCgKeys = {class = 'cls', alignment = 'align', voice = 'voice'}
pstfCgMenus = {class = 'PSTF_CG_LIST', alignment = 'PSTF_CG_LIST', voice = 'PSTF_CG_LIST', abilities = 'PSTF_CG_POINTS',
	skills = 'PSTF_CG_POINTS', thief = 'PSTF_CG_POINTS', known = 'PSTF_CG_SPELLS', memorise = 'PSTF_CG_SPELLS', race = 'PSTF_CG_CUSTOM',
	name = 'PSTF_CG_NAME'}
-- The Skills step goes on with the class's own screens, as Baldur's Gate II's does for a character made at a higher level: a thief's
-- thieving points, a mage's spells to know and then to memorise, a priest's to memorise.
-- One screen for each spell level.
function pstfCgNextScreen(s, level)
	if s == 'skills' then return ({nil, 'thief', 'known', 'memorise'})[pstfCg.cls], 1 end
	if s == 'known' or s == 'memorise' then
		if level == 1 then return s, 2 end
		if s == 'known' then return 'memorise', 1 end
	end
end
function pstfCgPrevScreen(s, level)
	if s == 'thief' then return 'skills', 1 end
	if s == 'known' or s == 'memorise' then
		if level == 2 then return s, 1 end
		if s == 'memorise' and pstfCg.cls == 3 then return 'known', 2 end
		return 'skills', 1
	end
end
pstfCgFromStart = false
pstfCgWaiting = false
-- the main screen
function pstfCgOpen(start)
	if start ~= true and not pstfCgMayOpen() then return end
	pstfCg.msg = ''
	pstfCgFromStart = start == true
	if pstfCgWaiting then -- finished at the main menu, no game yet: it can still be changed
		pstfCgWaiting = false
		PSTF_CgWait(0)
	end
	Infinity_PushMenu('PSTF_CHARGEN')
end
function pstfCgClose()
	pstfCg.msg = ''
	Infinity_PopMenu('PSTF_CHARGEN')
end
-- no new character while there is a fight
function pstfCgMayOpen() return (PSTF_CgFight()) ~= 1 end
function pstfCgButtonTip() return pstfCgMayOpen() and pstfTx('cg.button') or pstfTx('cg.in_fight') end
function pstfCgHubText(i) return pstfTx('cg.step_' .. pstfCgHub[i]) end
function pstfCgHubOn(i) return pstfCg.done + 1 == i end
function pstfCgHubGo(i) if pstfCgHubOn(i) then pstfCgShow(pstfCgHub[i]) end end
-- a step taken back forgets its choice, as if it had not been opened
function pstfCgForgetStep(i)
	local s = pstfCgHub[i]
	local f = pstfCgStart()
	if s == 'class' then pstfCg.cls = f.cls end
	if s == 'alignment' then pstfCg.align = f.align end
	if s == 'abilities' then pstfCg.bought, pstfCg.roll, pstfCg.extra, pstfCg.rolled, pstfCg.stored = f.bought, f.roll, f.extra, false, nil end
	if s == 'skills' or s == 'class' then pstfCg.stars, pstfCg.thief, pstfCg.known, pstfCg.mem = f.stars, f.thief, f.known, f.mem end
	if s == 'abilities' then pstfCg.mem = f.mem end -- wisdom gives a priest its slots
	if s == 'race' then pstfCg.race = f.race pstfCg.voice = f.voice end
	if s == 'name' then pstfCgName = '' end
	pstfCg.picked[s] = nil
	if s == 'race' then pstfCg.picked.voice = nil end
end
function pstfCgHubBack()
	if pstfCg.done < 1 then return end
	pstfCg.msg = ''
	pstfCgForgetStep(pstfCg.done)
	pstfCg.done = pstfCg.done - 1
end
function pstfCgOver()
	if pstfCg.done == 0 then pstfCgClose() else pstfCgFresh() end
end
function pstfCgReady() return pstfCg.done == #pstfCgHub and (pstfCgProblem()) == '' end
-- at the main menu there is no party yet: the character waits for the next game (PSTF_CgWait: pstfCgArrive is called then)
function pstfCgAccept()
	if not pstfCgReady() then return end
	if not pstfCgFromStart then return pstfCgCreate() end
	pstfCgWaiting = true
	PSTF_CgWait(1)
	pstfCgClose()
end
function pstfCgArrive()
	if not pstfCgWaiting then return end
	pstfCgWaiting = false
	pstfCgFromStart = false
	local name = pstfCgName
	pstfCgCreate()
	if pstfCg.msg ~= '' then Infinity_DisplayString(name .. ': ' .. pstfCg.msg) end
end
function pstfCgStartLine() return pstfCgWaiting and pstfTx('cg.waiting', pstfCgName) or '' end
function pstfCgSummary()
	if pstfCg.done == 0 then return pstfCgIntro() end
	local t = {}
	local function add(s) t[#t + 1] = s end
	if pstfCg.done >= 6 then add(pstfCgName) add('') end
	add(pstfTx('cg.step_class') .. ': ' .. pstfCgNamed('cls', pstfCg.cls))
	if pstfCg.done >= 2 then add(pstfTx('cg.step_alignment') .. ': ' .. pstfCgNamed('align', pstfCg.align)) end
	if pstfCg.done >= 3 then
		add('')
		for a = 1, 6 do add(pstfTx('cg.' .. pstfCgAbilities[a]) .. ': ' .. pstfCgScore(a)) end
	end
	if pstfCg.done >= 4 then
		add('')
		for i = 1, #pstfCgSkills do
			if pstfCg.stars[i] > 0 then add(pstfTx('cg.skill_' .. pstfCgSkills[i]) .. ' ' .. string.rep('+', pstfCg.stars[i])) end
		end
		if pstfCg.cls == 2 then
			add('')
			for i, k in ipairs(pstfCgThief.keys) do add(pstfTx('cg.thief_' .. k) .. ': ' .. pstfCg.thief[i]) end
		end
		if #pstfCg.mem > 0 then
			add('')
			if #pstfCg.known > 0 then add(pstfTx('cg.step_known') .. ': ' .. pstfCgSpellNames(pstfCg.known)) end
			add(pstfTx('cg.step_memorise') .. ': ' .. pstfCgSpellNames(pstfCg.mem))
		end
	end
	if pstfCg.done >= 5 then
		add('')
		add(pstfTx('cg.step_voice') .. ': ' .. pstfCgNamed('voice', pstfCg.voice))
	end
	if pstfCg.msg ~= '' then add('') add(pstfCg.msg) end
	return table.concat(t, '\n')
end
-- a step's screen: Back puts everything back as it was when the screen opened, Done keeps it
-- what a screen of a step started with, one for each screen open in the step (Back goes to the one before)
function pstfCgShow(screen, again, level)
	if not again then
		table.insert(pstfCg.keeps, {cls = pstfCg.cls, align = pstfCg.align, race = pstfCg.race, voice = pstfCg.voice, name = pstfCgName,
			bought = pstfCgCopy(pstfCg.bought), roll = pstfCg.roll, extra = pstfCg.extra, rolled = pstfCg.rolled, stored = pstfCg.stored, stars = pstfCgCopy(pstfCg.stars), picked = pstfCgCopy(pstfCg.picked),
			thief = pstfCgCopy(pstfCg.thief), known = pstfCgCopy(pstfCg.known), mem = pstfCgCopy(pstfCg.mem)})
	end
	pstfCg.screen = screen
	pstfCg.about = 0
	pstfCgSp.level, pstfCgSp.about = level or 1, nil
	if screen == 'abilities' and not pstfCg.rolled then pstfCgReroll() end
	if screen == 'race' then pstfCuStart() end
	Infinity_PushMenu(pstfCgMenus[screen])
	if screen == 'name' then Infinity_FocusTextEdit('pstfCgNameEdit') end
end
function pstfCgHide()
	local s = pstfCg.screen
	if s == 'voice' or s == 'race' then PSTF_CgVoice(0) end
	pstfCg.screen = ''
	Infinity_PopMenu(pstfCgMenus[s])
	return s
end
function pstfCgBack()
	if pstfCg.screen == '' then return end
	local k = table.remove(pstfCg.keeps) or pstfCgStart()
	pstfCg.cls, pstfCg.align, pstfCg.race, pstfCg.voice = k.cls, k.align, k.race, k.voice
	pstfCg.bought, pstfCg.stars, pstfCg.picked, pstfCgName = k.bought, k.stars, k.picked, k.name
	pstfCg.thief, pstfCg.known, pstfCg.mem = k.thief, k.known, k.mem
	pstfCg.roll, pstfCg.extra, pstfCg.rolled, pstfCg.stored = k.roll, k.extra, k.rolled, k.stored
	local back, level = pstfCgPrevScreen(pstfCgHide(), pstfCgSp.level)
	if back then pstfCgShow(back, true, level) end
end
function pstfCgMayDone()
	local s = pstfCg.screen
	if s == 'class' or s == 'alignment' then return pstfCg.picked[s] == true end
	if s == 'abilities' then return pstfCgLeft() == 0 and pstfCgFinal(pstfCgPrime[pstfCg.cls]) >= pstfCgRules.prime end
	if s == 'skills' then return pstfCgStarsLeft() == 0 end
	if s == 'thief' then return pstfCgThiefLeft() == 0 end
	if s == 'known' or s == 'memorise' then return pstfCgSpellsToPick() == 0 end
	if s == 'name' then return string.find(pstfCgName, '%S') ~= nil end
	return s ~= ''
end
function pstfCgDone()
	if not pstfCgMayDone() then return end
	local next, level = pstfCgNextScreen(pstfCgHide(), pstfCgSp.level)
	if next then return pstfCgShow(next, false, level) end
	pstfCg.keeps = {}
	pstfCg.done = pstfCg.done + 1
end
)LUA";
  m += R"LUA(function pstfCgTitle() return pstfCg.screen == '' and '' or pstfTx('cg.step_' .. pstfCg.screen) end
-- the list screens
function pstfCgListKey() return pstfCgKeys[pstfCg.screen] end
function pstfCgListCount()
	local k = pstfCgListKey()
	if k == 'cls' then return #pstfCgClasses end
	if k == 'align' then return #pstfCgAligns end
	return k == 'voice' and pstfCgVoices or 0
end
function pstfCgRowShown(i) return i <= pstfCgListCount() end
function pstfCgRowText(i) return pstfCgRowShown(i) and pstfCgNamed(pstfCgListKey(), i) or '' end
function pstfCgRowOk(i)
	local k = pstfCgListKey()
	if k == 'cls' then return pstfCgClassOk(i) end
	if k == 'align' then return pstfCgAlignOk(i) end
	return k == 'voice' and pstfCgVoiceOk(i)
end
function pstfCgRowPicked(i)
	local k = pstfCgListKey()
	return k ~= nil and pstfCg[k] == i and (k == 'voice' or pstfCg.picked[pstfCg.screen] == true)
end
function pstfCgRowLit(i) return pstfCgRowPicked(i) and 1 or 0 end
function pstfCgRowPick(i)
	if not pstfCgRowShown(i) or not pstfCgRowOk(i) then return end
	pstfCgPick(pstfCgListKey(), i)
	pstfCg.picked[pstfCg.screen] = true
end
function pstfCgListAbout()
	local s = pstfCg.screen
	if s == 'voice' then return pstfCgHaveVoices and pstfCgRef(pstfCgRefs.voice) or pstfTx('cg.no_voices') end
	if s == 'class' then return pstfCg.picked[s] and pstfCgAboutClass(pstfCg.cls) or pstfCgRef(pstfCgRefs.class) end
	return pstfCg.picked[s] and pstfCgRef(pstfCgRefs.aligns[pstfCg.align]) or pstfCgFixed(pstfCgRef(pstfCgRefs.alignment), 'alignment')
end
-- the screens with plus and minus: abilities and weapon skills
function pstfCgOn(s) return pstfCg.screen == s end
function pstfCgAt(i) pstfCg.about = i end
function pstfCgPointName(i)
	if pstfCgOn('skills') then return i <= #pstfCgSkills and pstfTx('cg.skill_' .. pstfCgSkills[i]) or '' end
	if pstfCgOn('thief') then return i <= #pstfCgThief.keys and pstfTx('cg.thief_' .. pstfCgThief.keys[i]) or '' end
	return pstfTx('cg.' .. pstfCgAbilities[i])
end
function pstfCgPointShown(i)
	return pstfCgOn('abilities') or (pstfCgOn('skills') and i <= #pstfCgSkills) or (pstfCgOn('thief') and i <= #pstfCgThief.keys)
end
function pstfCgPointValue(i)
	if pstfCgOn('thief') then return i <= #pstfCgThief.keys and tostring(pstfCg.thief[i]) or '' end
	return pstfCgOn('abilities') and pstfCgScore(i) or ''
end
function pstfCgPipShown(i, n) return pstfCgOn('skills') and i <= #pstfCgSkills and pstfCgSkillRules[pstfCg.cls].most[i] >= n end
function pstfCgPipLit(i, n) return (pstfCg.stars[i] or 0) >= n and 1 or 0 end
function pstfCgMayMore(i)
	if pstfCgOn('skills') then return i <= #pstfCgSkills and pstfCgCanLearn(i) end
	if pstfCgOn('thief') then return i <= #pstfCgThief.keys and pstfCgThiefLeft() >= pstfCgThief.step end
	return pstfCgCanRaise(i)
end
function pstfCgMayLess(i)
	if pstfCgOn('skills') then return i <= #pstfCgSkills and pstfCgCanForget(i) end
	if pstfCgOn('thief') then return i <= #pstfCgThief.keys and pstfCg.thief[i] >= pstfCgThief.step end
	return pstfCgCanLower(i)
end
function pstfCgMore(i)
	pstfCgAt(i)
	if pstfCgOn('skills') then pstfCgLearn(i) elseif pstfCgOn('thief') then pstfCgThiefMore(i) else pstfCgRaise(i) end
end
function pstfCgLess(i)
	pstfCgAt(i)
	if pstfCgOn('skills') then pstfCgForget(i) elseif pstfCgOn('thief') then pstfCgThiefLess(i) else pstfCgLower(i) end
end
-- the plus and minus buttons: a click is one point; held down, more follow, 14 a second at most. The engine runs actionHold
-- from the 22nd frame on with the button down (lin 57F740) and the action when it is let go, which must not add one more after a hold.
pstfCgHeld = {}
function pstfCgHold(by, i)
	local h, now = pstfCgHeld, Infinity_GetClockTicks()
	if h.by ~= by or h.i ~= i or now - h.seen > 250 then h.by, h.i, h.next, h.ran = by, i, now, false end
	h.seen = now
	if now < h.next then return end
	h.next, h.ran = now + 70, true
	if by > 0 then pstfCgMore(i) else pstfCgLess(i) end
end
function pstfCgPress(by, i)
	local h = pstfCgHeld
	local held = h.ran and h.by == by and h.i == i and Infinity_GetClockTicks() - h.seen <= 250
	pstfCgHeld = {}
	if held then return end
	if by > 0 then pstfCgMore(i) else pstfCgLess(i) end
end
function pstfCgTotalText() return pstfCgOn('abilities') and pstfCgUi('TOTAL_ROLL_NORMAL') .. ':' or pstfTx('cg.slots') end
function pstfCgTotal() return pstfCgOn('abilities') and tostring(pstfCg.roll) or '' end
function pstfCgPoints()
	if pstfCgOn('thief') then return pstfCgThiefLeft() end
	return pstfCgOn('skills') and pstfCgStarsLeft() or pstfCgLeft()
end
function pstfCgReset()
	local f = pstfCgStart()
	if pstfCgOn('skills') then pstfCg.stars = f.stars elseif pstfCgOn('thief') then pstfCg.thief = f.thief end
end
function pstfCgPointsAbout()
	local i = pstfCg.about
	if pstfCgOn('thief') then return pstfTx('cg.thief_about', pstfCgThief.points, pstfCgThief.step) end
	if pstfCgOn('skills') then -- the table of slots: only what a new character can reach
		Infinity_SetToken('DOTS1', '+ ' .. pstfCgRef(pstfCgRefs.slot1))
		Infinity_SetToken('DOTS2', '++ ' .. pstfCgRef(pstfCgRefs.slot2))
		Infinity_SetToken('DOTS3', pstfCgPipShown(1, 3) and '+++ ' .. pstfCgRef(pstfCgRefs.slot3) or '')
		for n = 4, 5 do Infinity_SetToken('DOTS' .. n, '') end
		return pstfCgFixed(pstfCgRef(pstfCgRefs.skills), 'skills')
	end
	if i == 0 then return pstfCgRef(pstfCgRefs.points) end
	return string.gsub(pstfCgFixed(pstfCgRef(pstfCgRefs.abilities[i]), 'ability' .. i), '%s+$', '') .. '\n\n' ..
		pstfTx('cg.minimum', pstfCgLowest(i) + pstfCgRace().adj[i]) .. '\n' .. pstfTx('cg.maximum', pstfCgRules.high + pstfCgRace().adj[i])
end
-- the look: the next one either way that can be of the chosen class, round the end
function pstfCgTurn(by)
	local n = #pstfCgRaces
	for i = 1, n do
		local r = (pstfCg.race - 1 + by * i) % n + 1
		local fits = (pstfCg.cls == 1 or not pstfCgRaces[r].fighter) and (pstfCg.cls < 3 or pstfCgRaces[r].casts)
		if fits then return pstfCgPick('race', r) end
	end
end
-- The spell screens (PSTF_CG_SPELLS), as Icewind Dale has them: first a mage's book, then what a caster memorises, a screen for each spell
-- level: the icons in a grid on the left, a click picks one or puts it back, on the right what to do and then the clicked spell's text.
-- The spells are the ones this game has (PSTF_CgSpells: resref, level, name and description text numbers, icon).
pstfCgSp = {level = 1, about = nil}
function pstfCgSpellList()
	if pstfCgSpellCache == nil then
		pstfCgSpellCache = {}
		for res, lv, name, desc, icon in string.gmatch(PSTF_CgSpells() or '', '([^,;]+),(%d+),(-?%d+),(-?%d+),([^,;]*);') do
			table.insert(pstfCgSpellCache, {res = res, level = tonumber(lv), name = tonumber(name), desc = tonumber(desc), icon = icon})
		end
	end
	return pstfCgSpellCache
end
function pstfCgSpellOf(res)
	for _, x in ipairs(pstfCgSpellList()) do if x.res == res then return x end end
end
function pstfCgSpellName(res)
	local x = pstfCgSpellOf(res)
	local s = x and x.name >= 0 and Infinity_FetchString(x.name) or ''
	return s ~= '' and s or res
end
function pstfCgSpellNames(list)
	local t = {}
	for _, r in ipairs(list) do t[#t + 1] = pstfCgSpellName(r) end
	return table.concat(t, ', ')
end
function pstfCgHas(list, res)
	local n = 0
	for _, r in ipairs(list) do if r == res then n = n + 1 end end
	return n
end
-- the spells the screen offers at its level: to know, every mage spell; to memorise, a mage's known ones or every priest spell
function pstfCgSpellRows()
	local t = {}
	local lv = pstfCgSp.level
	if pstfCg.screen == 'memorise' and pstfCg.cls == 3 then
		for _, r in ipairs(pstfCg.known) do if pstfCgSpellLevel(r) == lv then t[#t + 1] = r end end
		return t
	end
	local kind = (pstfCg.screen == 'known' or pstfCg.cls == 3) and 'SPWI' or 'SPPR'
	for _, x in ipairs(pstfCgSpellList()) do
		if x.level == lv and string.sub(x.res, 1, 4) == kind then t[#t + 1] = x.res end
	end
	return t
end
function pstfCgSpellBook() return pstfCg.screen == 'known' end
function pstfCgSpellAt(i) return pstfCgSpellRows()[i] end
function pstfCgSpellIcon(i)
	local x = pstfCgSpellOf(pstfCgSpellAt(i))
	return x and x.icon or ''
end
function pstfCgSpellTip(i)
	local r = pstfCgSpellAt(i)
	return r and pstfCgSpellName(r) or ''
end
function pstfCgSpellPicks() return pstfCgSpellBook() and pstfCg.known or pstfCg.mem end
function pstfCgSpellsToPick() return pstfCgSpellBook() and pstfCgKnownLeft(pstfCgSp.level) or pstfCgMemLeft(pstfCgSp.level) end
function pstfCgSpellLit(i)
	local r = pstfCgSpellAt(i)
	return r and pstfCgHas(pstfCgSpellPicks(), r) > 0 and 1 or 0
end
function pstfCgDrop(list, res) for k = #list, 1, -1 do if list[k] == res then table.remove(list, k) end end end
function pstfCgSpellPick(i)
	local r = pstfCgSpellAt(i)
	if not r then return end
	pstfCgSp.about = r
	if pstfCgSpellLit(i) == 1 then
		pstfCgDrop(pstfCgSpellPicks(), r)
		if pstfCgSpellBook() then pstfCgDrop(pstfCg.mem, r) end
	elseif pstfCgSpellsToPick() > 0 then
		table.insert(pstfCgSpellPicks(), r)
	end
end
-- the rest of the book: good ones to begin with, then whatever comes next
pstfCgGood = {'SPWI107', 'SPWI105', 'SPWI102', 'SPWI101', 'SPWI207', 'SPWI215', 'SPWI216'}
function pstfCgSpellAuto()
	local function take(r)
		if pstfCgSpellsToPick() > 0 and pstfCgSpellOf(r) and pstfCgSpellLevel(r) == pstfCgSp.level and pstfCgHas(pstfCg.known, r) == 0 then table.insert(pstfCg.known, r) end
	end
	for _, r in ipairs(pstfCgGood) do take(r) end
	for _, r in ipairs(pstfCgSpellRows()) do take(r) end
end
function pstfCgPickForMe() return (string.gsub(pstfCgRef(pstfCgRefs.auto), '^%l', string.upper)) end
function pstfCgSpellTitle()
	local n = pstfCgSpellBook() and pstfCgRefs.book or pstfCg.cls == 3 and pstfCgRefs.memMage or pstfCgRefs.memPriest
	return pstfCgRef(n) .. ': ' .. pstfCgUi('LEVEL_LABEL') .. ' ' .. pstfCgSp.level
end
function pstfCgSpellAbout()
	local x = pstfCgSp.about and pstfCgSpellOf(pstfCgSp.about)
	if x then return x.desc >= 0 and Infinity_FetchString(x.desc) or pstfCgSpellName(x.res) end
	if not pstfCgSpellBook() then return pstfCgCountRef(pstfCgRefs.memAbout, pstfCgSlots(pstfCgSp.level)) end
	local n = pstfCgKnownMost[3][pstfCgSp.level]
	local s = pstfCgCountRef(pstfCgRefs.bookAbout, n)
	return s ~= '' and s or pstfTx('cg.known_about', n) -- not there in every language
end
-- Customize: the record screen's button for our characters, in place of Biography. Only the appearance and the voice set change. Any player
-- can change any of them; a guest's change is made by the host's game, which passes it on.
-- race 0 = a body the screen does not offer (left as it is until an arrow is pressed), voice 0 = none yet (left as it is).
pstfCu = {id = -1, race = 0, voice = 0, was = {race = 0, voice = 0}, msg = ''}
-- the same screen is the Appearance step of the creation (creating = true): the look and the voice set of the character being made, the
-- looks that can be of its class only; Done keeps them and ends the step, Back leaves them as they were
function pstfCuStart()
	pstfCu = {id = -1, creating = true, race = pstfCg.race, voice = pstfCg.voice, was = {race = pstfCg.race, voice = pstfCg.voice}, msg = ''}
end
function pstfCuTitle() return pstfTx(pstfCu.creating and 'cg.step_race' or 'cg.customize') end
function pstfCgCustomizable() return currentID ~= nil and (PSTF_CgOurs(currentID)) == 1 end
function pstfCgCustomOpen()
	if not pstfCgCustomizable() then return end
	local _, race, voice = PSTF_CgOurs(currentID)
	local n = 0
	for i, r in ipairs(pstfCgRaces) do if r.id == race then n = i end end
	pstfCu = {id = currentID, race = n, voice = voice, was = {race = n, voice = voice}, msg = ''}
	Infinity_PushMenu('PSTF_CG_CUSTOM')
end
function pstfCuLook() return pstfCgRaces[pstfCu.race] end
function pstfCuTurn(by)
	local n = #pstfCgRaces
	if n == 0 then return end
	pstfCu.msg = ''
	if pstfCu.creating then -- the next one either way that can be of the chosen class; it brings its own voice, which can be changed after
		for i = 1, n do
			local r = (pstfCu.race - 1 + by * i) % n + 1
			if (pstfCg.cls == 1 or not pstfCgRaces[r].fighter) and (pstfCg.cls < 3 or pstfCgRaces[r].casts) then
				pstfCu.race = r
				if pstfCu.voice ~= pstfCgNoVoice then pstfCu.voice = pstfCgRaces[r].voice end
				return
			end
		end
		return
	end
	if pstfCu.race == 0 then pstfCu.race = by > 0 and 1 or n else pstfCu.race = (pstfCu.race - 1 + by) % n + 1 end
end
function pstfCuDoll()
	local r = pstfCuLook()
	if not r then return '' end
	return r.own and ('IVP' .. r.own .. 'LF') or r.doll
end
function pstfCuRowShown(i) return i <= pstfCgVoices end
function pstfCuRowText(i) return pstfCuRowShown(i) and pstfCgNamed('voice', i) or '' end
function pstfCuRowLit(i) return pstfCu.voice == i and 1 or 0 end
function pstfCuVoice(i)
	if not pstfCgVoiceOk(i) then return end
	pstfCu.voice = i
	pstfCu.msg = ''
	PSTF_CgVoice(i)
end
function pstfCuAbout() return pstfCgHaveVoices and pstfCu.msg or pstfTx('cg.no_voices') end
function pstfCuClose()
	if pstfCu.creating then return pstfCgBack() end
	PSTF_CgVoice(0)
	Infinity_PopMenu('PSTF_CG_CUSTOM')
end
function pstfCuDone()
	if pstfCu.creating then
		pstfCg.race, pstfCg.voice = pstfCu.race, pstfCu.voice
		pstfCg.picked.race, pstfCg.picked.voice = true, true
		return pstfCgDone()
	end
	local r = pstfCuLook()
	local race = (r and pstfCu.race ~= pstfCu.was.race) and r.id or ''
	local voice = pstfCu.voice ~= pstfCu.was.voice and pstfCu.voice or 0
	if race == '' and voice == 0 then return pstfCuClose() end
	if e:IsMultiplayer() and not e:IsHosting() then -- the host's game makes the change and passes it on to everyone, this one too
		local why, line = PSTF_CgCustomAsk(pstfCu.id, race, voice)
		if why ~= '' then
			pstfCu.msg = pstfTx('cg.' .. why)
			return
		end
		if line ~= nil and line ~= '' then PSTF_CgSend(line) end
		return pstfCuClose()
	end
	local why, line = PSTF_CgCustomize(pstfCu.id, race, voice)
	if why ~= '' then
		pstfCu.msg = pstfTx('cg.' .. why)
		return
	end
	if line ~= nil and line ~= '' and e:IsMultiplayer() then PSTF_CgSend(line) end
	pstfCuClose()
end
`
)LUA";
  return m;
}

namespace detail {

inline std::string Area(int x, int y, int w, int h) {
  return "\t\tarea " + std::to_string(x) + " " + std::to_string(y) + " " + std::to_string(w) + " " + std::to_string(h) + "\n";
}
inline std::string On(const std::string& lua) { return lua.empty() ? "" : "\t\tenabled \"" + lua + "\"\n"; }
// More room than any screen has: what lies behind a popup goes dark, as in Icewind Dale.
inline std::string Dim(int alpha) { return "\tlabel\n\t{\n" + Area(-1500, -900, 4500, 2600) + "\t\tfill 0 0 0 " + std::to_string(alpha) + "\n\t}\n"; }
inline std::string Picture(int x, int y, int w, int h, const std::string& mosaic, const std::string& on = "") {
  return "\tlabel\n\t{\n" + On(on) + Area(x, y, w, h) + "\t\tmosaic " + mosaic + "\n\t}\n";
}
inline std::string Title(int x, int y, int w, int h, const std::string& lua) {
  return "\tlabel\n\t{\n" + Area(x, y, w, h) + "\t\ttext lua \"" + lua +
         "\"\n\t\ttext style \"title\"\n\t\ttext font \"exocet\"\n\t\ttext point 24\n\t\ttext shadow 1\n\t\ttext align center center\n\t}\n";
}
inline std::string Label(int x, int y, int w, int h, const std::string& lua, const std::string& align, int point = 0, const std::string& on = "") {
  return "\tlabel\n\t{\n" + On(on) + Area(x, y, w, h) + "\t\ttext lua \"" + lua + "\"\n\t\ttext style \"label\"\n\t\ttext align " + align + "\n" +
         (point ? "\t\ttext point " + std::to_string(point) + "\n" : "") + "\t}\n";
}
inline std::string Pane(int x, int y, int w, int h, const std::string& lua) {
  return "\ttext\n\t{\n" + Area(x, y, w, h) + "\t\ttext lua \"" + lua + "\"\n\t\ttext style \"normal\"\n\t\ttext align left top\n\t\tscrollbar 'CGSCRL1'\n\t}\n";
}
struct ButtonText {
  std::string lua;
  int point = 16;
};
inline std::string Button(const std::string& name, int x, int y, int w, int h, const std::string& bam, const ButtonText& text, const std::string& action,
                          const std::string& clickable = "", const std::string& on = "", const std::string& sequence = "0") {
  return "\tbutton\n\t{\n\t\tname \"" + name + "\"\n" + On(on) + Area(x, y, w, h) + "\t\tbam " + bam + "\n\t\tsequence " + sequence + "\n" +
         (text.lua.empty() ? "" : "\t\ttext lua \"" + text.lua + "\"\n\t\ttext style \"button\"\n\t\ttext point " + std::to_string(text.point) + "\n") +
         (clickable.empty() ? "" : "\t\tclickable lua \"" + clickable + "\"\n") + "\t\taction \"" + action + "\"\n\t}\n";
}
inline std::string Menu(const std::string& name, int w, int h, int dim, const std::string& art) {
  return "menu\n{\n\tname '" + name + "'\n\tmodal\n\talign center center\n\tsize " + std::to_string(w) + " " + std::to_string(h) + "\n\tignoreEsc\n" + Dim(dim) +
         Picture(0, 0, w, h, art);
}
// Back and Done in the middle of a screen's bottom edge.
inline std::string BackDone(const std::string& menu, int w, int y, int button = 210) {
  return Button(menu + "_back", w / 2 - button - 8, y, button, 42, "PFCGBTN", {"pstfTx('cg.back')", 18}, "pstfCgBack()") +
         Button(menu + "_done", w / 2 + 8, y, button, 42, "PFCGBTN", {"pstfTx('cg.done')", 18}, "pstfCgDone()", "pstfCgMayDone()");
}

}  // namespace detail

inline std::string ScreensMenu() {
  using namespace detail;
  const auto n = [](int i) { return std::to_string(i); };

  std::string m = Menu("PSTF_CHARGEN", 1024, 768, 215, "PFCGHUB");
  m += Title(166, 24, 692, 56, "pstfCgRef(pstfCgRefs.title)");
  for (int i = 1; i <= kSteps; ++i)
    m += Button("pstfCg_step_" + n(i), 48, 176 + (i - 1) * 42, 330, 38, "PFCGROW", {"pstfCgHubText(" + n(i) + ")", 18}, "pstfCgHubGo(" + n(i) + ")",
                "pstfCgHubOn(" + n(i) + ")");
  m += Pane(430, 174, 290, 428, "pstfCgSummary()");
  m += Picture(774, 191, 212, 290, "lua \"pstfCgDoll()\"", "pstfCg.done >= 5");
  m += Button("pstfCg_over", 775, 528, 210, 42, "PFCGBTN", {"pstfTx(pstfCg.done == 0 and 'cg.cancel' or 'cg.start_over')", 18}, "pstfCgOver()");
  m += Button("pstfCg_back", 276, 690, 230, 44, "PFCGBTN", {"pstfTx('cg.back')", 18}, "pstfCgHubBack()", "pstfCg.done > 0");
  m += Button("pstfCg_accept", 518, 690, 230, 44, "PFCGBTN", {"pstfTx('cg.accept')", 18}, "pstfCgAccept()", "pstfCgReady()");
  m += "}\n";

  m += Menu("PSTF_CG_LIST", 860, 708, 150, "PFCGLIST");
  m += Title(60, 34, 740, 52, "pstfCgTitle()");
  for (int i = 1; i <= kListRows; ++i)
    m += Button("pstfCg_row_" + n(i), 34, 114 + (i - 1) * 40, 324, 36, "PFCGROW", {"pstfCgRowText(" + n(i) + ")", 16}, "pstfCgRowPick(" + n(i) + ")",
                "pstfCgRowOk(" + n(i) + ")", "pstfCgRowShown(" + n(i) + ")", "lua \"pstfCgRowLit(" + n(i) + ")\"");
  m += Button("pstfCg_play", 91, 558, 210, 42, "PFCGBTN", {"pstfTx('cg.play')", 18}, "PSTF_CgVoice(pstfCg.voice)", "pstfCg.voice ~= pstfCgNoVoice",
              "pstfCgOn('voice')");
  m += Pane(390, 118, 436, 484, "pstfCgListAbout()");
  m += BackDone("pstfCgList", 860, 634);
  m += "}\n";

  m += Menu("PSTF_CG_POINTS", 860, 708, 150, "PFCGABIL");
  m += Title(180, 28, 500, 52, "pstfCgTitle()");
  for (int i = 1; i <= kAbilities; ++i) {
    const int y = 110 + (i - 1) * 50;
    const std::string on = "pstfCgPointShown(" + n(i) + ")";
    m += "\ttext\n\t{\n\t\tname \"pstfCg_name_" + n(i) + "\"\n" + On(on) + Area(34, y, 174, 44) + "\t\ttext lua \"pstfCgPointName(" + n(i) +
         ")\"\n\t\ttext style \"label\"\n\t\ttext point 17\n\t\ttext align right center\n\t\taction \"pstfCgAt(" + n(i) + ")\"\n\t}\n";
    m += Label(226, y, 60, 44, "pstfCgPointValue(" + n(i) + ")", "center center", 20, on);
    for (int k = 1; k <= 3; ++k)
      m += "\tlabel\n\t{\n" + On("pstfCgPipShown(" + n(i) + ", " + n(k) + ")") + Area(216 + (k - 1) * 28, y + 9, 24, 26) + "\t\tbam PFCGPIP\n\t\tsequence 0\n\t\tframe lua \"pstfCgPipLit(" +
           n(i) + ", " + n(k) + ")\"\n\t}\n";
    m += Button("pstfCg_more_" + n(i), 322, y + 5, 44, 34, "PFCGPLUS", {}, "pstfCgPress(1, " + n(i) + ")", "pstfCgMayMore(" + n(i) + ")", on);
    m.insert(m.size() - 3, "\t\tactionHold \"pstfCgHold(1, " + n(i) + ")\"\n");
    m += Button("pstfCg_less_" + n(i), 372, y + 5, 44, 34, "PFCGMIN", {}, "pstfCgPress(-1, " + n(i) + ")", "pstfCgMayLess(" + n(i) + ")", on);
    m.insert(m.size() - 3, "\t\tactionHold \"pstfCgHold(-1, " + n(i) + ")\"\n");
  }
  m += Label(34, 418, 180, 44, "pstfCgTotalText()", "right center", 17);
  m += Label(226, 418, 60, 44, "pstfCgTotal()", "center center", 20);
  m += Label(320, 418, 98, 44, "tostring(pstfCgPoints())", "center center", 20);
  m += Button("pstfCg_reset", 59, 486, 210, 42, "PFCGBTN", {"pstfTx('cg.reset')", 18}, "pstfCgReset()", "", "not pstfCgOn('abilities')");
  m += Button("pstfCg_reroll", 59, 482, 210, 42, "PFCGBTN", {"pstfCgUi('REROLL_BUTTON')", 18}, "pstfCgReroll()", "", "pstfCgOn('abilities')");
  m += Button("pstfCg_store", 59, 528, 210, 42, "PFCGBTN", {"pstfCgUi('STORE_BUTTON')", 18}, "pstfCgStore()", "", "pstfCgOn('abilities')");
  m += Button("pstfCg_recall", 59, 574, 210, 42, "PFCGBTN", {"pstfCgUi('RECALL_BUTTON')", 18}, "pstfCgRecall()", "pstfCg.stored ~= nil",
              "pstfCgOn('abilities')");
  m += Pane(450, 112, 372, 488, "pstfCgPointsAbout()");
  m += BackDone("pstfCgPoints", 860, 634);
  m += "}\n";

  // The spells: six by six frames for the book, three by four to memorise from; what is left to pick below, the text on the right.
  m += Menu("PSTF_CG_SPELLS", 860, 708, 150, "PFCGSPEL");
  m += Title(60, 34, 740, 52, "pstfCgSpellTitle()");
  const auto spell = [&](const std::string& name, const std::string& on, int i, int x, int y, int size) {
    const std::string k = n(i), pic = on + " and pstfCgSpellAt(" + k + ") ~= nil";
    m += Button("pstfCg_" + name + "_" + k, x, y, size, size, "PFCGSLOT", {}, "pstfCgSpellPick(" + k + ")", "", on, "lua \"pstfCgSpellLit(" + k + ")\"");
    m.insert(m.size() - 3, "\t\ttooltip lua \"pstfCgSpellTip(" + k + ")\"\n");
    const int in = size / 10;
    m += "\tlabel\n\t{\n" + On(pic) + Area(x + in, y + in, size - 2 * in, size - 2 * in) + "\t\tbam lua \"pstfCgSpellIcon(" + k +
         ")\"\n\t\tsequence 0\n\t\tframe 0\n\t\tignoreEvents\n\t}\n";
  };
  for (int i = 0; i < kBookSlots; ++i) spell("book", "pstfCgSpellBook()", i + 1, 44 + i % 6 * 62, 128 + i / 6 * 62, 54);
  for (int i = 0; i < kMemorySlots; ++i) spell("mem", "not pstfCgSpellBook()", i + 1, 88 + i % 3 * 110, 130 + i / 3 * 96, 64);
  m += Label(44, 548, 290, 44, "pstfCgUi('SPELLS_REMAINING_NORMAL')", "right center", 17);
  m += Label(346, 548, 60, 44, "tostring(pstfCgSpellsToPick())", "center center", 20);
  m += Pane(450, 118, 374, 424, "pstfCgSpellAbout()");
  m += Button("pstfCg_spell_auto", 532, 556, 210, 42, "PFCGBTN", {"pstfCgPickForMe()", 17}, "pstfCgSpellAuto()", "pstfCgSpellsToPick() > 0", "pstfCgSpellBook()");
  m += BackDone("pstfCgSpells", 860, 634);
  m += "}\n";

  // Customize (the record screen, our characters only; and the creation's Appearance step): the voice sets on the left, the appearance
  // between two arrows on the right.
  m += Menu("PSTF_CG_CUSTOM", 860, 708, 150, "PFCGLIST");
  m += Title(60, 34, 740, 52, "pstfCuTitle()");
  for (int i = 1; i <= kVoiceCount; ++i)
    m += Button("pstfCu_row_" + n(i), 34, 114 + (i - 1) * 40, 324, 36, "PFCGROW", {"pstfCuRowText(" + n(i) + ")", 16}, "pstfCuVoice(" + n(i) + ")",
                "pstfCgVoiceOk(" + n(i) + ")", "pstfCuRowShown(" + n(i) + ")", "lua \"pstfCuRowLit(" + n(i) + ")\"");
  m += Button("pstfCu_play", 91, 558, 210, 42, "PFCGBTN", {"pstfTx('cg.play')", 18}, "PSTF_CgVoice(pstfCu.voice)", "pstfCgVoiceOk(pstfCu.voice)");
  m += Picture(480, 130, 256, 350, "lua \"pstfCuDoll()\"", "pstfCuDoll() ~= ''");
  m += Button("pstfCu_prev", 408, 257, 54, 96, "PFCGPREV", {}, "pstfCuTurn(-1)", "#pstfCgRaces > 0");
  m += Button("pstfCu_next", 754, 257, 54, 96, "PFCGNEXT", {}, "pstfCuTurn(1)", "#pstfCgRaces > 0");
  m += Label(400, 500, 416, 100, "pstfCuAbout()", "center center", 15);
  m += Button("pstfCu_back", 860 / 2 - 210 - 8, 634, 210, 42, "PFCGBTN", {"pstfTx('cg.back')", 18}, "pstfCuClose()");
  m += Button("pstfCu_done", 860 / 2 + 8, 634, 210, 42, "PFCGBTN", {"pstfTx('cg.done')", 18}, "pstfCuDone()");
  m += "}\n";

  m += Menu("PSTF_CG_NAME", 460, 270, 150, "PFCGNAME");
  m += Title(70, 28, 320, 48, "pstfCgTitle()");
  m += "\tedit\n\t{\n\t\tname \"pstfCgNameEdit\"\n" + Area(60, 108, 340, 44) +
       "\t\tvar pstfCgName\n\t\ttext style \"edit\"\n\t\ttext point 22\n\t\ttext align left center\n\t\tmaxlines 1\n\t\tmaxchars 24\n\t}\n";
  m += BackDone("pstfCgName", 460, 190, 180);
  m += "}\n";
  return m;
}

// All of it, for the end of UI.MENU.
inline std::string PanelMenu(const std::vector<Race>& races, bool voices = false) {
  return "`\n" + PanelLua(races, voices) + ScreensLua() + ScreensMenu();
}

}  // namespace pstf::chargen
