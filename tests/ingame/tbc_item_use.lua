-- SPDX-License-Identifier: GPL-2.0-or-later
-- Charms and bandages in a turn-based fight, all on the Nameless One's own turns (a thug stands near, its scripts off):
--   1. Bone Charm on himself: its one second picture is gone within 60 ticks of appearing (it was frozen, looping, until his next turn),
--      while the charm's own effect stays;
--   2. Bandages on an ally a few feet out of reach: he steps up and it takes the action (it was free);
--   3. Clot Charm the same way, and a second item in that turn does nothing;
--   4. Bandages on an ally in reach.
--   tools\itest.ps1 -Save 000000126 -Lua tests\ingame\tbc_item_use.lua -Env @{PSTF_TEST_TICK='1'}
--     -Until 'tbc_item_use: ok|TEST FAIL' -Timeout 200
-- Prefix `pstfItemUseLook = true`: report every part and go on, without stopping at the first fault.
local thug = 0x180018
local n, me, ally, was, at, phase, ordered = 0, -1, -1, -1, 0, 0, 0
local seen, gone, left0, spent, bad, second, hp0 = 0, 0, 0, 0, 0, 0, 0
local function done(m) PSTF_Note(m) if PSTF_AttackEndsTurn then PSTF_AttackEndsTurn(1) end pstfTestTick = nil end
local function fail(m)
	bad = bad + 1
	if pstfItemUseLook then PSTF_Note('tbc_item_use: FAULT: ' .. m) return end
	done('TEST FAIL: tbc_item_use: ' .. m)
end
local function at_(id) local x, y, h = PSTF_SpritePos(id, 1) return math.floor(x), math.floor(y), h end
local function jump(id, dx, dy)
	local x, y = at_(me)
	PSTF_EvalAs(id, string.format('JumpToPoint([%d.%d])', x + dx, y + dy), 1)
end
local parts = {
	{item = 'BONECHRM', on = 'Myself'},
	{item = 'BANDAGE', on = 'Player2', dx = -110},
	{item = 'CLOTCHRM', on = 'Player2', dx = -110, again = 'BANDAGE'},
	{item = 'BANDAGE', on = 'Player2', dx = -30},
}
function pstfTestTick()
	n = n + 1
	if n == 2 then
		me, ally = PSTF_PartyId(0), PSTF_PartyId(1)
		PSTF_AttackEndsTurn(0)  -- the parts need the turn to stay open
		for _, r in ipairs({'BONECHRM', 'BANDAGE', 'CLOTCHRM'}) do PSTF_EvalAs(me, 'GiveItemCreate("' .. r .. '",Myself,5,0,0)', 0) end
		jump(thug, 170, 0)
	elseif n == 4 then for l = 0, 7 do PSTF_EvalAs(thug, 'ChangeAIScript("",' .. l .. ')', 0) end
	elseif n == 12 then PSTF_MakeEnemy(thug) PSTF_SetHp(thug, 900, 900) end
	if n < 14 then return end
	if n > 6000 then return done('TEST FAIL: tbc_item_use: took too long in part ' .. phase) end
	local cur, _, _, used, acting, ft = PSTF_TbcCurrent()
	if cur == -1 then if n > 400 then done('TEST FAIL: tbc_item_use: no fight') end return end
	if cur ~= was then
		was, at, ordered, seen, gone, spent, second = cur, n, 0, 0, 0, 0, 0
		if cur == me then
			phase = phase + 1
			if not parts[phase] then
				return done(bad == 0 and 'tbc_item_use: ok' or 'TEST FAIL: tbc_item_use: ' .. bad .. ' faults')
			end
			PSTF_SetHp(me, 400, 400)
			PSTF_SetHp(ally, 20, 200)
			if parts[phase].dx then jump(ally, parts[phase].dx, 0) end
		end
		return
	end
	local p = parts[phase]
	if cur ~= me or not p then
		if n - at > 5 and n % 5 == 0 then PSTF_EndTurn() end
		return
	end
	if n - at == 10 then
		ordered = n
		_, _, hp0 = at_(ally)
		left0 = ft
		PSTF_EvalAs(me, string.format('UseItem("%s",%s)', p.item, p.on), 1)
		return
	end
	if ordered == 0 then return end
	if used and used ~= 0 and spent == 0 then spent = n end
	local c = PSTF_Attached(me, 1)
	if phase == 1 then
		if c > 0 and seen == 0 then seen = n PSTF_Attached(me) end
		if c == 0 and seen > 0 and gone == 0 then gone = n end
	end
	if p.again and n - ordered == 90 then
		_, _, second = at_(ally)
		PSTF_EvalAs(me, string.format('UseItem("%s",%s)', p.again, p.on), 1)
	end
	if n - ordered < 170 then return end
	local _, _, hp = at_(ally)
	PSTF_Note(string.format('tbc_item_use: part %d %s on %s: action used %s ticks after the order, ally hp %d -> %d, %.1f -> %.1f ft, picture up %s ticks',
		phase, p.item, p.on, spent > 0 and spent - ordered or 'never', hp0, hp, left0, ft,
		seen == 0 and 'no' or gone > 0 and tostring(gone - seen) or 'still up after ' .. (n - seen)))
	if phase == 1 then
		if seen == 0 then fail('the Bone Charm showed no picture')
		elseif gone == 0 or gone - seen > 60 then fail('the Bone Charm\'s picture goes on') end
		if PSTF_Effects and PSTF_StatusFxEffects then PSTF_StatusFxEffects(me) end
	else
		if hp <= hp0 and p.item == 'BANDAGE' then fail('part ' .. phase .. ': the ally was not healed') end
		if p.dx < -100 and left0 - ft < 0.5 then fail('part ' .. phase .. ': no step was needed, the setup is wrong') end
	end
	if spent == 0 then fail('part ' .. phase .. ': ' .. p.item .. ' took no action') end
	if p.again and hp > second then fail('part ' .. phase .. ': a second item was used in the same turn') end
	if not pstfTestTick then return end
	ordered = 0
	PSTF_EndTurn()
end
