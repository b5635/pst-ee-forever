-- SPDX-License-Identifier: GPL-2.0-or-later
-- [tbc] turn_lock, issue #4: a party member the player cannot command shows no controls and its turn ends by itself. The
-- Nameless One's turns in the Hive, one after the other: stunned in the middle of one (over at once), free again, panicked in
-- the middle of one and at the start of the next, then the same with confusion and feeblemind (a real click on the ground
-- does nothing), then a turn that is the player's again.
--   tools\launch.ps1 -Save 000000126 -Lua tests\ingame\tbc_turn_lock.lua -Env @{PSTF_TEST_TICK='1'}
--     -Until 'tbc_turn_lock: ok|TEST FAIL' -Close -Timeout 300
-- Toggle check: with_ini.ps1 -Set 'tbc.turn_lock=0' fails it at the first condition.
local thug = 0x180018
local n, me, turn, since, was, tx, ty, clicked = 0, -1, 0, 0, -1, 0, 0, false
-- what hits it on which of its turns: opcode, param2, seconds; locked: the turn begins out of the player's hands
local plan = {
	{op = 45, p2 = 0, s = 4, what = 'stunned'}, {op = 24, p2 = 0, s = 9, what = 'panicked'}, {locked = true, what = 'panicked'},
	{op = 128, p2 = 0, s = 9, what = 'confused'}, {locked = true, what = 'confused'},
	{op = 76, p2 = 0, s = 9, what = 'feebleminded'}, {locked = true, what = 'feebleminded', click = true}, {free = true}}
local hit, lockedTicks = false, 0
local function fail(m) PSTF_Note('TEST FAIL: tbc_turn_lock: ' .. m) PSTF_PreviewAt(-1, -1) pstfTestTick = nil end
local function noControls(p)
	if pstfParty() then return 'the turn strip shows' end
	if pstfBarShown() then return 'the hotbar shows' end
	if (pstfTbc.pathFt or 0) > 0 or pstfPathLabelOn() then return 'a move line shows (' .. tostring(pstfTbc.pathFt) .. ' ft)' end
	if PSTF_PlayerEndTurn() then return 'End Turn was taken' end
	if PSTF_Maneuver('run') then return 'Run was taken' end
	if pstfTbc.canEnd then return 'canEnd is set' end
	if not (pstfTbc.msg or ''):find('Nameless One', 1, true) then return 'the message does not name him: ' .. tostring(pstfTbc.msg) end
	for i = 1, 24 do
		local on, _, _, _, _, _, _, text = PSTF_CombatText(i)
		if on and on ~= 0 and text == Infinity_FetchString(28081) then return "the engine's second word for Confused shows" end
	end
end
function pstfTestTick()
	n = n + 1
	if n == 2 then
		PSTF_SharedTurns(0)  -- one turn at a time: this test follows a single creature's
		me = PSTF_PartyId(0)
		local x, y = PSTF_SpritePos(me, 1)
		PSTF_EvalAs(thug, string.format('JumpToPoint([%d.%d])', math.floor(x + 200), math.floor(y)), 1)
	elseif n == 4 then
		for l = 0, 7 do PSTF_EvalAs(thug, 'ChangeAIScript("",' .. l .. ')', 0) end
	elseif n == 12 then
		PSTF_MakeEnemy(thug)
		PSTF_SetHp(thug, 900, 900)
	end
	if n < 14 then return end
	if n > 6000 then return fail('took too long at turn ' .. turn) end
	for s = 0, 7 do
		local p = PSTF_PartyId(s)
		if p and p ~= -1 then PSTF_SetHp(p, 60, 60) end
	end
	local cur, _, party = PSTF_TbcCurrent()
	if cur == -1 then
		if n > 400 or turn > 0 then fail('no fight') end
		return
	end
	local p = plan[turn]
	if cur ~= was then
		if was == me and p then
			if p.what == 'stunned' and (not hit or n - since > 20) then return fail('the stunned turn did not end at once') end
			PSTF_Note(string.format('tbc_turn_lock: turn %d (%s) over after %d ticks, %d of them locked', turn, p.what or 'free',
				n - since, lockedTicks))
			if lockedTicks == 0 and p.what ~= 'stunned' then return fail('turn ' .. turn .. ' ended without ever being locked') end
		end
		was, since = cur, n
		if cur == me then turn, hit, lockedTicks, clicked = turn + 1, false, 0, false end
		return
	end
	if cur ~= me then
		if party and n % 5 == 0 then PSTF_EndTurn() end
		return
	end
	p = plan[turn]
	local t = n - since
	local x, y = PSTF_SpritePos(me, 1)
	local on, locked, orders, canEnd, control = PSTF_TurnLock(-1, 1)
	if t == 1 then PSTF_PreviewAt(math.floor(x - 80), math.floor(y + 20)) end
	if t < 6 then
		if t == 5 and not p.locked and (locked ~= 0 or orders ~= 1 or canEnd ~= 1) then
			return fail(string.format('turn %d should be the player\'s: locked %d orders %d end %d control %d', turn, locked, orders, canEnd, control))
		end
		if p.locked and locked == 0 and t > 1 then return fail('turn ' .. turn .. ' began with controls (' .. p.what .. ')') end
	end
	if p.op and t == 12 then
		if not pstfParty() or not pstfBarShown() or (pstfTbc.pathFt or 0) <= 0 then return fail('no controls on a free turn') end
		if PSTF_StatusFxApply(me, p.op, 0, p.p2, p.s) ~= 1 then return fail(p.what .. ' did not land') end
		hit = true
		return
	end
	if (hit and t > 16) or (p.locked and t > 3) then
		if locked == 0 then return fail(string.format('turn %d: %s, but the player has it (state %X)', turn, p.what, PSTF_State(me, 1))) end
		lockedTicks = lockedTicks + 1
		local why = noControls()
		if why then return fail('turn ' .. turn .. ' (' .. p.what .. '): ' .. why) end
		if p.click and not clicked then
			clicked, tx, ty = true, x, y
			PSTF_Input(string.format('world %d %d; wait 150; click 1', math.floor(x - 90), math.floor(y + 20)))
		elseif p.click and math.abs(x - tx) + math.abs(y - ty) > 4 then
			return fail('a click walked it while it was not the player\'s')
		end
		if t > 260 then return fail('turn ' .. turn .. ' (' .. p.what .. ') never ended') end
	elseif hit and t > 13 then
		lockedTicks = lockedTicks + locked
	end
	if p.free and t == 12 then
		if not pstfParty() or not pstfBarShown() or (pstfTbc.pathFt or 0) <= 0 then return fail('the controls did not come back') end
		if not PSTF_PlayerEndTurn() then return fail('End Turn refused on a free turn') end
		PSTF_PreviewAt(-1, -1)
		PSTF_Note('tbc_turn_lock: ok')
		pstfTestTick = nil
	end
end
