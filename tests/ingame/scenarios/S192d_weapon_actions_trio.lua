-- scenario: save=000000200 timeout=600
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S192d ([gameplay] weapon_actions): Ignus, Morte and Nordom, each with both of their actions, against a thug with plenty of hit
-- points that fails every save. Checks: each offers what it should, the action hits and takes one use, the text over the thug says
-- Success (log), Flare costs it 1 THAC0 with an icon, Chomp changes the damage, Rend leaves a wound with an icon, Piercing Shot rolls
-- against the one in its way to the target.
-- Toggle check: tools\with_ini.ps1 -Set 'gameplay.weapon_actions=0' must fail it.
--   tools\scenario.ps1 -Id S192d
local WHO = {{'Ignus', 'ignus', {'flare', 'fireblast'}}, {'Morte', 'morte', {'chomp', 'rend'}}, {'Nordom', 'nordom', {'steady', 'piercing'}}}
S.maxFrames, S.turnCap, S.roundCap = 12000, 1200, 200
local H, back, pend, last, t0, base = -1, -1, nil, -2, 0, nil
local function stats(id)
	local on, what, _, n, bleeding = PSTF_WeaponActs(id)
	local t = {}
	for v in string.gmatch(n, '(%d+)') do t[#t + 1] = tonumber(v) end
	return {on = on, what = what, swings = t[2], hits = t[3], others = t[4], blows = t[6], bleeding = bleeding}
end
local function left(what, act) return tonumber(string.match(what, act .. '=(%d)') or -1) end
local function strong() for i = 0, 8 do local q = PSTF_PartyId(i) if q and q ~= -1 then PSTF_SetHp(q, 400, 400) end end end
-- Open ground away from the party: the attacker at AX, AY, the target 64 px beside it, the other well behind the target (for Piercing Shot
-- both in one line). Looked for once, before anybody stands there.
local AX, AY
local function arena()
	local x, y = S.pos(S.tno())
	for r = 200, 700, 50 do
		for k = 0, 15 do
			local ax, ay = math.floor(x + r * math.cos(k * math.pi / 8)), math.floor(y + 0.75 * r * math.sin(k * math.pi / 8))
			local free = true
			for d = -32, 224, 32 do
				for e = -24, 24, 24 do if free and PSTF_WalkCost(ax + d, ay + e) == 255 then free = false end end
			end
			if free then AX, AY = ax, ay return true end
		end
	end
end
S.steps[4] = function() strong() H = S.ids() S.spawn('ATHUG', 150, 60) end
S.steps[10] = function() H = S.newIn(H) back = S.ids() S.spawn('ATHUG', 260, 110) end
S.steps[16] = function()
	back = S.newIn(back)
	if H == -1 or back == -1 then return S.fail('no thugs') end
	PSTF_SharedTurns(0) PSTF_Swarm(0)
	for _, id in ipairs({H, back}) do
		PSTF_SetHp(id, 3000, 3000)
		PSTF_EvalAs(id, 'ChangeStat(Myself,SAVEVSSPELL,40,SET)', 1)
	end
	for _, w in ipairs(WHO) do
		w.id, w.at, w.tries = PSTF_FindActor(w[1]), 1, 0
		if not w.id or w.id == -1 then return S.fail('no ' .. w[1]) end
		PSTF_EvalAs(w.id, 'ChangeStat(Myself,THAC0,-20,SET)', 1)
		PSTF_WeaponActs(w.id, 1)
	end
end
S.steps[24] = function()
	if stats(H).on ~= 1 then return S.fail('gameplay.weapon_actions is off') end
	if not arena() then return S.fail('no open ground near') end
	PSTF_MakeEnemy(H) PSTF_MakeEnemy(back)
	base = {(PSTF_Stats(H)), (PSTF_Stats(back))}
end
local function jump(id, x, y) PSTF_EvalAs(id, string.format('JumpToPoint([%d.%d])', x, y), 1) end
local function put(id) jump(id, AX, AY) jump(H, AX + 64, AY) jump(back, AX + 160, AY) end
local function look(p)  -- on both: the near one may have stepped away
	p.icons = PSTF_Conditions(H) .. PSTF_Conditions(back)
	p.thac0 = math.max((PSTF_Stats(H)) - base[1], (PSTF_Stats(back)) - base[2])
end
local function check(p)
	local s, w = stats(p.w.id), p.w
	jump(w.id, w.x, w.y)  -- back to its place: the next one needs the ground
	local ok = s.hits > p.s0.hits
	S.note(string.format('%s %s: %s, %s; others %d blows %d wound %d icons %s', w[1], p.act, ok and 'hit' or s.swings > p.s0.swings and 'missed' or 'no swing',
		s.what, s.others - p.s0.others, s.blows - p.s0.blows, stats(H).bleeding, p.icons or ''))
	if not ok then
		w.tries = w.tries + 1
		if w.tries < 4 then return end
		S.issue(w[1] .. ' ' .. p.act .. ' never hit')
	else
		S.actHeard(p.act, p.snd, true)
		if left(s.what, p.act) ~= p.left - 1 then S.issue(p.act .. ' did not take exactly one use') end
		if p.act == 'flare' and (p.thac0 ~= 1 or not string.find(p.icons, '#flare', 1, true)) then S.issue('Flare: thac0 ' .. tostring(p.thac0) .. ', icons ' .. p.icons) end
		if p.act == 'rend' and not string.find(p.icons, '#rend', 1, true) then S.issue('Rend has no icon') end
		if (p.act == 'chomp' or p.act == 'piercing') and s.blows == p.s0.blows then S.issue('the damage of ' .. p.act .. ' was not changed') end
		if p.act == 'piercing' and not p.free and s.others == p.s0.others then S.issue('Piercing Shot rolled against nobody in its way') end
	end
	w.tries, w.at = 0, w.at + 1
end
S.tick = function(frame, cur)
	if frame < 40 then return end
	if pend and cur == pend.w.id and pend.s0 and not pend.icons and stats(cur).hits > pend.s0.hits then
		pend.n = (pend.n or 0) + 1
		if pend.n == 12 then look(pend) end
	end
	-- pictures of Nordom's shots: pst_forever/logs/shot_<action>_<ticks since it left>.bmp
	if pend and pend.w[1] == 'Nordom' and pend.s0 and cur == pend.w.id and (pend.shots or 0) < 9 and stats(cur).swings > pend.s0.swings then
		pend.shots = (pend.shots or 0) + 1
		PSTF_LightShot(string.format('pst_forever/logs/shot_%s_%d.bmp', pend.act, pend.shots))
	end
	if cur ~= last then
		if pend then if not pend.icons then look(pend) end check(pend) pend = nil end
		last, t0 = cur, frame
		strong() PSTF_SetHp(H, 3000, 3000) PSTF_SetHp(back, 3000, 3000)
		local open = false
		for _, w in ipairs(WHO) do
			open = open or w.at <= 2
			if cur == w.id and w.at <= 2 then
				if w.tries > 0 then PSTF_WeaponActs(cur, 1) end
				w.x, w.y = S.pos(cur)
				put(cur)
				if w[1] == 'Nordom' then PSTF_CenterAt(AX + 80, AY) end
				pend = {w = w, act = w[3][w.at], wait = 12}
			end
		end
		if not open then return S.finish('all six') end
	end
	if pend and pend.wait then
		pend.wait = pend.wait - 1
		if pend.wait > 0 then return end
		pend.wait, pend.s0, pend.snd = nil, stats(cur), S.sounds()
		pend.left = left(pend.s0.what, pend.act)
		if string.sub(pend.s0.what, 1, #pend.w[2]) ~= pend.w[2] or pend.left < 1 then S.issue(pend.w[1] .. ' does not offer ' .. pend.act .. ': ' .. pend.s0.what) pend.w.at = pend.w.at + 1 pend = nil return PSTF_EndTurn() end
		if pend.act == 'piercing' then
			local x, y = S.pos(cur) local hx, hy = S.pos(H) local bx, by = S.pos(back)
			S.note(string.format('Nordom %d,%d, near %d,%d, far %d,%d: in its way %s', x, y, hx, hy, bx, by, PSTF_ActTargets(cur, back, 'piercing')))
			pend.free = PSTF_ActTargets(cur, back, 'piercing') == ''  -- the far one came forward: nobody to pierce
		end
		if not PSTF_Maneuver(pend.act) then
			-- no orders during an attack of opportunity: ask again once it is over
			pend.asked = (pend.asked or 0) + 1
			if pend.asked < 20 then pend.wait = 10 return end
			S.issue(pend.act .. ' was refused') pend.w.at = pend.w.at + 1 pend = nil return PSTF_EndTurn()
		end
		-- the bolt goes through the near one to the far one
		PSTF_EvalAs(cur, pend.act == 'piercing' and 'Attack(FarthestEnemyOf(Myself))' or 'Attack(NearestEnemyOf(Myself))', 1)
	elseif S.isParty(cur) and not pend and frame - t0 == 3 then PSTF_EndTurn()
	elseif pend and frame - t0 > 400 then PSTF_EndTurn() end
end
