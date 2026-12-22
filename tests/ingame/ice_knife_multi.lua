-- SPDX-License-Identifier: GPL-2.0-or-later
-- Several Ice Knives in one turn, picked on the hotbar like a player (level 20 = 5 knives; a scripted cast leaves the engine's
-- spell number unset, so only a hotbar cast can aim the rest). All-spells save 000000990, foe with AC -20: a knife that missed
-- lies on the ground while the caster still aims the others, and the turn stays his until the last one is thrown.
--   tools\launch.ps1 -Save 000000990 -Lua tests\ingame\ice_knife_multi.lua -Env @{PSTF_TEST_TICK='1'}
--     -Until 'ice_knife_multi: ok|TEST FAIL' -Close -Timeout 120
local f, at, step, tno, foe = 0, 0, 'start', nil, 0x180018
local hx, hy, base, thrown, most = 0, 0, 0, 0, 0
local function note(m) PSTF_Note('ice_knife_multi: ' .. m) end
local function fail(m) PSTF_Note('TEST FAIL: ice_knife_multi: ' .. step .. ': ' .. m) pstfTestTick = nil end
local function go(s) step, at = s, f end
local function place()
	PSTF_EvalAs(foe, string.format('JumpToPoint([%d.%d])', math.floor(hx + 170), math.floor(hy)), 1)
end
local function pick(want)
	for i, b in ipairs(pstfBar) do
		if type(b.tip) == 'string' and b.tip:find(want, 1, true) and b.on then
			local per = pstfBarPerPage()
			if pstfBg3 then pstfBarPage = math.floor((i - 1) / per) + 1 end
			pstfBarClick(pstfBg3 and (i - 1) % per + 1 or i)
			return true
		end
	end
end
function pstfTestTick()
	f = f + 1
	local t = f - at
	if f == 3 then
		tno = PSTF_PartyId(0)
		hx, hy = PSTF_SpritePos(tno, 1)
		for _, st in ipairs({'LEVEL', 'LEVEL2', 'LEVEL3'}) do C:Eval('ChangeStat(Myself,' .. st .. ',20,SET)', 0) end
		PSTF_EvalAs(foe, 'ChangeAIScript("",OVERRIDE)', 1)
		return
	end
	if f == 10 then place() end
	if f == 16 then
		PSTF_MakeEnemy(foe) PSTF_SetHp(foe, 1000, 1000)
		PSTF_StatusFxApply(foe, 0, -20, 16, 3000) PSTF_StatusFxApply(tno, 54, 25, 1, 3000)
	end
	if f < 24 then return end
	if f > 2500 then return fail('timed out') end
	local cur = PSTF_TbcCurrent()
	if step == 'start' then
		if cur ~= tno then if cur ~= -1 and f % 10 == 0 then PSTF_EndTurn() end return end
		place() PSTF_CenterAt(hx, hy)
		return go('pick')
	end
	if cur ~= tno then return fail('the turn ended with ' .. thrown .. ' knives thrown') end
	local _, now, missed, _, shattered = PSTF_IceKnives(1)
	most = math.max(most, now)
	if step == 'pick' then
		if t == 20 then if not pick('Ice Knife') then return fail('no Ice Knife on the hotbar') end end
		if t == 30 then local x, y = PSTF_ObjectPoint(foe) PSTF_Input(string.format('world %d %d; wait 250; click 1', math.floor(x), math.floor(y))) end
		if t > 30 and PSTF_MultiLeft(tno) > 0 and PSTF_Cursor() == 20 then
			base, thrown = 0, 1
			note('first knife thrown, ' .. PSTF_MultiLeft(tno) .. ' left to aim')
			if PSTF_MultiLeft(tno) ~= 4 then return fail('not 4 left') end
			return go('next')
		end
		if t > 300 then return fail('the click cast nothing') end
	elseif step == 'next' then
		if t == 60 then
			if thrown == 5 then
				note(string.format('5 thrown in one turn: missed %d, most on the ground at once %d, shattered %d', missed, most, shattered))
				if PSTF_MultiLeft(tno) ~= 0 then return fail('knives left over') end
				if missed < 2 or most < 1 then return fail('too few misses to tell') end
				PSTF_Note('ice_knife_multi: ok') pstfTestTick = nil
				return
			end
			local left = PSTF_MultiLeft(tno)
			if not PSTF_MultiFire(tno, foe) or PSTF_MultiLeft(tno) ~= left - 1 then return fail('knife ' .. thrown + 1 .. ' did not fly') end
			thrown = thrown + 1
			return go('next')
		end
	end
end
