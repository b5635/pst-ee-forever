-- SPDX-License-Identifier: GPL-2.0-or-later
-- The attack cursor (the axe) and the hit chance beside it on a party member's turn: there with the action free, gone once it is
-- used, back with PSTF_AttackCursor(0) (the toggle check). A real mouse rests on a Hive thug.
--   tools\itest.ps1 -Save 000000126 -Lua tests\ingame\tbc_cursor_action.lua -Env @{PSTF_TEST_TICK='1'} -Until 'tbc_cursor_action: ok|TEST FAIL' -Timeout 120
local A = 0x180018
local n, me, x0, y0, was, at, used = 0, -1, 0, 0, -1, 0, 0
local function note(m) PSTF_Note('tbc_cursor_action: ' .. m) end
local function fail(m) PSTF_Note('TEST FAIL: tbc_cursor_action: ' .. m) pstfTestTick = nil end
local function look(what, axe)
	local on, hidden, shape, chance = PSTF_AttackCursor()
	note(string.format('%s: option %d, cursor %d, chance %d, left out %d times', what, on, shape, chance, hidden))
	if axe and (shape ~= 12 or chance < 0) then fail(what .. ': the axe and the chance should show') return false end
	if not axe and (shape == 12 or chance >= 0) then fail(what .. ': the axe or the chance still shows') return false end
	return true
end
local function mouse(dx)
	local x, y = PSTF_ObjectPoint(A)
	PSTF_Input(string.format('world %d %d', math.floor(x) + dx, math.floor(y)))
end
function pstfTestTick()
	n = n + 1
	if n == 2 then
		me = PSTF_PartyId(0)
		PSTF_SharedTurns(0) PSTF_AttackEndsTurn(0)
		x0, y0 = PSTF_SpritePos(me, 1)
		PSTF_EvalAs(A, string.format('JumpToPoint([%d.%d])', math.floor(x0 + 60), math.floor(y0)), 1)
	elseif n == 6 then for l = 0, 7 do PSTF_EvalAs(A, 'ChangeAIScript("",' .. l .. ')', 0) end
	elseif n == 12 then PSTF_MakeEnemy(A) PSTF_SetHp(A, 900, 900) end
	if n < 14 then return end
	if n > 3000 then return fail('took too long') end
	local cur, _, _, au = PSTF_TbcCurrent()
	if cur == -1 then if n > 500 then fail('no fight') end return end
	if cur ~= was then was, at, used = cur, n, 0 end
	local t = n - at
	if cur ~= me then if t > 3 and n % 4 == 0 then PSTF_EndTurn() end return end
	if t == 10 then PSTF_CenterAt(x0, y0) end
	if t == 20 or t == 26 then mouse(t == 20 and 0 or 1) end
	if t == 36 then
		if au == 1 or au == true then return fail('the action is used before anything') end
		if not look('action free', true) then return end
		PSTF_EvalAs(me, 'Attack(NearestEnemyOf(Myself))', 1)
	end
	if t > 40 and used == 0 then
		local _, _, _, u, acting = PSTF_TbcCurrent()
		local _, swung = PSTF_TbcAttacks()
		if (u == 1 or u == true) and swung > 0 and not (acting == 1 or acting == true) then used = t end
		if t > 300 then return fail('the attack never ended') end
	end
	if used > 0 and t == used + 30 then mouse(0) end
	if used > 0 and t == used + 40 then
		if not look('action used', false) then return end
		PSTF_AttackCursor(0) mouse(1)
	elseif used > 0 and t == used + 50 then
		if not look('action used, the old way', true) then return end
		PSTF_AttackCursor(1) mouse(0)
	elseif used > 0 and t == used + 60 then
		if not look('action used, on again', false) then return end
		pstfTestTick = nil
		note('ok')
	end
end
