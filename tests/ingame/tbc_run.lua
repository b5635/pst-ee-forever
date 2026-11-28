-- SPDX-License-Identifier: GPL-2.0-or-later
-- G12 / S123 (docs/TBC_COVERAGE_PLAN.md): run actions spend movement, not the action; timed cosmetic actions cost
-- nothing. Hive save 000000126, party AI off (the test ends the other party turns):
--   - the protagonist (a party turn) runs ~10 ft with RunToPoint: action still free, feet spent = feet run (+-2.5);
--     then Recoil(): still free;
--   - thug 0x180018 (AI) in its own turns: RunToPoint up to the protagonist; Recoil(); PlaySequenceTimed(0,1);
--     RunToObject(Player1) -- each followed by Attack(Player1): the Attack takes the action (PSTF_TbcCurrent 7th);
--     RunningAttack(Player1) from ~19 ft: RunningAttack (400) takes the action and the run spends feet.
-- A turn the engine took for something else (knocked down, morale Panic 24) is tried again.
--   tools\launch.ps1 -Save 000000126 -Lua tests\ingame\tbc_run.lua -Env @{PSTF_TEST_TICK='1'} -Until 'tbc_run: ok|TEST FAIL' -Close -Timeout 900
local H = 0x180018
local tno = PSTF_PartyId(0)
local steps = {  -- lead action (nil = none), then action; want = the action id that must take the turn's action
	{name = 'RunToPoint', jump = 300, lead = 'RunToPoint([%P])', act = 'Attack(Player1)', want = 3, ran = true},
	{name = 'Recoil', jump = 30, lead = 'Recoil()', act = 'Attack(Player1)', want = 3, bad = 39},
	{name = 'PlaySequenceTimed', jump = 30, lead = 'PlaySequenceTimed(0,1)', act = 'Attack(Player1)', want = 3, bad = 436},
	{name = 'RunToObject', jump = 300, lead = 'RunToObject(Player1)', act = 'Attack(Player1)', want = 3, ran = true},
	{name = 'RunningAttack', jump = 300, act = 'RunningAttack(Player1)', want = 400, ran = true},
}
local frames, cur, k, took, maxFt, minFt, retries = 0, -1, 0, 0, 0, 99, 0
local party = {phase = 0, ft0 = 0, x0 = 0, y0 = 0, at = 0, done = false}
local function note(t) PSTF_Note('tbc_run: ' .. t) end
local function fail(t) PSTF_Note('TEST FAIL: tbc_run: ' .. t) pstfTestTick = nil end
local function feet(x1, y1, x2, y2) local fx, fy = (x2 - x1) / 16, (y2 - y1) / 12 return math.sqrt(fx * fx + fy * fy) end

local function partyTurn(id)
	local _, _, _, used, _, ft, act = PSTF_TbcCurrent()
	if id ~= tno or party.done then
		if frames - party.at == 5 then PSTF_EndTurn() end
		return
	end
	if party.phase == 0 then
		local x, y = PSTF_SpritePos(tno, 1)
		party.x0, party.y0, party.ft0 = x, y, ft
		PSTF_EvalAs(tno, 'RunToPoint([' .. math.floor(x - 160) .. '.' .. math.floor(y) .. '])', 1)
		party.phase, party.t = 1, frames
	elseif party.phase == 1 then
		local _, busy, path = PSTF_Action(tno, 1)
		if frames - party.t > 8 and (path == 0 or path == false) then
			local x, y = PSTF_SpritePos(tno, 1)
			local ran, spent = feet(party.x0, party.y0, x, y), party.ft0 - ft
			note(string.format('party RunToPoint: ran %.1f ft, spent %.1f ft, action used %s (action %d)', ran, spent, tostring(used), act))
			if used then return fail('the protagonist\'s RunToPoint took the action (' .. act .. ')') end
			if ran < 5 then return fail(string.format('the protagonist ran only %.1f ft', ran)) end
			if math.abs(spent - ran) > 2.5 then return fail(string.format('run spent %.1f ft for %.1f ft run', spent, ran)) end
			PSTF_EvalAs(tno, 'Recoil()')
			party.phase, party.t = 2, frames
		elseif frames - party.t > 200 then return fail('the protagonist\'s run never ended') end
	elseif party.phase == 2 and frames - party.t > 30 then
		note('party Recoil: action used ' .. tostring(used) .. ' (action ' .. act .. ')')
		if used then return fail('Recoil took the protagonist\'s action (' .. act .. ')') end
		party.done = true
		PSTF_EndTurn()
	end
end

function pstfTestTick()
	frames = frames + 1
	if frames == 5 then PSTF_MakeEnemy(H) end
	local _, _, h = PSTF_SpritePos(H, 1)
	if h and h > 0 and h < 60 then PSTF_SetHp(H, 200, 200) end
	local _, _, th = PSTF_SpritePos(tno, 1)
	if th and th > 0 and th < 40 then PSTF_SetHp(tno, 80) end
	local id, _, isParty = PSTF_TbcCurrent()
	if id == H and k > 0 then
		local _, _, _, used, _, ft, act = PSTF_TbcCurrent()
		if used and took == 0 then took = act end
		if ft < minFt then minFt = ft end
	end
	if id ~= cur then
		if cur == H and k > 0 then
			local s = steps[k]
			local spent = maxFt - minFt
			note(string.format('%s: action taken by %d, %.1f ft spent', s.name, took, spent))
			if s.bad and took == s.bad then return fail(s.name .. ' took the turn\'s action')
			elseif s.bad and took == 0 then
				return fail(s.name .. ': the turn ended with its action unused (the Attack behind it waits a turn: idle rule)')
			elseif took ~= s.want and retries < 25 then
				retries = retries + 1
				note(s.name .. ': its turn went to action ' .. took .. ' (knocked down / panic), again next turn')
				k = k - 1
			elseif took ~= s.want then return fail(s.name .. ': action ' .. took .. ' took the turn, wanted ' .. s.want)
			elseif s.ran and spent < 3 then return fail(s.name .. ': the run spent ' .. spent .. ' ft')
			elseif k == #steps then
				if not party.done then return fail('the protagonist\'s party turn never ran') end
				note('ok') pstfTestTick = nil return
			end
		end
		cur, party.at = id, frames
		if id == H and k < #steps then
			k, took, minFt = k + 1, 0, 99
			local s = steps[k]
			local x, y = PSTF_SpritePos(tno, 1)
			PSTF_EvalAs(H, 'JumpToPoint([' .. math.floor(x + s.jump) .. '.' .. math.floor(y + 10) .. '])', 1)
			if s.lead then PSTF_EvalAs(H, (s.lead:gsub('%%P', math.floor(x + 40) .. '.' .. math.floor(y + 10)))) end
			PSTF_EvalAs(H, s.act)
			local _, _, _, _, _, ft = PSTF_TbcCurrent()
			maxFt = ft
			note('step ' .. k .. ' ' .. s.name .. ' queued -> [' .. tostring(PSTF_Queue(H, 1)) .. ']')
		end
	end
	if id ~= -1 and isParty then
		local ok, err = pcall(partyTurn, id)
		if not ok then return fail('party: ' .. tostring(err)) end
	end
	if frames > 30000 then return fail('timeout at step ' .. k) end
end
