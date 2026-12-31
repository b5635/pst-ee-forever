-- SPDX-License-Identifier: GPL-2.0-or-later
-- A foe that has to run does it before its first steps, never at the end of a walk (asked for 2026-12-30). A rat starts each
-- turn 38 ft from the party: every other turn it goes for them at once (it must run, and at the start), in the turns between it
-- first walks 15 ft on an order of the test and attacks then (it must not run any more).
-- Fails on a run after more than 3 ft of walking; needs 3 runs at the start and 3 turns that walked first.
--   tools\itest.ps1 -Save 000000126 -Lua tests\ingame\tbc_run_first.lua -Env @{PSTF_TEST_TICK='1'} -Until 'tbc_run_first: ok|TEST FAIL' -Timeout 150
local n, x0, y0, was, at, turns = 0, 0, 0, -1, 0, 0
local first, late, walked, t = 0, 0, 0, nil
local mine = {}
local function note(m) PSTF_Note('tbc_run_first: ' .. m) end
local function jump(id, x, y) PSTF_EvalAs(id, string.format('JumpToPoint([%d.%d])', math.floor(x), math.floor(y)), 1) end
local function done(id)
	if not t then return jump(id, x0 + 600, y0) end
	turns = turns + 1
	note(string.format('%X %s: walked %.1f ft, ran %s', id, t.walk and 'walks first' or 'goes at once', t.ft,
		t.ran and string.format('after %.1f ft', t.ran) or 'not at all'))
	if t.ran and t.ran > 3 then late = late + 1 elseif t.ran then first = first + 1 end
	if t.walk and t.ft > 10 then walked = walked + 1 end
	t = nil
	jump(id, x0 + 600, y0)
end
function pstfTestTick()
	n = n + 1
	if n == 2 then
		PSTF_SharedTurns(0) PSTF_Swarm(0)
		x0, y0 = PSTF_SpritePos(PSTF_PartyId(0), 1)
		for i = 0, 5 do
			local p = PSTF_PartyId(i)
			if p and p ~= -1 then mine[p] = true if i > 0 then jump(p, x0 + 34 * (i % 3), y0 + 26 * math.floor(i / 3)) end end
		end
	elseif n == 8 then
		PSTF_EvalAs(PSTF_PartyId(0), string.format('CreateCreature("RAT",[%d.%d],0)', math.floor(x0 + 200), math.floor(y0)), 1)
	end
	if n < 12 then return end
	if n % 10 == 0 then for p in pairs(mine) do PSTF_SetHp(p, 400, 400) end end
	local cur = PSTF_TbcCurrent()
	if cur == -1 then if n > 600 then PSTF_Note('TEST FAIL: tbc_run_first: no fight') pstfTestTick = nil end return end
	if cur ~= was then
		if was ~= -1 and not mine[was] then done(was) end
		was, at = cur, n
	end
	if not mine[cur] and not t and n - at < 15 then  -- the jump ordered at its last turn's end comes with its first ticks
		local x, y = PSTF_SpritePos(cur, 1)
		PSTF_SetHp(cur, 400, 400)
		if x and x - x0 > 450 then
			t = {ft = 0, x = x, y = y, walk = turns % 2 == 1}
			PSTF_EvalAs(cur, t.walk and string.format('MoveToPoint([%d.%d])', math.floor(x - 240), math.floor(y)) or 'Attack(Player1)', 1)
		end
	end
	if mine[cur] then if n - at > 3 and n % 4 == 0 then PSTF_EndTurn() end
	elseif t then
		local x, y = PSTF_SpritePos(cur, 1)
		if x then t.ft = t.ft + math.sqrt(((x - t.x) / 16) ^ 2 + ((y - t.y) / 12) ^ 2) t.x, t.y = x, y end
		if t.walk and not t.sent and t.ft > 12 then t.sent = true PSTF_EvalAs(cur, 'Attack(Player1)', 1) end
		if not t.ran and PSTF_Stance(cur):sub(1, 1) == '1' then t.ran = t.ft end
	end
	if (first >= 3 and walked >= 3) or n > 4000 then
		pstfTestTick = nil
		note(string.format('%d turns, %d ran from the start, %d walked first, %d ran late; stats %s', turns, first, walked, late, PSTF_MoveStats()))
		if late > 0 then return PSTF_Note('TEST FAIL: tbc_run_first: a foe ran at the end of its walk') end
		if first < 3 or walked < 3 then return PSTF_Note('TEST FAIL: tbc_run_first: too few turns: nothing proved') end
		note('ok')
	end
end
