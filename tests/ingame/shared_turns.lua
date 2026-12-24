-- SPDX-License-Identifier: GPL-2.0-or-later
-- [tbc] shared_turns: Morte 1st, the Nameless One 2nd, a thug 3rd (PSTF_SetInitiative), everybody else after it.
-- Round A: both act; the orders go from one to the other by a real click on the turn order card, by the portrait and by a real
-- click on the body; Morte is sent off and walks on while the Nameless One has the orders; the Nameless One ends his turn: Morte's
-- goes on, the thug waits; only after Morte's the thug goes. Round B: Morte ends first, then he. Round C: both attack at the
-- same time. Round D: the one with the orders panics: the other one gets them. Round F: the
-- Nameless One begins it confused: Morte has the orders, the game rolls his confusion once. Round E: switched off: one after the other.
--   tools\launch.ps1 -Save 000000126 -Lua tests\ingame\shared_turns.lua -Env @{PSTF_TEST_TICK='1'}
--     -Until 'shared_turns: ok|TEST FAIL|test tick error' -Close -Timeout 300
-- Toggle check: with_ini.ps1 -Set 'tbc.shared_turns=0' fails it in round A.
local thug = 0x180018
local n, tno, morte, step, at, r0, was = 0, -1, -1, 0, 0, 0, -1
local round, inRound, foeTurns, x0, y0, ft0 = 'A', -1, 0, 0, 0, 0
local together, rolls0 = 0, 0
local function fail(m) PSTF_Note('TEST FAIL: shared_turns: round ' .. round .. ' step ' .. step .. ': ' .. m) pstfTestTick = nil end
local function group() local ids, each, on, groups, large, sw, sel = PSTF_SharedTurns() return ids, each, sw, sel end
local function card(id) for i, c in ipairs(pstfTbc.cards) do if c.id == id then return i, c end end end
local function go(s) step, at = s, n end
local function feet(id)
	local _, each = group()
	for i, ft in each:gmatch('(%-?%d+):([%d%.%-]+):') do if tonumber(i) == id then return tonumber(ft) end end
	return -1
end
-- the one who has the orders: selected alone, the big card, the hotbar's owner; the other one's card is ready
local function commands(id, other)
	local ids, _, _, sel = group()
	if ids ~= (id .. (other and ',' .. other or '')) and other then return 'the group is ' .. ids end
	if PSTF_TbcCurrent() ~= id then return 'the orders are with ' .. PSTF_TbcCurrent() end
	if sel ~= tostring(id) then return 'selected: ' .. sel end
	local _, c = card(id)
	if not c.active or c.ready then return 'its card is not the big one' end
	if other then
		local _, o = card(other)
		if o.active or not o.ready or not o.sw or o.grey then return "the other one's card is not ready to click" end
	end
end
local function clickCard(id)
	local i = card(id)
	local x, y, w, h = Infinity_GetArea('pstfCardBtn' .. i)
	PSTF_Input(string.format('move %d %d; wait 60; click 1; wait 60; move 300 400', x + math.floor(w / 2), y + math.floor(h / 2)))
end
local function slotOf(id) for s = 0, 8 do if PSTF_PartyId(s) == id then return s end end end

