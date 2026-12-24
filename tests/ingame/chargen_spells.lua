-- SPDX-License-Identifier: GPL-2.0-or-later
-- The character maker's spell screens (chargen_screens.h) by real clicks, first a mage (book of level 1 and 2, then what he memorises), then a
-- priest: one screen for each spell level, a click picks and a second one puts back, Done only with nothing left, Back one screen at a time.
-- Run (shots of every screen in <dir>):
--   tools\with_ini.ps1 -Set 'mp.enabled=1','party.enabled=0' -Run { tools\launch.ps1 -Save 000000126 -Lua tests\ingame\chargen_spells.lua
--     -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'; PSTF_SHOT_DIR='<dir>'; PSTF_SHOT_EVERY_MS='700'}
--     -Until 'chargen_spells: ok|TEST FAIL' -Close -Timeout 120 }
-- mp.character_maker=0 fails it at the first step: the toggle check.
local step, t, bad = 1, 0, false
local sw, sh = Infinity_GetScreenSize()
local function check(ok, s) if not ok and not bad then bad = true PSTF_Note('chargen_spells: TEST FAIL ' .. s) end return ok end
local function on(x, y) PSTF_Input('move ' .. math.floor((sw - 860) / 2 + x) .. ' ' .. math.floor((sh - 708) / 2 + y) .. '; wait 60; click 1') end
local function book(i) on(44 + (i - 1) % 6 * 62 + 27, 128 + math.floor((i - 1) / 6) * 62 + 27) end
local function mem(i) on(88 + (i - 1) % 3 * 110 + 32, 130 + math.floor((i - 1) / 3) * 96 + 32) end
local function done() on(543, 655) end
local function back() on(317, 655) end
local function at(screen, level, left)
	check(pstfCg.screen == screen and pstfCgSp.level == level and pstfCgSpellsToPick() == left,
		screen .. ' ' .. level .. ' with ' .. left .. ' to pick: ' .. pstfCg.screen .. ' ' .. pstfCgSp.level .. ' with ' .. pstfCgSpellsToPick())
	PSTF_Note('chargen_spells: ' .. pstfCgSpellTitle() .. ' | ' .. string.sub(pstfCgSpellAbout(), 1, 70))
end
local function start(cls, bought, a, b) -- the class, alignment and abilities steps are chargen_screens.lua's
	pstfCgFresh()
	pstfCgOpen(true)
	pstfCg.cls, pstfCg.done, pstfCg.bought = cls, 3, bought
	pstfCgHubGo(4)
	pstfCgMore(a)
	if b then pstfCgMore(b) end
	pstfCgDone()
end
local steps = {
	{ 90, function() if check(pstfCgOpen ~= nil, 'the character maker is not there') then start(3, {0, 9, 3, 9, 0, 0}, 3) end end },
	{ 60, function()
		at('known', 1, 4)
		check(#pstfCgSpellRows() == 17, #pstfCgSpellRows() .. ' first level spells')
		for i = 1, 17 do check(pstfCgSpellIcon(i) ~= '', pstfCgSpellTip(i) .. ' has no icon') end
		check(not string.find(pstfCgSpellAbout(), '<', 1, true), 'a token was left: ' .. pstfCgSpellAbout())
		done()
	end },
	{ 50, function() at('known', 1, 4) book(1) end },
	{ 50, function() at('known', 1, 3) check(pstfCgSpellLit(1) == 1, 'the first spell is not lit') book(1) end },
	{ 50, function() at('known', 1, 4) check(pstfCgSpellLit(1) == 0, 'the first spell is still lit') book(17) end },
	{ 50, function() at('known', 1, 3) check(pstfCgSpellLit(17) == 1, 'the 17th spell is not lit') on(637, 577) end },
	{ 50, function() at('known', 1, 0) check(pstfCgHas(pstfCg.known, 'SPWI107') == 1, 'picked for me without Magic Missile') done() end },
	{ 60, function() at('known', 2, 2) book(1) end },
	{ 50, function() book(16) end },
	{ 50, function() at('known', 2, 0) done() end },
	{ 60, function() at('memorise', 1, 2) check(#pstfCgSpellRows() == 4, #pstfCgSpellRows() .. ' to memorise from') mem(1) end },
	{ 50, function() mem(4) end },
	{ 50, function() at('memorise', 1, 0) done() end },
	{ 60, function() at('memorise', 2, 1) back() end },
	{ 60, function() at('memorise', 1, 0) done() end },
	{ 60, function() mem(2) end },
	{ 50, function() at('memorise', 2, 0) done() end },
	{ 60, function()
		check(pstfCg.done == 4 and pstfCg.screen == '', 'the mage is not done: ' .. pstfCg.done .. ' ' .. pstfCg.screen)
		check(#pstfCg.known == 6 and #pstfCg.mem == 3, #pstfCg.known .. ' known, ' .. #pstfCg.mem .. ' memorised')
		start(4, {3, 0, 9, 0, 9, 0}, 4, 5)
	end },
	{ 60, function() at('memorise', 1, 4) check(#pstfCgSpellRows() == 6, #pstfCgSpellRows() .. ' first level prayers') mem(1) end },
	{ 50, function() mem(2) end },
	{ 50, function() mem(3) end },
	{ 50, function() mem(6) end },
	{ 50, function() at('memorise', 1, 0) done() end },
	{ 60, function() at('memorise', 2, 3) mem(1) end },
	{ 50, function() mem(2) end },
	{ 50, function() mem(3) end },
	{ 50, function() at('memorise', 2, 0) done() end },
	{ 60, function() check(pstfCg.done == 4 and #pstfCg.mem == 7, 'the priest: ' .. pstfCg.done .. ', ' .. #pstfCg.mem) end },
	{ 60, function() if not bad then PSTF_Note('chargen_spells: ok') end end },
}
function pstfDlgTest()
	if bad or not steps[step] then return end
	t = t + 1
	if t < steps[step][1] then return end
	t = 0
	local s = step
	step = step + 1
	local ok, res = pcall(steps[s][2])
	if not ok then check(false, 'step ' .. s .. ': ' .. tostring(res)) else PSTF_Note('chargen_spells: step ' .. s) end
end
PSTF_Note('chargen_spells: go')
