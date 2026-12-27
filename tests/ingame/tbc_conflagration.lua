-- SPDX-License-Identifier: GPL-2.0-or-later
-- Conflagration (SPWI902) in a turn-based fight plays through in its caster's own turn: the camera swings round him, the screen goes dark,
-- the movie plays, the flames come down, the world is drawn and free again. It used to run for one round's 75 ticks and then stand still
-- in the dark until the caster's next turn (minutes), and the frozen world stopped everybody else's big spells too.
--   tools\itest.ps1 -Save 000000990 -Lua tests\ingame\tbc_conflagration.lua -Env @{PSTF_TEST_TICK='1'} -Until 'tbc_conflagration: ok|TEST FAIL' -Timeout 300
-- End Turn is asked for as soon as it begins: the turn must wait for all of it. Needs [tbc] turn_based=1.
-- Prefix pstfConf = {spell = 2802} tries another movie spell the same way (2807 cannon, 2802 meteors, 2914 rune, 2901 host).
local spell = (pstfConf or {}).spell or 2902
local foe = 0x180018
local f, tno, cast, froze, frozeAt, over, hp0, burned = 0, nil, nil, false, nil, nil, nil, false
local function fail(m) PSTF_Note('TEST FAIL: tbc_conflagration: ' .. m) pstfTestTick = nil end
function pstfTestTick()
	f = f + 1
	if f == 3 then
		tno = PSTF_PartyId(0)
		PSTF_SharedTurns(0)  -- one at a time, or the orders go to the next of his group while his spell runs
		for _, l in ipairs({'LEVEL', 'LEVEL2', 'LEVEL3'}) do C:Eval('ChangeStat(Myself,' .. l .. ',20,SET)', 0) end
	elseif f == 14 then
		PSTF_SetHp(foe, 3000, 3000)
		for i = 0, 7 do local p = PSTF_PartyId(i) if p ~= -1 then PSTF_SetHp(p, 900, 900) end end
		PSTF_MakeEnemy(foe)
	end
	if f < 20 then return end
	local cur, round = PSTF_TbcCurrent()
	local _, _, _, frozen = PSTF_Cinematic()
	if not cast then
		if f > 900 then return fail('no turn for the Nameless One') end
		if cur == tno then
			local fx, fy = PSTF_SpritePos(foe, 1)
			PSTF_EvalAs(tno, string.format('JumpToPoint([%d.%d])', fx - 150, fy + 30), 1)
			PSTF_EvalAs(tno, 'SpellNoDec(NearestEnemyOf(Myself),' .. spell .. ')')
			local _, _, h = PSTF_SpritePos(foe, 1)
			cast, hp0 = {at = f, round = round}, h
		elseif cur ~= -1 and f % 10 == 0 then PSTF_EndTurn() end
		return
	end
	if frozen == 1 and not froze then froze, frozeAt = true, f PSTF_EndTurn() PSTF_Note('tbc_conflagration: the spell froze the world') end
	if not froze then
		if f - cast.at > 400 then return fail('the spell never began') end
		return
	end
	if cur ~= tno or round ~= cast.round then
		if frozen == 1 then
			return fail(string.format('the turn went on to %X after %d ticks with the spell still holding the world', cur, f - frozeAt))
		end
		if not over then return fail('the turn ended as the spell let go') end
	end
	if frozen == 0 and not over then over = f PSTF_Note(string.format('tbc_conflagration: the world is free again after %d ticks', f - frozeAt)) end
	if over then
		local _, _, h = PSTF_SpritePos(foe, 1)
		if h and h < hp0 then burned = true end
		if f - over > 20 then
			if spell == 2902 and not burned then return fail('the target did not burn') end
			PSTF_Note(string.format('tbc_conflagration: ok: %d ticks in its own turn, target hp %d -> %d', over - frozeAt, hp0, h or -1))
			pstfTestTick = nil
		end
	elseif f - frozeAt > 2400 then return fail("still frozen after 2400 ticks") end
end
