-- scenario: save=000000126 timeout=900
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S192 ([gameplay] weapon_actions): the Nameless One gets one weapon of each kind on his turns, readies each of its two actions and
-- attacks a thug with plenty of hit points; two more are put beside it for Cleave. He hits on anything but a 1 and the thug fails
-- every save vs death, so each action must show what it does; one that misses is tried again. Checks: it is offered for that weapon,
-- the first attack is it, one of its 2 uses goes, Cleave rolls against the thugs beside the target and halves the damage, Mighty Strike
-- changes it, Concussive Blow costs the thug 2 THAC0 and Sunder Armor 1 AC for exactly 2 of its own turns, each with its icon on the thug,
-- and Lacerate takes hit points at 2 of its turn starts. Not covered: Ignus, Morte and Nordom (S192b, S192d), how it looks and sounds.
-- Toggle check: tools\with_ini.ps1 -Set 'gameplay.weapon_actions=0' must fail it.
--   tools\scenario.ps1 -Id S192
local H = 0x180018
local PLAN = {{'AX', 'cleave'}, {'AX', 'lacerate'}, {'HAMMER', 'mighty'}, {'HAMMER', 'concussive'}, {'CLUB', 'sunder'}, {'DAG1', 'precise'},
	{'DAG1', 'lacerate'}, {'KNUCKLES', 'flurry'}, {'KNUCKLES', 'concussive'}}
