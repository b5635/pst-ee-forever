-- SPDX-License-Identifier: GPL-2.0-or-later
-- [tbc] turn_lock with a spell the player goes on aiming: Force Missiles, Ice Knife or Elemental Strike,
-- from the hotbar of the first party member who has one memorised. The first target is a click, then the
-- target cursor stays up for each missile. While one flies End Turn is refused, but the click on the next target goes through; an
-- End Turn once none is flying drops the rest.
--   tools\itest.ps1 -Save 000000990 -Lua tests\ingame\tbc_multi_lock.lua -Env @{PSTF_TEST_TICK='1'} -Until 'tbc_multi_lock: ok|TEST FAIL'
local foe = 0x180018
local n, caster, step, at, left0, clicks, refused, who, seen, casts0 = 0, -1, 'wait', 0, 0, 0, 0, -1, 0, 0
local function fail(m) PSTF_Note('TEST FAIL: tbc_multi_lock: ' .. m) pstfTestTick = nil end
local function go(s) step, at = s, n PSTF_Note('tbc_multi_lock: ' .. s) end
local function forceMissiles()
	for i, b in ipairs(pstfBar) do
		if type(b.tip) == 'string' and (b.tip:find('Force Missiles') or b.tip:find('Ice Knife') or b.tip:find('Elemental Strike')) then return i end
	end
end
local function clickFoe()
	local x, y = PSTF_ObjectPoint(foe)
	if not x or x == -1 then x, y = PSTF_SpritePos(foe, 1) end
	PSTF_Input(string.format('world %d %d; wait 200; click 1', math.floor(x), math.floor(y)))
end
function pstfTestTick()
	n = n + 1
	if n == 2 then
		local x, y = PSTF_SpritePos(PSTF_PartyId(0), 1)
		PSTF_EvalAs(foe, string.format('JumpToPoint([%d.%d])', math.floor(x + 150), math.floor(y)), 1)
	elseif n == 4 then
		for l = 0, 7 do PSTF_EvalAs(foe, 'ChangeAIScript("",' .. l .. ')', 0) end
	elseif n == 12 then
		PSTF_MakeEnemy(foe)
		PSTF_SetHp(foe, 2000, 2000)
	end
	if n < 14 then return end
	if n > 3000 then return fail('took too long in ' .. step) end
	local cur, _, party = PSTF_TbcCurrent()
	if cur == -1 then
		if n > 400 then fail('no fight') end
		return
	end
	if step == 'over' then
		if cur ~= caster then
			PSTF_Note(string.format('tbc_multi_lock: %d missiles aimed by a click, %d End Turns refused', clicks, refused))
			PSTF_Note('tbc_multi_lock: ok')
			pstfTestTick = nil
		elseif n - at > 200 then fail('the turn did not end') end
		return
	end
	if caster == -1 then  -- whose turn it is: does it have one
		if not party then who = -1 return end
		if cur ~= who then who, at = cur, n return end
		if n - at < 50 then return end
		if not forceMissiles() then
			seen = seen + 1
			if seen > 8 then return fail('nobody has a multi-missile spell on the hotbar') end
			who = -1
			PSTF_EndTurn()
			return
		end
		caster, casts0 = cur, PSTF_Casts(cur)
		go('bar')
	end
	if cur ~= caster then
		if step ~= 'wait' then return fail('the turn ended in ' .. step) end
		if party and n % 5 == 0 then PSTF_EndTurn() end
		return
	end
	local _, _, orders, canEnd, _, hold = PSTF_TurnLock(-1, 1)
	local left = PSTF_MultiLeft(caster) or 0
	local t = n - at
	if step == 'bar' and t == 5 then
		local i = forceMissiles()
		if not i then return fail('no Force Missiles on the hotbar') end
		PSTF_Note('tbc_multi_lock: slot ' .. i .. ' ' .. pstfBar[i].tip .. ', usable ' .. tostring(pstfBarUsable(i)))
		pstfBarClick(i)
	elseif step == 'bar' and t == 20 then
		if PSTF_Cursor() ~= 20 then return fail('the hotbar click readied no spell (cursor ' .. PSTF_Cursor() .. ')') end
		clickFoe()
		go('first')
	elseif step == 'first' then
		if canEnd == 0 and t % 5 == 0 then
			if PSTF_PlayerEndTurn() then return fail('End Turn taken during the cast') end
			refused = refused + 1
		end
		if PSTF_Casts(caster) > casts0 and left > 0 and PSTF_Cursor() == 20 then left0 = left clicks = 0 go('aim') return end
		if t > 300 then return fail('no missile to aim (left ' .. left .. ', cursor ' .. PSTF_Cursor() .. ')') end
	elseif step == 'aim' then
		if t % 5 == 0 and canEnd == 0 and left > 0 then
			if PSTF_PlayerEndTurn() then return fail('End Turn taken with a missile in the air') end
			refused = refused + 1
		end
		if left > 0 and PSTF_Cursor() ~= 20 then return fail('the target cursor went away with ' .. left .. ' left') end
		if t == 2 and orders ~= 1 then return fail('the next missile cannot be aimed (hold ' .. hold .. ')') end
		if t == 4 then clickFoe() end
		if left < left0 then clicks = left0 - left return go('drop') end
		if t > 120 then return fail('a click on the foe aimed no missile (left ' .. left .. ')') end
	elseif step == 'drop' then
		if canEnd == 1 then
			if not PSTF_PlayerEndTurn() then return fail('End Turn refused with none flying') end
			return go('over')
		end
		if t > 300 then return fail('End Turn never came back (hold ' .. hold .. ')') end
	end
end
