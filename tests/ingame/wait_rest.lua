-- SPDX-License-Identifier: GPL-2.0-or-later
-- [menu] wait_instead (Hive, where the game refuses a rest):
--   1. the Rest button: our box with the game's words; a real click on "2 hours": 9000 ticks pass, nobody is healed (the Nameless One regenerates by himself), the pause is given back;
--   2. the inventory's Rest button: the same box, Cancel: no time passes;
--   3. the option off (live): only the game's message (the toggle check);
--   4. a fight: only the game's message, and PSTF_Wait refuses.
--   tools\itest.ps1 -Save 000000126 -Lua tests\ingame\wait_rest.lua -Env @{PSTF_DLG_TEST='1'}
--     -Until 'wait_rest: ok|TEST FAIL' -Timeout 120
local f, step, at, t0, hp0, tno0, me, pal, thug = 0, 1, 0, 0, 0, 0, -1, -1, 0x180018
local function fail(m) PSTF_Note('TEST FAIL: wait_rest: ' .. m) PSTF_OptSet('menu.wait_instead', 1) pstfDlgTest = nil end
local function next_() step, at = step + 1, f end
local function up(m) return Infinity_IsMenuOnStack(m) end
local function clock() return (PSTF_Clocks()) end
local function hp(id) local _, _, h = PSTF_SpritePos(id, 1) return h end
local function rest() e:GetActiveEngine():OnRestButtonClick() end
local function click(col)  -- hour button `col` of the centred 923 x 396 box
	local w, h = Infinity_GetScreenSize()
	local x, y = (w - 923) / 2 + 334 + (col - 1) * 136 + 66, (h - 396) / 2 + 246 + 23
	PSTF_Input(string.format('move %d %d; wait 150; click 1', math.floor(x), math.floor(y)))
end
function pstfDlgTest()
	f = f + 1
	local d = f - at
	if step == 1 and d > 60 then
		me = PSTF_PartyId(0)
		pal = PSTF_PartyId(2)
		PSTF_SetHp(me, 20, 200)
		PSTF_SetHp(pal, 20, 200)
		next_()
	elseif step == 2 and d > 10 then
		hp0, tno0, t0 = hp(pal), hp(me), clock()
		rest()
		next_()
	elseif step == 3 and d > 40 then
		if not up('PSTF_WAIT') or up('WORLD_BOTTOM_MESSAGE') then return fail('no box after the Rest button (' .. tostring(pstfWaitSaid) .. ')') end
		if #pstfWaitText() < 5 then return fail('the box does not say why') end
		PSTF_Note('wait_rest: the box says: ' .. pstfWaitText())
		if not worldScreen:CheckIfPaused() then return fail('the game runs behind the box') end
		t0 = clock()
		next_()
	elseif step == 4 and d > 20 then click(2) next_()
	elseif step == 5 and d > 90 then
		local dt = clock() - t0
		PSTF_Note(string.format('wait_rest: %d ticks passed, hp %d -> %d, the Nameless One %d -> %d', dt, hp0, hp(pal), tno0, hp(me)))
		if up('PSTF_WAIT') then return fail('the click on 2 hours did nothing') end
		if dt < 9000 or dt > 9200 then return fail('not two hours') end
		if hp(pal) > hp0 then return fail('they healed') end
		if worldScreen:CheckIfPaused() then return fail('the game stays paused') end
		e:GetActiveEngine():OnLeftPanelButtonClick(3)
		next_()
	elseif step == 6 and d > 60 then
		if e:GetActiveEngine() == worldScreen then return fail('no inventory') end
		rest()
		next_()
	elseif step == 7 and d > 40 then
		if not up('PSTF_WAIT') or up('POPUP_INFO') then return fail('no box over the inventory (' .. tostring(pstfWaitSaid) .. ')') end
		t0 = clock()
		Infinity_PopMenu('PSTF_WAIT')
		next_()
	elseif step == 8 and d > 20 then
		if clock() - t0 > 100 then return fail('Cancel let time pass') end
		e:GetActiveEngine():OnLeftPanelButtonClick(3)
		next_()
	elseif step == 9 and d > 60 then
		if e:GetActiveEngine() ~= worldScreen then return fail('still in the inventory') end
		PSTF_OptSet('menu.wait_instead', 0)
		rest()
		next_()
	elseif step == 10 and d > 40 then
		if up('PSTF_WAIT') or not up('WORLD_BOTTOM_MESSAGE') then return fail('option off: not the game\'s own message') end
		dismissBottomMessage()
		PSTF_OptSet('menu.wait_instead', 1)
		local x, y = PSTF_SpritePos(me, 1)
		PSTF_EvalAs(thug, string.format('JumpToPoint([%d.%d])', math.floor(x + 50), math.floor(y)), 1)
		next_()
	elseif step == 11 and d > 20 then PSTF_MakeEnemy(thug) next_()
	elseif step == 12 and d > 200 then
		if PSTF_TbcCurrent() == -1 then return fail('no fight') end
		rest()
		next_()
	elseif step == 13 and d > 40 then
		if up('PSTF_WAIT') then return fail('waiting offered in a fight') end
		if PSTF_Wait(1) ~= 0 then return fail('PSTF_Wait let an hour pass in a fight') end
		if up('WORLD_BOTTOM_MESSAGE') then dismissBottomMessage() end
		PSTF_Note('wait_rest: ok')
		pstfDlgTest = nil
	end
end