S.maxFrames = 20000
S.turnCap = 1200
S.roundCap = 200
local at, pend, last, tstart, tries, mates, base = 1, nil, -2, 0, 0, {}, nil
local pen = {concussive = {}, sunder = {}}  -- the penalties: n = own turns of the thug that began with it, open = counting
local function stats(id)
	local on, what, armed, n, bleeds = PSTF_WeaponActs(id)
	local t = {}
	for v in string.gmatch(n, '(%d+)') do t[#t + 1] = tonumber(v) end
	return {on = on, what = what, armed = armed, swings = t[2], hits = t[3], others = t[4], otherHits = t[5], blows = t[6], effects = t[7], saved = t[8],
		bleeds = t[9], ai = t[10], bleeding = bleeds}
end
local function left(what, act) return tonumber(string.match(what, act .. '=(%d)') or -1) end
local function strong() for i = 0, 7 do local q = PSTF_PartyId(i) if q and q ~= -1 then PSTF_SetHp(q, 400, 400) end end end
local function beside()  -- the target and one more next to him, the third behind the target, out of his reach
	S.near(H, 32, 4)
	for k, id in ipairs(mates) do
		if id ~= -1 and not S.dead(id) then PSTF_SetHp(id, 500, 500) S.near(id, k == 1 and 14 or 95, k == 1 and -33 or 30) end
	end
end
for k, d in ipairs({{120, 60}, {60, 90}}) do
	S.steps[4 + 10 * (k - 1)] = function() strong() mates[k] = S.ids() S.spawn('ATHUG', d[1], d[2]) end
	S.steps[10 + 10 * (k - 1)] = function() mates[k] = S.newIn(mates[k]) if mates[k] ~= -1 then PSTF_SetHp(mates[k], 500, 500) else S.issue('a thug did not appear') end end
end
S.steps[24] = function()
	PSTF_SharedTurns(0) PSTF_Swarm(0)  -- PSTF_TbcCurrent is then whose turn it is
	PSTF_EvalAs(S.tno(), 'ChangeStat(Myself,THAC0,-20,SET)', 1)
	PSTF_EvalAs(H, 'ChangeStat(Myself,SAVEVSDEATH,40,SET)', 1)
end
S.steps[30] = function()
	if stats(S.tno()).on ~= 1 then return S.fail('gameplay.weapon_actions is off') end
	PSTF_WeaponActs(S.tno(), 1)
	S.near(H, 90, 40)
	PSTF_SetHp(H, 3000, 3000)
	PSTF_MakeEnemy(H)
	for _, id in ipairs(mates) do if id ~= -1 then PSTF_MakeEnemy(id) end end  -- not before both are there: a fight holds whoever creates them
end
S.steps[36] = function() base = {PSTF_Stats(H)} S.note(string.format('the thug: thac0 %d ac %d', base[1], base[2])) end
local function check(p)
	local s, act = stats(p.id), p.w[2]
	S.note(string.format('%s %s: %s; swings %d hits %d others %d/%d blows %d effects %d saved %d wounds %d', p.w[1], act, s.what, s.swings, s.hits,
		s.otherHits, s.others, s.blows, s.effects, s.saved, s.bleeds))
	if not p.swung or not p.hit then
		tries = tries + 1
		if tries < 4 then return end  -- it did not reach the foe, or rolled a 1: once more
		S.issue(act .. (p.swung and ' never hit' or ' never swung'))
	else
		S.actHeard(act, p.snd, true)
		if left(s.what, act) ~= p.left - 1 then S.issue(act .. ' did not take exactly one use') end
		if act == 'cleave' then
			if s.others == p.s0.others then S.issue(p.near == '' and 'nobody stood beside the target of Cleave' or 'Cleave struck at nobody beside the target') end
		end
		if (act == 'cleave' or act == 'mighty') and s.blows == p.s0.blows then S.issue('the damage of ' .. act .. ' was not changed') end
	end
	tries, at = 0, at + 1
end
-- at each of the thug's turn starts: is the penalty there? It must be for 2 turns, no more.
local function penalties()
	local now = {PSTF_Stats(H)}
	for act, p in pairs(pen) do
		if p.open then
			local d = act == 'concussive' and now[1] - base[1] or now[2] - base[2]
			local want = act == 'concussive' and 2 or 1
			local icons = PSTF_Conditions(H)
			S.note(string.format('%s: %+d at the thug\'s turn %d after it, icons %s', act, d, p.n + 1, icons))
			if (d ~= 0) ~= (string.find(icons, '#' .. act, 1, true) ~= nil) then S.issue(act .. ': its icon and its effect do not agree') end
			if d == want then p.n = p.n + 1
			else
				if d ~= 0 then S.issue(string.format('%s changed the stat by %d, wanted %d', act, d, want)) end
				if p.n ~= 2 then S.issue(string.format('%s lasted %d of the thug\'s turns, wanted 2', act, p.n)) end
				p.open, p.done = nil, true
			end
		end
	end
end
S.tick = function(frame, cur)
	if frame < 40 then return end
	if pend and cur == pend.id and pend.s0 and not pend.swung then  -- the numbers right after his own swing, before anybody else's
		local s = stats(cur)
		if s.swings > pend.s0.swings then
			pend.swung, pend.hit = true, s.hits > pend.s0.hits
			if pend.hit and pen[pend.w[2]] then pend.look = frame + 6 end
		end
	end
	if pend and pend.look and frame >= pend.look then
		pend.look = nil
		local now, p = {PSTF_Stats(H)}, pen[pend.w[2]]
		S.note(string.format('%s landed: thac0 %+d ac %+d', pend.w[2], now[1] - base[1], now[2] - base[2]))
		if not p.open then p.open, p.n = true, 0 end
	end
	if cur ~= last then
		if pend and last == pend.id then check(pend) pend = nil end
		last, tstart = cur, frame
		if at > #PLAN and not pen.concussive.open and not pen.sunder.open and stats(H).bleeding == 0 then
			local s = stats(S.tno())
			if s.bleeds == 0 then S.issue('Lacerate left no wound') end
			for act, p in pairs(pen) do if not p.done then S.issue(act .. ' penalty was never seen') end end
			return S.finish(string.format('%d actions, %d hits, %d saved, %d wounds', s.swings, s.hits, s.saved, s.bleeds))
		end
		strong()
		PSTF_SetHp(H, 3000, 3000)
		if cur == S.tno() and PSTF_Stats(cur) > -10 then PSTF_EvalAs(cur, 'ChangeStat(Myself,THAC0,-20,SET)', 1) end  -- the engine can drop the first one
		if cur == S.tno() and at <= #PLAN then
			local w = PLAN[at]
			if tries > 0 then PSTF_WeaponActs(cur, 1) end
			PSTF_EvalAs(cur, string.format('GiveItemCreate("%s",Myself,0,0,0)', w[1]), 1)
			PSTF_EvalAs(cur, string.format('XEquipItem("%s",Myself,35,TRUE)', w[1]), 0)
			beside()
			pend = {id = cur, w = w, wait = 12}
		end
	end
	if cur == H and frame - tstart == 4 then penalties() end  -- the engine has worked its stats out again by then
	if pend and cur == pend.id and pend.wait then
		pend.wait = pend.wait - 1
		if pend.wait > 0 then return end
		pend.wait = nil
		pend.s0, pend.snd = stats(cur), S.sounds()
		pend.left = left(pend.s0.what, pend.w[2])
		pend.near = PSTF_ActTargets(cur, H, pend.w[2])
		if pend.w[2] == 'cleave' then
			local x, y = S.pos(cur)
			for id in string.gmatch(pend.near, '%x+') do
				local a, b = S.pos(tonumber(id, 16))
				if math.max(math.abs(a - x) / 16, math.abs(b - y) / 12) >= 4 then S.issue(string.format('Cleave would strike %d,%d px away', a - x, b - y)) end
			end
			S.note('Cleave would strike ' .. pend.near .. ' beside the target; the one out of reach is ' .. string.format('%X', mates[2]))
			if string.find(' ' .. pend.near .. ' ', ' ' .. string.format('%X', mates[2]) .. ' ', 1, true) then S.issue('Cleave would strike the one behind the target') end
		end
		if pend.left < 0 and (pend.late or 0) < 5 then pend.late, pend.wait = (pend.late or 0) + 1, 12 return end  -- not in his hand yet
		if pend.left < 0 then S.issue(pend.w[1] .. ' does not offer ' .. pend.w[2] .. ': ' .. pend.s0.what) at = at + 1 pend = nil return PSTF_EndTurn() end
		if not PSTF_Maneuver(pend.w[2]) then
			-- no orders during an attack of opportunity: ask again once it is over
			pend.asked = (pend.asked or 0) + 1
			if pend.asked < 20 then pend.wait = 10 return end
			S.issue(pend.w[2] .. ' was refused') at = at + 1 pend = nil return PSTF_EndTurn()
		end
		PSTF_EvalAs(cur, 'Attack(NearestEnemyOf(Myself))', 1)
	elseif S.isParty(cur) and not pend and frame - tstart == 3 then
		PSTF_EndTurn()
	elseif pend and cur == pend.id and frame - tstart > 500 then
		PSTF_EndTurn()
	end
end
