-- scenario: save=000000126 timeout=900
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S192 ([gameplay] weapon_actions): the Nameless One gets one weapon of each kind on his turns, readies each of its two actions and
-- attacks a thug with plenty of hit points, two more stand beside it. Checks for every action: it is offered for that weapon, the
-- first attack is it (swings), one of its 2 uses goes, Cleave rolls against the thugs beside the target, and by the end wounds,
-- lasting effects and changed damage were seen. After the fight his uses are in the savegame's variable. Notes give the counters
-- after each turn. NOT RUN YET (written without the game). Not covered: Ignus, Morte and Nordom (S192b), how it looks and sounds.
-- Toggle check: tools\with_ini.ps1 -Set 'gameplay.weapon_actions=0' must fail it.
--   tools\scenario.ps1 -Id S192
local H = 0x180018
local PLAN = {{'AX', 'cleave'}, {'AX', 'lacerate'}, {'HAMMER', 'mighty'}, {'HAMMER', 'concussive'}, {'CLUB', 'sunder'}, {'DAG1', 'precise'},
	{'DAG1', 'lacerate'}, {'KNUCKLES', 'flurry'}, {'KNUCKLES', 'concussive'}}
S.maxFrames = 20000
S.turnCap = 1200
S.roundCap = 200
local at, pend, last, tstart, tries = 1, nil, -2, 0, 0
local function stats(id)
	local on, what, armed, n, bleeds = PSTF_WeaponActs(id)
	local t = {}
	for v in string.gmatch(n, '(%d+)') do t[#t + 1] = tonumber(v) end
	return {on = on, what = what, armed = armed, swings = t[2], hits = t[3], others = t[4], otherHits = t[5], blows = t[6], effects = t[7], saved = t[8],
		bleeds = t[9], ai = t[10], bleeding = bleeds}
end
local function left(what, act) return tonumber(string.match(what, act .. '=(%d)') or -1) end
local function strong() for i = 0, 7 do local q = PSTF_PartyId(i) if q and q ~= -1 then PSTF_SetHp(q, 400, 400) end end end
S.steps[4] = function() strong() S.spawn('ATHUG', 120, 60) end
S.steps[14] = function() S.spawn('ATHUG', 60, 70) end
S.steps[30] = function()
	if stats(S.tno()).on ~= 1 then return S.fail('gameplay.weapon_actions is off') end
	PSTF_WeaponActs(S.tno(), 1)
	S.near(H, 90, 40)
	PSTF_SetHp(H, 3000, 3000)
	PSTF_MakeEnemy(H)
end
local function check(p)
	local s = stats(p.id)
	S.note(string.format('%s %s: %s; swings %d hits %d others %d/%d blows %d effects %d saved %d wounds %d', p.w[1], p.w[2], s.what, s.swings, s.hits,
		s.otherHits, s.others, s.blows, s.effects, s.saved, s.bleeds))
	if s.swings == p.s0.swings then
		tries = tries + 1
		if tries < 3 then return end  -- it may not have reached the foe: once more
		S.issue(p.w[2] .. ' never swung')
	else
		if left(s.what, p.w[2]) ~= p.left - 1 then S.issue(p.w[2] .. ' did not take exactly one use') end
		if p.w[2] == 'cleave' and p.near ~= '' and s.others == p.s0.others then S.issue('Cleave struck at nobody beside the target') end
	end
	tries, at = 0, at + 1
end
S.tick = function(frame, cur)
	if frame < 40 then return end
	if cur ~= last then
		if pend and last == pend.id then check(pend) pend = nil end
		last, tstart = cur, frame
		if at > #PLAN then
			local s = stats(S.tno())
			if s.hits == 0 then S.issue('not one action hit') end
			if s.blows == 0 then S.issue('no damage was changed (Cleave, Mighty Strike)') end
			if s.effects == 0 then S.issue('no lasting effect was tried') end
			return S.finish(string.format('%d actions, %d hits, %d saved, %d wounds', s.swings, s.hits, s.saved, s.bleeds))
		end
		strong()
		PSTF_SetHp(H, 3000, 3000)
		if cur == S.tno() then
			local w = PLAN[at]
			PSTF_EvalAs(cur, string.format('GiveItemCreate("%s",Myself,0,0,0)', w[1]), 1)
			PSTF_EvalAs(cur, string.format('XEquipItem("%s",Myself,35,TRUE)', w[1]), 0)
			pend = {id = cur, w = w, wait = 12}
		end
	end
	if pend and cur == pend.id and pend.wait then
		pend.wait = pend.wait - 1
		if pend.wait > 0 then return end
		pend.wait = nil
		pend.s0 = stats(cur)
		pend.left = left(pend.s0.what, pend.w[2])
		pend.near = PSTF_ActTargets(cur, H, pend.w[2])
		if pend.left < 0 then S.issue(pend.w[1] .. ' does not offer ' .. pend.w[2] .. ': ' .. pend.s0.what) at = at + 1 pend = nil return PSTF_EndTurn() end
		if not PSTF_Maneuver(pend.w[2]) then S.issue(pend.w[2] .. ' was refused') at = at + 1 pend = nil return PSTF_EndTurn() end
		PSTF_EvalAs(cur, 'Attack(NearestEnemyOf(Myself))', 1)
	elseif S.isParty(cur) and not pend and frame - tstart == 3 then
		PSTF_EndTurn()
	elseif pend and cur == pend.id and frame - tstart > 500 then
		PSTF_EndTurn()
	end
end
