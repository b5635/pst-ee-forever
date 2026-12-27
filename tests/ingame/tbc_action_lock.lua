-- SPDX-License-Identifier: GPL-2.0-or-later
-- [tbc] turn_lock: nothing cuts an action short. Dak'kon casts Magic Missile at the thug: the End Turn button is refused and a real
-- click on the ground walks him nowhere until the last missile has landed, then both work. The Nameless One attacks: End Turn is
-- refused from the order to the end of the swings.
--   tools\launch.ps1 -Save 000000126 -Lua tests\ingame\tbc_action_lock.lua -Env @{PSTF_TEST_TICK='1'}
--     -Until 'tbc_action_lock: ok|TEST FAIL' -Close -Timeout 300
-- Toggle check: with_ini.ps1 -Set 'tbc.turn_lock=0' fails it at the first End Turn.
local thug = 0x180018
local n, dak, me, step, at, casts0, hp0, x0, y0, flew = 0, -1, -1, 0, 0, 0, 0, 0, 0, false
local hpFree = 0
local doneSpell, doneHit, holds, was = false, false, {}, -1
local function fail(m) PSTF_Note('TEST FAIL: tbc_action_lock: ' .. m) pstfTestTick = nil end
local function hp(id) local _, _, h = PSTF_SpritePos(id, 1) return h or 0 end
function pstfTestTick()
	n = n + 1
	if n == 2 then
		PSTF_AttackEndsTurn(0) -- the turn must go on after the attack: End Turn works again then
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
	local cur, _, party, used, acting = PSTF_TbcCurrent()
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
		PSTF_Note('tbc_action_lock: ok')
		pstfTestTick = nil
		return
	end
	local mine = (cur == dak and not doneSpell) or (cur == me and not doneHit)
	if not mine then
		if party and n % 5 == 0 then PSTF_EndTurn() end
		return
	end
	local _, _, orders, canEnd, _, hold = PSTF_TurnLock(-1, 1)
	if step == 0 then
		if n - at < 10 then return end
		if canEnd ~= 1 or orders ~= 1 then return fail('a fresh turn is not free (hold ' .. hold .. ')') end
		x0, y0 = PSTF_SpritePos(cur, 1)
		holds, flew, hp0, casts0 = {}, false, hp(thug), PSTF_Casts(dak)
		PSTF_EvalAs(cur, cur == dak and 'SpellNoDec(NearestEnemyOf(Myself),2107)' or 'Attack(NearestEnemyOf(Myself))')
		step, at = 1, n
		return
	end
	local t = n - at
	if t > 400 then return fail('step ' .. step .. ' hangs (hold ' .. hold .. ')') end
	if step == 1 then
		if t < 4 then return end
		holds[hold] = (holds[hold] or 0) + 1
		if canEnd == 0 then
			if t % 6 == 0 and PSTF_PlayerEndTurn() then return fail('End Turn was taken in the middle of it') end
			if not pstfEndTurnOff() then return fail('the End Turn button is not grey') end
			if (pstfTbc.pathFt or 0) > 0 and orders == 0 then return fail('a move line while no order is taken') end
			local x, y = PSTF_SpritePos(cur, 1)
			if cur == dak then
				if t == 8 or (PSTF_Casts(dak) > casts0 and not flew) then
					flew = PSTF_Casts(dak) > casts0
					PSTF_Input(string.format('world %d %d; wait 60; click 1', math.floor(x0 - 80), math.floor(y0 + 40)))
				end
				if math.abs(x - x0) + math.abs(y - y0) > 4 then return fail('a click walked the caster before its spell was over') end
			end
			return
		end
		-- free again: everything must be over
		local h = {}
		for k, v in pairs(holds) do h[#h + 1] = k .. 'x' .. v end
		table.sort(h)
		local sum = string.format('after %d ticks, holds %s, foe hp %d -> %d', t, table.concat(h, ' '), hp0, hp(thug))
		if cur == dak then
			if PSTF_Casts(dak) <= casts0 then return fail('the spell never went off: ' .. sum) end
			if hp(thug) >= hp0 then return fail('End Turn is free before the missiles landed: ' .. sum) end
			if not holds[3] then return fail('the spell itself held nothing: ' .. sum) end
		elseif not holds[2] or not used then
			return fail('the attack held nothing: ' .. sum)
		end
		PSTF_Note('tbc_action_lock: ' .. (cur == dak and 'Magic Missile' or 'attack') .. ' over ' .. sum)
		if orders ~= 1 then return fail('no orders after the action') end
		step, at, hpFree = 2, n, hp(thug)
		return
	end
	-- step 2: nobody pressed End Turn since; the refused presses must not come back
	if t == 20 then
		if cur == dak and hp(thug) ~= hpFree then return fail(string.format('a missile landed after End Turn was free (hp %d -> %d)', hpFree, hp(thug))) end
		if cur == dak then doneSpell = true else doneHit = true end
		if not PSTF_PlayerEndTurn() then return fail('End Turn refused after the action') end
		step = 0
	end
end
