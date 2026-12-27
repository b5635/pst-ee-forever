-- SPDX-License-Identifier: GPL-2.0-or-later
-- [tbc] attack_ends_turn: the Nameless One attacks a thug beside him.
--   1. on:  the turn ends by itself after his last swing, with all his feet left;
--   2. off: it does not, 60 ticks later it is still his (the toggle check), the End Turn button ends it;
--   3. on, no attack: he walks out of the thug's reach, the thug gets its attack of opportunity, the turn goes on after the walk.
--   tools\itest.ps1 -Save 000000126 -Lua tests\ingame\tbc_attack_ends.lua -Env @{PSTF_TEST_TICK='1'}
--     -Until 'tbc_attack_ends: ok|TEST FAIL' -Timeout 120
local thug = 0x180018
local n, me, was, at, phase, order, over = 0, -1, -1, 0, 0, false, 0
local ends0, aoo0, swings, wanted, feet = 0, 0, 0, 0, 0
local function fail(m) PSTF_Note('TEST FAIL: tbc_attack_ends: ' .. m) PSTF_AttackEndsTurn(1) pstfTestTick = nil end
local function aoos() local i = 0 for v in PSTF_MoveStats():gmatch('%-?%d+') do i = i + 1 if i == 9 then return tonumber(v) end end end
local function beside(id)
	local x, y = PSTF_SpritePos(id, 1)
	PSTF_EvalAs(thug, string.format('JumpToPoint([%d.%d])', math.floor(x + 50), math.floor(y)), 1)
end
function pstfTestTick()
	n = n + 1
	if n == 2 then me = PSTF_PartyId(0) beside(me)
	elseif n == 4 then for l = 0, 7 do PSTF_EvalAs(thug, 'ChangeAIScript("",' .. l .. ')', 0) end
	elseif n == 12 then PSTF_MakeEnemy(thug) PSTF_SetHp(thug, 900, 900) end
	if n < 14 then return end
	if n > 4000 then return fail('took too long in part ' .. phase) end
	local cur, _, _, used, acting, ft = PSTF_TbcCurrent()
	if cur == -1 then if n > 400 then fail('no fight') end return end
	if cur ~= was then
		if was == me and order then
			local _, ends = PSTF_AttackEndsTurn()
			PSTF_Note(string.format('tbc_attack_ends: part %d: turn over %d ticks after the attack, %d of %d swings, %.1f ft left, ended by the option: %d',
				phase, over > 0 and n - over or -1, swings, wanted, feet, ends - ends0))
			if phase == 1 then
				if swings < 1 or swings < wanted then return fail('the turn ended before the attack was over') end
				if ends ~= ends0 + 1 or feet < 20 then return fail('the option did not end it') end
			elseif phase == 2 and (over == 0 or n - over < 60) then return fail('the turn ended by itself with the option off')
			elseif phase == 3 then return fail('a walk ended the turn') end
		end
		was, at, order, over, swings, wanted = cur, n, false, 0, 0, 0
		if cur == me then
			phase = phase + 1
			PSTF_SetHp(me, 400, 400)
			local on, e = PSTF_AttackEndsTurn(phase == 2 and 0 or 1)
			ends0, aoo0 = e, aoos()
		end
		return
	end
	if cur ~= me then
		if cur ~= thug and n - at > 5 and n % 5 == 0 then PSTF_EndTurn() end
		return
	end
	feet = ft
	if n - at == 10 then
		order = true
		if phase == 3 then
			local x, y = PSTF_SpritePos(me, 1)
			PSTF_EvalAs(me, string.format('MoveToPoint([%d.%d])', math.floor(x - 160), math.floor(y)), 1)
		else PSTF_EvalAs(me, 'Attack(NearestEnemyOf(Myself))', 1) end
		return
	end
	if not order then return end
	if n - at > 400 then return fail('part ' .. phase .. ' hangs') end
	if phase < 3 then
		local w, s = PSTF_TbcAttacks()
		wanted, swings = math.max(wanted, w), math.max(swings, s)
		if over == 0 and swings > 0 and not acting then over = n end
		if phase == 2 and over > 0 and n - over >= 60 and n % 5 == 0 then PSTF_PlayerEndTurn() end
		return
	end
	local _, _, _, _, _, path = PSTF_SpritePos(me, 1)
	if n - at > 60 and path == 0 and PSTF_Aoo() == -1 then
		over = over == 0 and n or over
		if n - over < 40 then return end
		PSTF_Note(string.format('tbc_attack_ends: part 3: walked away, %d attack(s) of opportunity, %.1f ft left, still his turn', aoos() - aoo0, ft))
		if aoos() == aoo0 then return fail('walking out of reach provoked nothing') end
		PSTF_Note('tbc_attack_ends: ok')
		pstfTestTick = nil
	end
end
