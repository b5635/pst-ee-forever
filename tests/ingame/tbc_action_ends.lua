-- SPDX-License-Identifier: GPL-2.0-or-later
-- [tbc] attack_ends_turn after an item, a spell and a block, a thug (scripts off) beside the one who acts:
--   1. Bandages on himself (the Nameless One), 2. Magic Missile (Dak'kon), 3. Block (Dak'kon): the turn ends by itself, feet left;
--   4. Bandages with the option off: 60 ticks after its pause the turn is still his (the toggle check);
--   5. Bandages with the thug far off: the turn stays open, he walks off freely.
--   tools\itest.ps1 -Save 000000126 -Lua tests\ingame\tbc_action_ends.lua -Env @{PSTF_TEST_TICK='1'}
--     -Until 'tbc_action_ends: ok|TEST FAIL' -Timeout 150
local thug = 0x180018
local n, tno, dak, was, at, part, order, spent, ends0 = 0, -1, -1, -1, 0, 1, 0, 0, 0
local feet, walked = 0, 0
local parts = {
	{who = 1, item = true, dx = 45, ends = true, name = 'Bandages'},
	{who = 2, act = 'SpellNoDec("Morte",2107)', dx = 45, ends = true, name = 'Magic Missile'},
	{who = 2, block = true, dx = 45, ends = true, name = 'Block'},
	{who = 1, item = true, dx = 45, ends = false, off = true, name = 'Bandages, option off'},
	{who = 1, item = true, dx = 330, ends = false, name = 'Bandages, no foe near'},
}
local function finish(m) PSTF_AttackEndsTurn(1) PSTF_Note(m) pstfTestTick = nil end
local function fail(m) finish('TEST FAIL: tbc_action_ends: ' .. m) end
function pstfTestTick()
	n = n + 1
	if n == 2 then
		tno = PSTF_PartyId(0)
		for s = 0, 7 do
			local id = PSTF_PartyId(s)
			local ref = id ~= -1 and select(5, PSTF_SpritePos(id, 1))
			if ref and Infinity_FetchString(ref):find('Dak') then dak = id end
		end
		if dak == -1 then return fail("Dak'kon must be in the party") end
		PSTF_EvalAs(tno, 'GiveItemCreate("BANDAGE",Myself,9,0,0)', 0)
		local x, y = PSTF_SpritePos(tno, 1)
		PSTF_EvalAs(thug, string.format('JumpToPoint([%d.%d])', math.floor(x + 45), math.floor(y)), 1)
	elseif n == 4 then for l = 0, 7 do PSTF_EvalAs(thug, 'ChangeAIScript("",' .. l .. ')', 0) end
	elseif n == 12 then PSTF_MakeEnemy(thug) PSTF_SetHp(thug, 900, 900) end
	if n < 14 then return end
	if n > 5000 then return fail('took too long in part ' .. part) end
	local cur, _, _, used, acting, ft = PSTF_TbcCurrent()
	if cur == -1 then if n > 400 then fail('no fight') end return end
	local p = parts[part]
	local who = p.who == 1 and tno or dak
	if cur ~= was then
		if was == who and order > 0 then
			local _, ends = PSTF_AttackEndsTurn()
			PSTF_Note(string.format('tbc_action_ends: part %d %s: turn over %d ticks after the action, %.1f ft left, ended by the option: %d',
				part, p.name, spent > 0 and n - spent or -1, feet, ends - ends0))
			if spent == 0 then return fail('the action was never used') end
			if not p.ends then return fail('the turn ended by itself') end
			if ends ~= ends0 + 1 or feet < 15 then return fail('the option did not end it') end
			part = part + 1
			p = parts[part]
			who = p.who == 1 and tno or dak
		end
		was, at, order, spent, walked = cur, n, 0, 0, 0
		if cur == who then
			PSTF_SetHp(tno, 400, 400)
			local _, e = PSTF_AttackEndsTurn(p.off and 0 or 1)
			ends0 = e
		end
		return
	end
	if cur ~= who then
		if n - at > 5 and n % 5 == 0 then PSTF_EndTurn() end
		return
	end
	feet = ft
	if n - at == 2 then  -- beside the thug (or far from it), on its own turn: a held creature runs nothing
		local x, y = PSTF_SpritePos(thug, 1)
		PSTF_EvalAs(who, string.format('JumpToPoint([%d.%d])', math.floor(x + (p.who == 1 and -p.dx or p.dx)), math.floor(y)), 1)
	end
	if n - at == 12 then
		order = n
		if p.block then if not PSTF_Maneuver('block') then return fail('Block was refused') end
		else PSTF_EvalAs(who, p.item and 'UseItem("BANDAGE",Myself)' or p.act, 1) end
		return
	end
	if order == 0 then return end
	if used and spent == 0 then spent = n end
	if n - order > 400 then return fail('part ' .. part .. ' (' .. p.name .. ') did not end the turn') end
	if p.ends or spent == 0 or n - spent < 110 then return end
	if part == 4 then
		PSTF_Note('tbc_action_ends: part 4: still his turn 110 ticks after the item')
		part, order = 5, 0
		PSTF_EndTurn()
		return
	end
	if walked == 0 then
		walked = n
		local x, y = PSTF_SpritePos(who, 1)
		PSTF_EvalAs(who, string.format('MoveToPoint([%d.%d])', math.floor(x - 90), math.floor(y)), 1)
	elseif n - walked > 60 then
		PSTF_Note(string.format('tbc_action_ends: part 5: still his turn, walked, %.1f ft left', ft))
		if ft > 30 then return fail('he could not walk after the item') end
		finish('tbc_action_ends: ok')
	end
end
