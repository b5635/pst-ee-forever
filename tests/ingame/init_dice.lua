-- SPDX-License-Identifier: GPL-2.0-or-later
-- Initiative dice ([tbc] initiative_dice, init_dice.h) at a real fight's start with the 8-member party: a d10 per
-- combatant is thrown, every die ends on its combatant's roll, GL draws them (no failed draw), sounds play, the
-- initiative portraits stay hidden until the dice are gone and show right after.
-- The option is off by default, so turn it on for the run:
-- Run: tools\with_ini.ps1 -Set 'tbc.initiative_dice=1' -Run { tools\launch.ps1 -Save 000000200 -Lua tests\ingame\init_dice.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'} -Until 'init_dice: ok|TEST FAIL' -Close -Timeout 300 }
-- The default (off) fails it ("never thrown"): the toggle check.
-- Log: `tbc: initiative dice: N thrown ...`, combat.log `INIT` (each die: roll, initiative, look).
local f, enemy, seenOn, offAt, onFrames, hiddenOk = 0, -1, false, nil, 0, true
local last
local function fail(msg) PSTF_Note('TEST FAIL: init_dice: ' .. msg) pstfTestTick = nil end
local function state()
	local on, dice, throws, t, still, endMs, match, knocks, sounds, draws, fails, hidden = PSTF_InitDice(1)
	return {on = on, dice = dice, throws = throws, t = t, still = still, endMs = endMs, match = match, knocks = knocks,
		sounds = sounds, draws = draws, fails = fails, hidden = hidden == 1}
end
function pstfTestTick()
	f = f + 1
	if f == 2 then
		if PSTF_PartyId(7) == -1 then return fail('needs the 8-member save 000000200') end
		enemy = PSTF_MakeEnemyNearest()
		if enemy == -1 then return fail('no creature to make hostile') end
		return
	end
	if f < 3 then return end
	if enemy ~= -1 and f % 20 == 3 then PSTF_SetHp(enemy, 400) end  -- the fight lasts past the dice
	local s = state()
	last = s
	if s.on ~= 0 then
		if not seenOn then
			seenOn = true
			PSTF_Note(string.format('init_dice: %d dice out', s.dice))
		end
		onFrames = onFrames + 1
		-- the initiative portraits wait for the dice
		if pstfTbc.on and pstfCardOn(1) then hiddenOk = false end
		return
	end
	if not seenOn then
		if f > 600 then return fail('never thrown (fight ' .. tostring(pstfTbc.on) .. ')') end
		return
	end
	offAt = offAt or f
	if f - offAt < 3 then return end
	PSTF_InitDice()
	PSTF_Note(string.format('init_dice: %d dice, %d on their roll, all still at %.0f ms, gone at %.0f ms, %d knocks, %d sounds, %d draws, %d failed, %d frames on',
		s.dice, s.match, s.still, s.endMs, s.knocks, s.sounds, s.draws, s.fails, onFrames))
	if s.dice < 2 then return fail('only ' .. s.dice .. ' dice for a party of 8 and a foe') end
	if s.match ~= s.dice then return fail(string.format('%d of %d dice end on their roll', s.match, s.dice)) end
	if s.draws < 10 or s.fails > 0 then return fail(string.format('GL: %d draws, %d failed', s.draws, s.fails)) end
	if s.sounds < 3 then return fail('only ' .. s.sounds .. ' dice sounds played') end
	if s.still > 1700 then return fail('dice still moving after ' .. s.still .. ' ms') end
	if not hiddenOk then return fail('initiative portraits shown while the dice were out') end
	if not pstfTbc.on then return fail('the fight ended before the dice were put away') end
	if not pstfCardOn(1) then return fail('portraits not shown after the dice') end
	PSTF_Note('init_dice: ok')
	pstfTestTick = nil
end