local rounds = {}
rounds.A = function(t)
	if step == 0 then
		if t < 15 then return end
		local bad = commands(morte, tno)
		if bad then return fail(bad) end
		if PSTF_Shot then PSTF_Shot((PSTF_SHOT_TO or 'pst_forever/logs') .. '/shared_turns.bmp') end -- env PSTF_CMD_DIR
		clickCard(tno) go(1)
	elseif step == 1 and t > 15 then
		local bad = commands(tno, morte)
		if bad then return fail('after a click on his card: ' .. bad) end
		Infinity_OnPortraitLClick(slotOf(morte)) go(2)
	elseif step == 2 and t > 15 then
		local bad = commands(morte, tno)
		if bad then return fail("after a click on Morte's portrait: " .. bad) end
		local x, y = PSTF_SpritePos(tno, 1)
		PSTF_Input(string.format('world %d %d; wait 250; click 1', math.floor(x), math.floor(y))) go(3)
	elseif step == 3 and t > 25 then
		local bad = commands(tno, morte)
		if bad then return fail('after a click on his body: ' .. bad) end
		Infinity_OnPortraitLClick(slotOf(morte)) go(4)
	elseif step == 4 and t > 10 then
		x0, y0 = PSTF_SpritePos(morte, 1)
		ft0 = feet(morte)
		PSTF_EvalAs(morte, string.format('MoveToPoint([%d.%d])', math.floor(x0 - 150), math.floor(y0 + 10)), 1) go(5)
	elseif step == 5 and t > 8 then
		local x = PSTF_SpritePos(morte, 1)
		if math.abs(x - x0) < 4 then if t > 80 then fail('Morte does not walk') end return end
		x0 = x
		clickCard(tno) go(6)
	elseif step == 6 and t > 12 then
		local bad = commands(tno, morte)
		if bad then return fail('switched while Morte walks: ' .. bad) end
		if t < 60 then return end
		local x = PSTF_SpritePos(morte, 1)
		if math.abs(x - x0) < 40 then return fail('Morte stopped when the orders went on: ' .. (x - x0) .. ' px') end
		if feet(morte) >= ft0 - 1 then return fail("Morte's walk cost nothing: " .. feet(morte)) end
		if feet(tno) ~= feet(tno) or feet(tno) < 30 then return fail("Morte's walk cost the Nameless One " .. feet(tno)) end
		if not PSTF_PlayerEndTurn() then return fail('End Turn refused') end
		go(7)
	elseif step == 7 and t > 5 then
		-- the user's case: his turn is over, Morte's is not: on with Morte, the thug waits
		local bad = commands(morte)
		if bad then return fail('after End Turn of the Nameless One: ' .. bad) end
		if feet(morte) ~= -1 then return fail('still a group') end
		local _, c = card(tno)
		if not c.done or not c.grey then return fail('his card is not done') end
		if t < 60 then return end
		if not PSTF_PlayerEndTurn() then return fail("End Turn of Morte's refused") end
		go(8)
	elseif step == 8 and t > 30 then return fail("the thug's turn does not come") end
end
rounds.B = function(t)
	if step == 0 and t > 15 then
		local bad = commands(morte, tno)
		if bad then return fail(bad) end
		if feet(morte) < 30 or feet(tno) < 30 then return fail('no fresh feet: ' .. feet(morte) .. ' ' .. feet(tno)) end
		if not PSTF_PlayerEndTurn() then return fail('End Turn refused') end
		go(1)
	elseif step == 1 and t > 40 then
		local bad = commands(tno)
		if bad then return fail('after End Turn of Morte: ' .. bad) end
		if not PSTF_PlayerEndTurn() then return fail('End Turn refused') end
		go(8)
	elseif step == 8 and t > 30 then return fail("the thug's turn does not come") end
end
rounds.C = function(t)
	local _, each = group()
	local busy = 0
	for _, _, _, hold in each:gmatch('(%-?%d+):([%d%.%-]+):(%d):(%d+);') do if hold ~= '0' then busy = busy + 1 end end
	if busy == 2 then together = together + 1 end
	if step == 0 and t > 15 then
		local x, y = PSTF_SpritePos(thug, 1)
		PSTF_EvalAs(morte, string.format('JumpToPoint([%d.%d])', math.floor(x - 45), math.floor(y)), 1)
		PSTF_EvalAs(tno, string.format('JumpToPoint([%d.%d])', math.floor(x + 45), math.floor(y)), 1) go(1)
	elseif step == 1 and t > 15 then
		PSTF_EvalAs(morte, 'Attack(NearestEnemyOf(Myself))') go(2)
	elseif step == 2 and t > 3 then
		clickCard(tno) go(3)
	elseif step == 3 and t > 6 then
		if PSTF_TbcCurrent() ~= tno then if t > 40 then fail('no switch while Morte attacks') end return end
		PSTF_EvalAs(tno, 'Attack(NearestEnemyOf(Myself))') go(4)
	elseif step == 4 and t > 20 then
		-- End Turn for whoever has the orders, as soon as it is free
		if t % 10 == 0 then PSTF_PlayerEndTurn() end
		if t > 600 then return fail('the attacks hang') end
	end
end
rounds.D = function(t)
	if step == 0 and t > 15 then
		local bad = commands(morte, tno)
		if bad then return fail(bad) end
		PSTF_StatusFxApply(morte, 24, 0, 0, 4) go(1)
	elseif step == 1 and t > 25 then
		if PSTF_TbcCurrent() ~= tno then return fail('Morte panics but the orders stay with ' .. PSTF_TbcCurrent()) end
		if not PSTF_PlayerEndTurn() then return fail('End Turn refused') end
		go(8)
	elseif step == 8 and t > 900 then return fail("the thug's turn does not come") end
