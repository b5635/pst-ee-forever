-- SPDX-License-Identifier: GPL-2.0-or-later
-- Character maker at the main menu (opened by pstfCgOpen(true): the main menu has no button for it since 2026-12-24), every screen by real clicks (src/modules/chargen/chargen_screens.h): Back undoes a step, Done waits for
-- a choice, Accept keeps the character until a game runs, then Continue loads the save and the new one joins with what was picked.
-- The start screen runs this file first (PSTF_START_LUA), launch.ps1 a second time in the world: only the first one counts.
-- Run (the ini with [mp] enabled=1 and [party] enabled=0; shots of every screen in <dir>):
--   tools\with_ini.ps1 -Set 'mp.enabled=1','party.enabled=0' -Run { tools\launch.ps1 -Save 000000126 -Lua tests\ingame\chargen_screens.lua
--     -Env @{PSTF_START_LUA="$PWD\tests\ingame\chargen_screens.lua"; PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'; PSTF_SHOT_DIR='<dir>'; PSTF_SHOT_EVERY_MS='700'}
--     -Until 'chargen_screens: ok|TEST FAIL' -Close -Timeout 150 }
-- mp.character_maker=0 fails it at the first step: the toggle check.
if pstfCgScreensRun then return end
pstfCgScreensRun = true
local step, t, bad = 1, 0, false
local sw, sh = Infinity_GetScreenSize()
local function check(ok, s) if not ok and not bad then bad = true PSTF_Note('chargen_screens: TEST FAIL ' .. s) end return ok end
local function on(w, h, x, y) PSTF_Input('move ' .. math.floor((sw - w) / 2 + x) .. ' ' .. math.floor((sh - h) / 2 + y) .. '; wait 60; click 1') end
local function hub(x, y) on(1024, 768, x, y) end
local function hubStep(i) hub(213, 195 + (i - 1) * 42) end
local function list(i) on(860, 708, 196, 132 + (i - 1) * 40) end
local function listDone() on(860, 708, 543, 655) end
local function plus(i) on(860, 708, 344, 132 + (i - 1) * 50) end
local function open(m) return Infinity_IsMenuOnStack(m) end
local function size() local n = 0 for i = 0, 7 do if PSTF_PartyId(i) > 0 then n = n + 1 end end return n end
local function button(y) on(860, 708, 164, y) end
local look, rolled, want

local steps = {
	{ 90, function()
		if not check(pstfCgOpen ~= nil, 'the character maker is not there') then return end
		pstfCgOpen(true)
	end },
	{ 50, function() check(open('PSTF_CHARGEN'), 'the screen did not open') hubStep(3) end },
	{ 50, function() check(not open('PSTF_CG_POINTS'), 'Abilities opened before its turn') hubStep(1) end },
	{ 50, function() check(open('PSTF_CG_LIST'), 'Class did not open') listDone() end },
	{ 50, function() check(open('PSTF_CG_LIST'), 'Done worked with nothing picked') list(1) end },
	{ 50, function() check(pstfCg.cls == 1 and pstfCg.picked.class, 'a click on Fighter picked ' .. pstfCg.cls) listDone() end },
	{ 50, function() check(not open('PSTF_CG_LIST') and pstfCg.done == 1, 'Done: ' .. pstfCg.done) hub(391, 712) end },
	{ 50, function() check(pstfCg.done == 0, 'Back left ' .. pstfCg.done) hubStep(1) end },
	{ 50, function() list(1) end },
	{ 50, listDone },
	{ 50, function() hubStep(2) end },
	{ 50, function() list(6) end },
	{ 50, function() check(pstfCg.align == 6, 'alignment ' .. pstfCg.align) listDone() end },
	{ 50, function() hubStep(3) end },
	{ 50, function()
		check(open('PSTF_CG_POINTS'), 'Abilities did not open')
		check(pstfCg.rolled and pstfCg.roll >= 75 and pstfCgLeft() == 0, 'no roll at the start: ' .. pstfCg.roll)
		rolled = table.concat(pstfCg.bought, ',') .. pstfCg.extra
		button(505)
	end },
	{ 50, function()
		check(table.concat(pstfCg.bought, ',') .. pstfCg.extra ~= rolled and pstfCg.roll >= 75, 'Reroll did nothing')
		button(595) -- grey: nothing stored
		rolled = table.concat(pstfCg.bought, ',') .. pstfCg.extra
	end },
	{ 50, function() check(table.concat(pstfCg.bought, ',') .. pstfCg.extra == rolled, 'Recall worked with nothing stored') button(549) end },
	{ 50, function() check(pstfCg.stored, 'Store kept nothing') button(505) end },
	{ 50, function() check(table.concat(pstfCg.bought, ',') .. pstfCg.extra ~= rolled, 'the second Reroll did nothing') button(595) end },
	{ 50, function()
		check(table.concat(pstfCg.bought, ',') .. pstfCg.extra == rolled, 'Recall brought ' .. table.concat(pstfCg.bought, ','))
		while pstfCgCanLower(1) do pstfCgLess(1) end -- strength 9, the rest to spend
		while pstfCgCanLower(6) do pstfCgLess(6) end
		plus(1)
	end },
	{ 50, function()
		check(pstfCg.bought[1] == 1, 'a click on plus gave ' .. pstfCg.bought[1])
		for a = 1, 6 do for _ = 1, 15 do pstfCgMore(a) end end
		check(pstfCgScore(1) == string.format('18/%02d', pstfCg.extra % 100), 'strength ' .. pstfCgScore(1))
		want = 18 .. ',' .. pstfCg.extra .. ',' .. pstfCgFinal(2) .. ',' .. pstfCgFinal(3)
	end },
	{ 50, listDone },
	{ 50, function() check(pstfCg.done == 3, 'abilities: ' .. pstfCg.done) hubStep(4) end },
	{ 50, function() plus(2) end },
	{ 50, function()
		check(pstfCg.stars[2] == 1, 'a click on plus gave ' .. pstfCg.stars[2] .. ' in axes')
		PSTF_Input('down 1; wait 1200; up 1') -- held on the same plus
	end },
	{ 260, function()
		check(pstfCg.stars[2] == 3, 'plus held down gave ' .. pstfCg.stars[2] .. ' in axes')
		pstfCgMore(2) pstfCgMore(4) pstfCgMore(1) pstfCgMore(5) -- a fighter made at level 3 has five
	end },
	{ 50, listDone },
	{ 50, function() check(pstfCg.done == 4, 'skills: ' .. pstfCg.done) hubStep(5) end },
	-- the look and the voice on one screen, Customize's
	{ 50, function() check(open('PSTF_CG_CUSTOM') and pstfCu.creating, 'Appearance did not open') look = pstfCu.race on(860, 708, 781, 305) end },
	{ 50, function() check(#pstfCgRaces < 2 or pstfCu.race ~= look, 'the right arrow did nothing') on(860, 708, 435, 305) end },
	{ 50, function() check(pstfCu.race == look, 'the left arrow did not go back') on(860, 708, 781, 305) end },
	{ 50, function() look = pstfCuLook().id list(2) end },
	{ 70, function() check(pstfCu.voice == 2, 'voice ' .. pstfCu.voice) listDone() end },
	{ 50, function() check(pstfCg.voice == 2 and pstfCgRace().id == look, 'kept ' .. pstfCgRace().id .. ' voice ' .. pstfCg.voice) end },
	{ 50, function() check(pstfCg.done == 5, 'appearance: ' .. pstfCg.done) hubStep(6) end },
	{ 50, function() check(open('PSTF_CG_NAME'), 'Name did not open') pstfCgName = 'Bul-Kathos' end },
	{ 50, function() on(460, 270, 328, 211) end },
	{ 70, function() check(pstfCgReady(), 'not ready: ' .. pstfCg.done .. ' ' .. pstfCgProblem()) hub(633, 712) end },
	{ 70, function()
		check(not open('PSTF_CHARGEN') and pstfCgWaiting, 'Accept did not keep the character for the next game')
		if not bad then startEngine:OnContinueGame() end
	end },
	{ 1, function() return e:GetActiveEngine() == e:GetEngineWorld() and PSTF_CgState() == 'joined' end },
	{ 60, function()
		local _, id, _, name = PSTF_CgState()
		check(name == 'Bul-Kathos' and size() == 6, 'joined as ' .. tostring(name) .. ', party of ' .. size())
		check(PSTF_Stat(id, 36, 37, 40, 41) == want, 'abilities ' .. PSTF_Stat(id, 36, 37, 40, 41) .. ', made with ' .. want)
		PSTF_Note('chargen_screens: looks like ' .. look .. ', ' .. select(2, PSTF_CgItems(id)))
	end },
	{ 90, function() if not bad then PSTF_Note('chargen_screens: ok') end end },
}
function pstfDlgTest()
	if bad or not steps[step] then return end
	t = t + 1
	if t < steps[step][1] then return end
	t = 0
	local s = step
	step = step + 1
	local ok, res = pcall(steps[s][2])
	if not ok then check(false, 'step ' .. s .. ': ' .. tostring(res))
	elseif res == false then step = s -- not yet
	else PSTF_Note('chargen_screens: step ' .. s) end
end
PSTF_Note('chargen_screens: go')
