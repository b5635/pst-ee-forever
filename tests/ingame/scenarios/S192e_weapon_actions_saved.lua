-- scenario: save=000000126 timeout=600
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S192e ([gameplay] weapon_actions): a hit whose save holds. The Nameless One, with an axe, arms Lacerate on a thug that
-- saves vs death every time and hits it. The hit must land, the save must succeed, the wound and its icon must not open,
-- and the hit effect must be the half-size one (the PSTF_WeaponActs half counter goes up). Run: tools\scenario.ps1 -Id S192e
local H = 0x180018
local PLAN = {{'AX', 'lacerate'}}
S.maxFrames = 12000
S.turnCap = 1200
S.roundCap = 150
local at, pend, last, tstart, tries = 1, nil, -2, 0, 0
local function stats(id)
	local on, what, armed, n, bleeds = PSTF_WeaponActs(id)
	local t = {}
	for v in string.gmatch(n, '(%d+)') do t[#t + 1] = tonumber(v) end
	return {on = on, what = what, armed = armed, swings = t[2], hits = t[3], others = t[4], otherHits = t[5], blows = t[6], effects = t[7],
		saved = t[8], bleeds = t[9], ai = t[10], rests = t[11], half = t[12], bleeding = bleeds}
end
local function left(what, act) return tonumber(string.match(what, act .. '=(%d)') or -1) end
local function strong() for i = 0, 7 do local q = PSTF_PartyId(i) if q and q ~= -1 then PSTF_SetHp(q, 400, 400) end end end
S.steps[24] = function()
	PSTF_SharedTurns(0) PSTF_Swarm(0)
	PSTF_EvalAs(S.tno(), 'ChangeStat(Myself,THAC0,-20,SET)', 1)
	PSTF_EvalAs(H, 'ChangeStat(Myself,SAVEVSDEATH,1,SET)', 1)
end
S.steps[30] = function()
	if stats(S.tno()).on ~= 1 then return S.fail('gameplay.weapon_actions is off') end
	PSTF_WeaponActs(S.tno(), 1)
	S.near(H, 90, 40)
	PSTF_SetHp(H, 3000, 3000)
	PSTF_MakeEnemy(H)
end
local function check(p)
	local s, act = stats(p.id), p.w[2]
	S.note(string.format('%s: %s; swings %d hits %d saved %d half %d wounds %d', act, s.what, s.swings, s.hits, s.saved, s.half, s.bleeds))
	if not p.swung or not p.hit then
		tries = tries + 1
		if tries < 5 then return end
		S.issue(act .. (p.swung and ' never hit' or ' never swung'))
	else
		if s.saved <= p.s0.saved then S.issue(act .. ': the save did not succeed') end
		if s.half <= p.s0.half then S.issue(act .. ': its hit effect was not the half-size one') end
		if s.bleeds ~= p.s0.bleeds or s.bleeding ~= 0 then S.issue(act .. ': the save succeeded but the wound still opened') end
		if string.find(PSTF_Conditions(H), '#lacerate', 1, true) then S.issue(act .. ': the save succeeded but the icon is on the thug') end
		S.note(string.format('%s: saved %d, half-size hit effects %d, wounds %d, conditions %s', act, s.saved, s.half, s.bleeds, PSTF_Conditions(H)))
		S.finish(string.format('saved %d, half hit effects %d, wounds %d', s.saved, s.half, s.bleeds))
	end
	tries, at = 0, at + 1
end
S.tick = function(frame, cur)
	if frame < 40 then return end
	if pend and cur == pend.id and pend.s0 and not pend.swung then
		local s = stats(cur)
		if s.swings > pend.s0.swings then pend.swung, pend.hit = true, s.hits > pend.s0.hits end
	end
	if cur ~= last then
		if pend and last == pend.id then check(pend) pend = nil end
		if S.finished then return end
		last, tstart = cur, frame
		if cur == S.tno() and at <= #PLAN then
			local w = PLAN[at]
			if tries > 0 then PSTF_WeaponActs(cur, 1) end
			PSTF_EvalAs(cur, string.format('GiveItemCreate("%s",Myself,0,0,0)', w[1]), 1)
			PSTF_EvalAs(cur, string.format('XEquipItem("%s",Myself,35,TRUE)', w[1]), 0)
			S.near(H, 90, 40)
			PSTF_SetHp(H, 3000, 3000)
			if PSTF_Stats(cur) > -10 then PSTF_EvalAs(cur, 'ChangeStat(Myself,THAC0,-20,SET)', 1) end
			pend = {id = cur, w = w, wait = 12}
		end
	end
	if pend and cur == pend.id and pend.wait then
		pend.wait = pend.wait - 1
		if pend.wait > 0 then return end
		pend.wait = nil
		pend.s0 = stats(cur)
		local leftn = left(pend.s0.what, pend.w[2])
		if leftn < 0 and (pend.late or 0) < 5 then pend.late, pend.wait = (pend.late or 0) + 1, 12 return end
		if leftn < 0 then return S.fail(pend.w[1] .. ' does not offer ' .. pend.w[2] .. ': ' .. pend.s0.what) end
		if not PSTF_Maneuver(pend.w[2]) then
			pend.asked = (pend.asked or 0) + 1
			if pend.asked < 20 then pend.wait = 10 return end
			return S.fail(pend.w[2] .. ' was refused')
		end
		PSTF_EvalAs(cur, 'Attack(NearestEnemyOf(Myself))', 1)
	elseif S.isParty(cur) and not pend and frame - tstart == 3 then
		PSTF_EndTurn()
	elseif pend and cur == pend.id and frame - tstart > 500 then
		PSTF_EndTurn()
	end
end