end
rounds.F = function(t)
	if step == 0 and t > 1 then
		if t < 60 then return end
		local cur = PSTF_TbcCurrent()
		if cur ~= morte then return fail('the orders are not with Morte but ' .. cur) end
		local r = (PSTF_Confusion(1)) - rolls0
		if r ~= 1 then return fail(r .. ' confusion rolls for the Nameless One') end
		if PSTF_TurnSwitch(tno) then return fail('a confused one takes the orders') end
		go(1)
	elseif step == 1 and t % 10 == 0 and PSTF_PlayerEndTurn() then go(8)
	elseif step == 8 and t > 900 then return fail("the thug's turn does not come") end
end
rounds.E = function(t)
	if step == 0 and t > 15 then
		if group() ~= '' then return fail('switched off, still a group: ' .. group()) end
		local cur = PSTF_TbcCurrent()
		if cur ~= morte then return fail('not Morte first but ' .. cur) end
		PSTF_EndTurn() go(1)
	elseif step == 1 and PSTF_TbcCurrent() == tno then
		PSTF_EndTurn() go(8)
	elseif step == 1 and t > 900 then return fail('his turn does not come') end
end
local after = {A = 'B', B = 'C', C = 'D', D = 'F', F = 'E'}
function pstfTestTick()
	n = n + 1
	if n == 2 then
		tno = PSTF_PartyId(0)
		for s = 0, 8 do
			local id = PSTF_PartyId(s)
			local _, _, _, _, ref = PSTF_SpritePos(id, 1)
			if id and id ~= -1 and ref and Infinity_FetchString(ref):find('Morte') then morte = id end
		end
		if morte == -1 then return fail('Morte must be in the party') end
		local x, y = PSTF_SpritePos(tno, 1)
		PSTF_EvalAs(thug, string.format('JumpToPoint([%d.%d])', math.floor(x + 200), math.floor(y)), 1)
	elseif n == 4 then
		for l = 0, 7 do PSTF_EvalAs(thug, 'ChangeAIScript("",' .. l .. ')', 0) end
	elseif n == 12 then
		PSTF_MakeEnemy(thug)
		PSTF_SetHp(thug, 900, 900)
	end
	if n < 14 then return end
	if n > 6000 then return fail('took too long') end
	for s = 0, 8 do
		local p = PSTF_PartyId(s)
		if p and p ~= -1 then PSTF_SetHp(p, 60, 60) end
	end
	local cur, r, party = PSTF_TbcCurrent()
	if cur == -1 then
		if n > 400 or r0 > 0 then fail('no fight') end
		return
	end
	if r0 == 0 then
		r0 = r
		PSTF_SetInitiative(morte, -60) PSTF_SetInitiative(tno, -50) PSTF_SetInitiative(thug, -40)
	end
	-- a round of the test is over once the thug has had its turn after both
	if cur == thug and was ~= thug and inRound ~= -1 then
		if step ~= 8 and round ~= 'C' then return fail('the thug goes while a party member still acts') end
		if round == 'C' then
			if step ~= 4 then return fail('the attacks were cut short') end
			if together < 5 then return fail('the two never acted at the same time (' .. together .. ' ticks)') end
			PSTF_Note('shared_turns: both busy with their attacks for ' .. together .. ' ticks')
		end
		PSTF_Note('shared_turns: round ' .. round .. ' ok')
		if round == 'E' then
			PSTF_SharedTurns(1)
			PSTF_Note('shared_turns: ok')
			pstfTestTick = nil
			return
		end
		round, inRound = after[round], -1
		if round == 'E' then PSTF_SharedTurns(0) end
		if round == 'F' then PSTF_StatusFxApply(tno, 128, 0, 0, 20) rolls0 = PSTF_Confusion(1) end
	end
	was = cur
	if inRound == -1 and r > r0 and (cur == morte or cur == tno) then inRound = r go(0) end
	if inRound == r then
		if step < 8 or cur ~= thug then rounds[round](n - at) end
		if inRound == r and cur ~= morte and cur ~= tno and n % 5 == 0 then PSTF_EndTurn() end
		return
	end
	if n % 5 == 0 then PSTF_EndTurn() end
end
