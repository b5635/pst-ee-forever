-- scenario: save=000000126 env=PSTF_TBC_NOFIGHT=1 timeout=400
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S190b ([gameplay] enemy_items, real time). Alley thugs (level 2, HUMAN FIGHTER) and a ghoul are spawned near the party, with the
-- chances at 1000 % so that each level 1 to 2 person surely gets the rolls of its level:
--   1. each thug gets its items (a healing one among them) and the mark PFSTOCK; the ghoul may not carry and is not stocked
--      (its own random treasure may still give it a table item: it is not ours);
--   2. with "unused items you can take" at 0 every item has the undroppable flag (8), with 100 none has it;
--   3. made an enemy and hurt, the first thug uses a healing item: one use counted, its hit points go up, that item is gone;
--   4. with everyone forgotten, as after a load, the first thug gets nothing again: its mark alone must stop a second roll;
--   5. the two others die unused: their items lie on the ground exactly as recover says (0 % keeps B's, 100 % leaves C's).
-- Part 5 is the one that shows whether the game honours the flag on an item given in play.
-- Toggle check: tools\with_ini.ps1 -Set 'gameplay.enemy_items=0' must fail it.
S.maxFrames = 3000
local on = PSTF_FoeItems(-1, 1000, 0)
local A, B, C, G = -1, -1, -1, -1  -- used up; lost with its owner; left for the party; the ghoul
local hurt, used0, heldA0, before_ground, killed, used_at = nil, nil, '', '', nil, nil
local heldB, heldC = '', ''
local healing = {CLOTCHRM = true, BLOOCHRM = true, HEARCHRM = true, BANDAGE = true, BLOODFLY = true, NEEDLE = true}

local function stock(id) return PSTF_FoeStock(id) end
local function entries(text)
	local t = {}
	for res, slot, uses, flags in string.gmatch(text or '', '([%w_]+):(%d+):(%d+):(%d+)') do
		t[#t + 1] = {res = res, slot = tonumber(slot), uses = tonumber(uses), flags = tonumber(flags)}
	end
	return t
end
local function heal_count(held)
	local n = 0
	for _, e in ipairs(entries(held)) do if healing[e.res] then n = n + 1 end end
	return n
end
local function has_flag(e, bit) return math.floor(e.flags / bit) % 2 == 1 end
local function count_res(text, res)
	local n = 0
	for r in string.gmatch(text or '', '%S+') do if r == res then n = n + 1 end end
	return n
end
local function spawn(cre, dx, dy, cb)
	local x, y = S.pos(S.tno())
	S.spawnAt(cre, x + dx, y + dy, nil, '', cb)
end
S.steps[4] = function()
	before_ground = PSTF_GroundItems()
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
		if heal_count(held) ~= 1 then S.issue('thug ' .. name .. ' does not hold a healing item') end
		for _, e in ipairs(entries(held))
			do if not has_flag(e, 8) then S.issue('thug ' .. name .. ' item ' .. e.res .. ' lacks the undroppable flag at 0 %') end end
	end
	local stage, _, may, held = stock(G)
	S.note(string.format('the ghoul: stage %d, may carry %d, holds [%s] (its own treasure is not ours)', stage, may, held))
	if may ~= 0 or stage ~= 0 then S.issue(string.format('the ghoul: stage %d, may carry %d, holds [%s]', stage, may, held)) end
	PSTF_FoeItems(-1, 1000, 100)
	spawn('ATHUG', 90, -60, function(id) C = id end)
end
S.steps[330] = function()
	local _, _, _, held = stock(C)
	S.note(string.format('thug C %s holds [%s]', S.hx(C), held))
	if #entries(held) == 0 then S.issue('thug C holds nothing') end
	for _, e in ipairs(entries(held))
		do if has_flag(e, 8) then S.issue('at 100 % thug C item ' .. e.res .. ' has the undroppable flag') end end
	local _, _, _, heldA = stock(A)
	heldA0 = heldA
	used0 = select(7, PSTF_FoeItems())
	PSTF_SetHp(A, 5, 40)
	PSTF_MakeEnemy(A)
	hurt = S.frame
end
S.tick = function(frame)
	if on ~= 1 then return S.fail('gameplay.enemy_items is off') end
	if not hurt or killed then
		if killed and frame >= killed + 60 then
			local ground = PSTF_GroundItems()
			local want = {}
			for _, e in ipairs(entries(heldC)) do want[e.res] = (want[e.res] or 0) + 1 end
			for _, e in ipairs(entries(heldB)) do want[e.res] = want[e.res] or 0 end
			for res, n in pairs(want) do
				local before_n = count_res(before_ground, res)
				local got = count_res(ground, res) - before_n
				if got ~= n then
					S.issue(string.format('%d %s on the ground after the two fell, %d wanted (0 %% keeps B\'s, 100 %% leaves C\'s)',
						got, res, n))
				end
			end
			S.note('the fallen left: ' .. ground)
			if not S.dead(B) or not S.dead(C) then S.issue('B or C is still alive') end
			PSTF_FoeItems(-1, 100, 25)
			return S.finish('real-time enemy items')
		end
		return
	end
	local used = select(7, PSTF_FoeItems())
	if not used_at then
		if used > used0 then
			local _, _, _, heldA = stock(A)
			S.note(string.format('thug A used a healing item %d ticks after it was hurt, holds [%s]', frame - hurt, heldA))
			if heal_count(heldA) ~= heal_count(heldA0) - 1 then S.issue('its healing item was not used up') end
			local _, _, may = stock(A)
			if may ~= 1 then S.issue('thug A may carry nothing after its use') end
			used_at = frame
		elseif frame > hurt + 600 or S.dead(A) then
			S.issue('thug A did not use a healing item')
			PSTF_EvalAs(B, 'Kill(Myself)', 1)
			PSTF_EvalAs(C, 'Kill(Myself)', 1)
			killed, used_at = frame, frame
		end
		return
	end
	if frame < used_at + 12 then return end
	local _, _, hp = PSTF_SpritePos(A, 1)
	S.note(string.format('thug A used a healing item %d ticks after it was hurt, hp now %s', frame - hurt, tostring(hp)))
	if (hp or 0) <= 5 then S.issue('its hit points did not go up') end
	heldB = select(4, stock(B))
	heldC = select(4, stock(C))
	before_ground = PSTF_GroundItems()
	killed = frame
	PSTF_EvalAs(B, 'Kill(Myself)', 1)
	PSTF_EvalAs(C, 'Kill(Myself)', 1)
end
