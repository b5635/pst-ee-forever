-- SPDX-License-Identifier: GPL-2.0-or-later
-- [tbc] attack_ends_turn when nobody could punish a walk: the Nameless One kills the only foe beside him, a second hostile
-- stands far off. The turn must stay his (the first version of the option ended it), he walks off freely, and it still is his.
-- A miss leaves a living foe beside him: that turn must end by itself, and he tries again.
--   tools\itest.ps1 -Save 000000126 -Lua tests\ingame\tbc_attack_ends_free.lua -Env @{PSTF_TEST_TICK='1'}
--     -Until 'tbc_attack_ends_free: ok|TEST FAIL' -Timeout 180
local thug, far = 0x180018, 0x220022
local n, me, was, at, order, over, walked = 0, -1, -1, 0, false, 0, 0
local ends0, aoo0, tries, dead, walkft = 0, 0, 0, false, 0
local function fail(m) PSTF_Note('TEST FAIL: tbc_attack_ends_free: ' .. m) pstfTestTick = nil end
local function aoos() local i = 0 for v in PSTF_MoveStats():gmatch('%-?%d+') do i = i + 1 if i == 9 then return tonumber(v) end end end
local function put(id, dx)
	local x, y = PSTF_SpritePos(me, 1)
	PSTF_EvalAs(id, string.format('JumpToPoint([%d.%d])', math.floor(x + dx), math.floor(y)), 1)
end
local function near(id)
	local x, y = PSTF_SpritePos(me, 1)
	local a, b = PSTF_SpritePos(id, 1)
	return math.max(math.abs(x - a) / 16, math.abs(y - b) / 12)
end
function pstfTestTick()
	n = n + 1
	if n == 2 then me = PSTF_PartyId(0) put(thug, 50) put(far, 330)
	elseif n == 4 then
		for l = 0, 7 do for _, id in ipairs{thug, far} do PSTF_EvalAs(id, 'ChangeAIScript("",' .. l .. ')', 0) end end
	elseif n == 12 then
		PSTF_AttackEndsTurn(1)
		for _, id in ipairs{thug, far} do PSTF_MakeEnemy(id) PSTF_SetHp(id, 900, 900) end
	end
	if n < 14 then return end
	if n > 6000 then return fail('took too long') end
	local cur, _, _, _, acting, ft = PSTF_TbcCurrent()
	if cur == -1 then if n > 400 then fail('no fight') end return end
	if cur ~= was then
		if was == me and order then
			local _, e = PSTF_AttackEndsTurn()
			if dead then return fail(string.format('the turn ended by itself (by the option: %d) with the foe dead and the next one %.0f cells off', e - ends0, near(far))) end
			if e ~= ends0 + 1 then return fail('a miss with the foe still beside him did not end the turn') end
			PSTF_Note('tbc_attack_ends_free: try ' .. tries .. ': missed, the foe beside him lives, the turn ended by itself')
		end
		was, at, order, over, walked = cur, n, false, 0, 0
		if cur == me then
			tries = tries + 1
			if tries > 15 then return fail('never hit') end
			PSTF_SetHp(me, 400, 400)
			PSTF_SetHp(thug, 1, 900)
			put(far, 330)
			local _, e = PSTF_AttackEndsTurn()
			ends0, aoo0 = e, aoos()
		end
		return
	end
	if cur ~= me then
		if n - at > 5 and n % 5 == 0 then PSTF_EndTurn() end
		return
	end
	if n - at == 10 then
		order = true
		PSTF_EvalAs(me, 'Attack(NearestEnemyOf(Myself))', 1)
		return
	end
	if not order then return end
	if n - at > 500 then return fail('his turn hangs') end
	local _, s = PSTF_TbcAttacks()
	if not dead and s > 0 and near(far) > 8 then
		local alive = false
		for i = 0, 40 do local id = PSTF_FightId(i) if id == thug then alive = true end end
		dead = not alive
	end
	if not dead then return end
	if over == 0 then if not acting then over = n end return end
	if walked == 0 then
		if n - over < 40 then return end
		walked = n
		PSTF_Note(string.format('tbc_attack_ends_free: foe dead, still his turn 40 ticks later, %.1f ft left', ft))
		if ft < 20 then return fail('no feet left') end
		local x, y = PSTF_SpritePos(me, 1)
		PSTF_EvalAs(me, string.format('MoveToPoint([%d.%d])', math.floor(x - 120), math.floor(y)), 1)
		walkft = ft
		return
	end
	local _, _, _, _, _, path = PSTF_SpritePos(me, 1)
	if n - walked < 60 or path ~= 0 then return end
	if ft > walkft - 3 then return fail('he did not walk') end
	if aoos() ~= aoo0 then return fail('the walk provoked an attack') end
	PSTF_Note(string.format('tbc_attack_ends_free: walked off freely, %.1f ft left, still his turn', ft))
	PSTF_Note('tbc_attack_ends_free: ok')
	pstfTestTick = nil
end
