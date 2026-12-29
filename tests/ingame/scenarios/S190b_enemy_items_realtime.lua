-- scenario: save=000000126 env=PSTF_TBC_NOFIGHT=1 timeout=400
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S190b ([gameplay] enemy_items, real time). Alley thugs (level 2, HUMAN FIGHTER) and a ghoul are spawned near the party, with the
-- chances at 1000 % so that each level 1 to 2 person surely gets the Clot Charm:
--   1. the thug gets one Clot Charm and the mark PFSTOCK; the ghoul gets nothing and may not carry anything;
--   2. with "unused items you can take" at 0 the charm has the undroppable flag (8), with 100 it hasn't;
--   3. made an enemy and hurt, the first thug uses its charm: one use counted, its hit points go up, the charm is gone;
--   4. with everyone forgotten, as after a load, the first thug gets nothing again: its mark alone must stop a second roll;
--   5. the two others die unused: exactly one Clot Charm lies on the ground, the one of the thug at 100 %.
-- Part 5 is the one that shows whether the game honours the flag on an item given in play.
-- Toggle check: tools\with_ini.ps1 -Set 'gameplay.enemy_items=0' must fail it.
S.maxFrames = 3000
local on = PSTF_FoeItems(-1, 1000, 0)
local A, B, C, G = -1, -1, -1, -1  -- used up; lost with its owner; left for the party; the ghoul
local hurt, used0, before
local function stock(id) return PSTF_FoeStock(id) end
local function count(text) local n = 0 for r in string.gmatch(text, 'CLOTCHRM') do n = n + 1 end return n end
local function flags(text) return tonumber(string.match(text, 'CLOTCHRM:%d+:%d+:(%d+)') or '-1') end
local function spawn(cre, dx, dy, cb)
	local x, y = S.pos(S.tno())
	S.spawnAt(cre, x + dx, y + dy, nil, '', cb)
end
S.steps[4] = function()
	before = count(PSTF_GroundItems())
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
	spawn('ATHUG', 90, 40, function(id) A = id end)
end
S.steps[30] = function() spawn('ATHUG', -90, 40, function(id) B = id end) end
S.steps[60] = function() spawn('GHOUL2', 0, 110, function(id) G = id end) end
S.steps[200] = function()
	for name, id in pairs({A = A, B = B}) do
		local stage, mark, may, held = stock(id)
		S.note(string.format('thug %s %s: stage %d, mark %d, may carry %d, holds [%s]', name, S.hx(id), stage, mark, may, held))
		if may ~= 1 then S.issue('a thug may not carry items') end
		if stage ~= 3 or mark ~= 1 then S.issue('thug ' .. name .. ' is not stocked and marked') end
		if count(held) ~= 1 then S.issue('thug ' .. name .. ' does not hold one Clot Charm') end
		if math.floor(flags(held) / 8) % 2 ~= 1 then S.issue('its charm lacks the undroppable flag at 0 %') end
	end
	local stage, _, may, held = stock(G)
	if may ~= 0 or held ~= '' or stage ~= 0 then S.issue(string.format('the ghoul: stage %d, may carry %d, holds [%s]', stage, may, held)) end
	PSTF_FoeItems(-1, 1000, 100)
	spawn('ATHUG', 90, -60, function(id) C = id end)
end
S.steps[330] = function()
	local _, _, _, held = stock(C)
	if count(held) ~= 1 or math.floor(flags(held) / 8) % 2 ~= 0 then S.issue('at 100 % thug C holds [' .. held .. '] with the flag on it') end
	used0 = select(7, PSTF_FoeItems())
	PSTF_SetHp(A, 5, 40)
	PSTF_MakeEnemy(A)
	hurt = S.frame
end
S.tick = function(frame)
	if on ~= 1 then return S.fail('gameplay.enemy_items is off') end
	if not hurt or S.killed then
		if S.killed and frame == S.killed + 60 then
			local n = count(PSTF_GroundItems()) - before
			if not S.dead(A) then
				local stage, mark, _, held = stock(A)
				S.note(string.format('thug A met again: stage %d, mark %d, holds [%s]', stage, mark, held))
				if stage ~= 3 or mark ~= 1 or count(held) ~= 0 then S.issue('thug A rolled a second time') end
			end
			S.note('the fallen left: ' .. PSTF_GroundItems())
			if n ~= 1 then S.issue(string.format('%d Clot Charms on the ground, 1 wanted (0 %% must keep it, 100 %% must leave it)', n)) end
			PSTF_FoeItems(-1, 100, 25)
			return S.finish('real-time enemy items')
		end
		return
	end
	local _, _, hp = PSTF_SpritePos(A, 1)
	local used = select(7, PSTF_FoeItems())
	if used > used0 then
		S.note(string.format('thug A used its charm %d ticks after it was hurt, hp now %s', frame - hurt, tostring(hp)))
		if (hp or 0) <= 5 then S.issue('its hit points did not go up') end
		local _, _, _, held = stock(A)
		if count(held) ~= 0 then S.issue('it still holds the charm') end
		PSTF_FoeItems(1)
		PSTF_EvalAs(B, 'Kill(Myself)', 1)
		PSTF_EvalAs(C, 'Kill(Myself)', 1)
		S.killed = frame
	elseif frame > hurt + 600 or S.dead(A) then
		S.issue('thug A did not use its charm')
		PSTF_EvalAs(B, 'Kill(Myself)', 1)
		PSTF_EvalAs(C, 'Kill(Myself)', 1)
		S.killed = frame
	end
end
