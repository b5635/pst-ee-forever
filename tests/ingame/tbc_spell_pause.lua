-- SPDX-License-Identifier: GPL-2.0-or-later
-- [tbc] spell_pause_ms: Dak'kon casts Armor on himself with no feet spent. End Turn stays refused for about 2 s after the spell
-- is over (the probe's countdown runs from 2000 to 0), then it is taken. The Nameless One's attack gets no pause.
--   tools\itest.ps1 -Save 000000126 -Lua tests\ingame\tbc_spell_pause.lua -Env @{PSTF_TEST_TICK='1'}
--     -Until 'tbc_spell_pause: ok|TEST FAIL' -Timeout 300
-- Toggle check: with_ini.ps1 -Set 'tbc.spell_pause_ms=0' fails it.
local thug = 0x180018
local n, dak, me, step, at, casts0, was = 0, -1, -1, 0, 0, 0, -1
local t0, top, saw = 0, 0, 0
local doneSpell, doneHit = false, false
local function fail(m) PSTF_Note('TEST FAIL: tbc_spell_pause: ' .. m) pstfTestTick = nil end
function pstfTestTick()
	n = n + 1
	if n == 2 then
		me = PSTF_PartyId(0)
		for s = 0, 7 do
			local id = PSTF_PartyId(s)
			local _, _, _, _, ref = PSTF_SpritePos(id, 1)
			if id ~= -1 and ref and Infinity_FetchString(ref):find('Dak') then dak = id end
		end
		if dak == -1 then return fail("Dak'kon must be in the party") end
		PSTF_EvalAs(dak, 'AddXPObject(Myself,3000000)')
		local x, y = PSTF_SpritePos(me, 1)
		PSTF_EvalAs(thug, string.format('JumpToPoint([%d.%d])', math.floor(x + 60), math.floor(y)), 1)
	elseif n == 4 then
		for l = 0, 7 do PSTF_EvalAs(thug, 'ChangeAIScript("",' .. l .. ')', 0) end
	elseif n == 12 then
		PSTF_MakeEnemy(thug)
		PSTF_SetHp(thug, 900, 900)
	end
	if n < 14 then return end
	if n > 5000 then return fail('took too long') end
	local cur, _, party, used = PSTF_TbcCurrent()
	if cur == -1 then
		if n > 400 then fail('no fight') end
		return
	end
	if cur ~= was then
		if step > 0 then return fail('the turn ended in step ' .. step) end
		was, at = cur, n
		return
	end
	if doneSpell and doneHit then
		PSTF_Note('tbc_spell_pause: ok')
		pstfTestTick = nil
		return
	end
	if not ((cur == dak and not doneSpell) or (cur == me and not doneHit)) then
		if party and n % 5 == 0 then PSTF_EndTurn() end
		return
	end
	local _, _, orders, canEnd, _, hold, _, _, _, left = PSTF_TurnLock(-1, 1)
	if step == 0 then
		if n - at < 10 then return end
		if canEnd ~= 1 or left ~= 0 then return fail('a fresh turn is not free') end
		casts0, top, saw = PSTF_Casts(dak), 0, 0
		PSTF_EvalAs(cur, cur == dak and 'SpellNoDec(Myself,2102)' or 'Attack(NearestEnemyOf(Myself))')
		step, at = 1, n
		return
	end
	if n - at > 500 then return fail('hangs (hold ' .. hold .. ', pause ' .. left .. ')') end
	if n - at < 4 then return end
	if cur == me then
		if left ~= 0 then return fail('a melee attack got a pause') end
		if canEnd == 0 or not used then return end
		doneHit = true
	else
		if left > 0 then
			if canEnd ~= 0 or orders ~= 0 then return fail('free with ' .. left .. ' ms of the pause left') end
			if left > top or left == 2000 then t0 = Infinity_GetClockTicks() end
			top = math.max(top, left)
			if left < 2000 then saw = saw + 1 end
			if n % 7 == 0 and PSTF_PlayerEndTurn() then return fail('End Turn was taken in the pause') end
			return
		end
		if canEnd == 0 or not used then return end
		if PSTF_Casts(dak) <= casts0 then return fail('the spell never went off') end
		local ms = Infinity_GetClockTicks() - t0
		PSTF_Note(string.format('tbc_spell_pause: the pause took %d ms, %d ticks', ms, saw))
		if saw < 15 or ms < 1700 or ms > 3000 then return fail('no 2 s pause after the spell') end
		doneSpell = true
	end
	if not PSTF_PlayerEndTurn() then return fail('End Turn refused after the action') end
	step = 0
end
