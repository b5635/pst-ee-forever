-- SPDX-License-Identifier: GPL-2.0-or-later
-- The odd-shaped area spells, strictly (spell_areas.lua allows 25-30 px and always aims east): Cone of Cold from eight sides, the
-- Globe and Pacify with the caster facing eight ways, Swarm Curse and Blacksphere at several caster levels, Elysium's Fires, and Ice Knife
-- thrown several times (a miss bursts elsewhere: noted, not a failure). The picture is taken on every tick, the engine's own search must
-- match one of the last few to 6 px. A prefix line picks spells: pstfOddOnly = 'SPWI502,SPWI207'.
--   tools\launch.ps1 -Save 000000990 -Lua tests\ingame\spell_areas_odd.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1';
--     PSTF_AREA_LOG='1'} -Until 'spell_areas_odd: ok|TEST FAIL' -Close -Timeout 500
local TOL = 6
local foes = {0x180018, 0x1C001C, 0x290029, 0x1B001B, 0x1D001D, 0x1F001F, 0x220022, 0x230023}
local cases = {}
-- Which of the engine's searches is the spell's: where in Torment.exe it is called from, and the same place in the Linux game.
if not string.match(PSTF_ScratchQuad(), 'base=14601AEC0') then
	pstfOddLinux = {['285CE1'] = '2E0CF5', ['2730C0'] = '3026A7', ['275ABC'] = '2F9E8B', ['27BA6E'] = '2FB8E3', ['27858C'] = '2F92A6',
		['27A2FD'] = '2F7224', ['260641'] = '2FB005'}
end
local function add(c) if not pstfOddOnly or pstfOddOnly:find(c.res, 1, true) then c.by = pstfOddLinux and pstfOddLinux[c.by] or c.by cases[#cases + 1] = c end end
for d = 0, 7 do add{res = 'SPWI502', id = 2502, dir = d, foe = true, by = '285CE1'} end
for d = 0, 7 do add{res = 'SPWI602', id = 2602, face = d * 2, by = '2730C0'} end
for d = 0, 7, 2 do add{res = 'SPWI108', id = 2108, face = d * 2, by = '275ABC'} end
for i = 1, 6 do add{res = 'SPWI207', id = 2207, dir = i, foe = true, by = '27BA6E', miss = true} end
-- the swarm stops on its last whole step: 2 to 28 px short of its target, by the length of the throw
for _, l in ipairs({3, 8, 13, 20}) do add{res = 'SPWI212', id = 2212, level = l, r = 36 * math.min(l, 13), dir = 0, foe = true, by = '27858C', lag = 60, tol = 30} end
for _, l in ipairs({8, 9, 10, 20}) do add{res = 'SPWI401', id = 2401, level = l, r = l > 9 and 480 or 360, dir = 0, foe = true, by = '27A2FD'} end
add{res = 'SPWI905', id = 2905, dir = 0, foe = true, by = '260641', many = 8, wait = 900}
local f, n, mages, c, bad, good, free = 0, 0, {}, nil, {}, 0, 0
local slot, seen = {}, {}  -- seen: Globes keep looking for minutes, a missed knife lies there for 8 s; those are not the next cast's
local wx, wy  -- where the target stands
local function note(m) PSTF_Note('spell_areas_odd: ' .. m) end
local function shape(s)
	local t = {}
	local p = s:match('poly([%d%s,%-]+)')
	if p then for v in p:gmatch('%-?%d+') do t[#t + 1] = tonumber(v) end return {t} end
	for x, y, r in s:gmatch('circle (%-?%d+),(%-?%d+) r (%d+)') do t[#t + 1] = {tonumber(x), tonumber(y), tonumber(r)} end
	return t
end
-- the farthest number apart between a shown shape and the engine's
local function off(a, b)
	if #a ~= #b then return 9999 end
	local m = 0
	for i = 1, #a do m = math.max(m, math.abs(a[i] - b[i])) end
	return m
end
local function levels(who, l)
	for _, st in ipairs({'LEVEL', 'LEVEL2', 'LEVEL3'}) do C:Eval('ChangeStat(Myself,' .. st .. ',' .. l .. ',SET)', slot[who]) end
end
local function nearest(who)
	local px, py = PSTF_SpritePos(who, 1)
	local _, _, takes = PSTF_SpellAreaAim(who, 'SPPR103', px, py, -1)
	local best, at
	for id in takes:gmatch('%x+') do
		local x, y = PSTF_SpritePos(tonumber(id, 16), 1)
		local d = (x - px) ^ 2 + ((y - py) * 4 / 3) ^ 2
		if not at or d < at then best, at = tonumber(id, 16), d end
	end
	PSTF_SpellAreaAim()
	return best
end
local function finish(why, ok)
	note(string.format('%s%s%s%s %s: %s', c.res, c.dir and ' direction ' .. c.dir or '', c.face and ' facing ' .. c.face or '',
		c.level and ' level ' .. c.level or '', ok and 'ok' or 'DIFFERS', why))
	if ok then good = good + 1 else bad[#bad + 1] = c.res end
	PSTF_SpellAreaAim()
	PSTF_Unapply(c.who, c.res)
	if c.target then PSTF_Unapply(c.target, c.res) end
	free, c = f + (c.res == 'SPWI905' and 200 or 25), nil
end

function pstfTestTick()
	f = f + 1
	if f == 3 then
		local i = 0
		for name in PSTF_PartyNames():gmatch('[^,]+') do
			if name == 'Nameless' or name:find('^Dak') then mages[#mages + 1] = PSTF_PartyId(i) slot[PSTF_PartyId(i)] = i end
			i = i + 1
		end
		for _, m in ipairs(mages) do levels(m, 20) end
		PSTF_MakeEnemy(foes[1])
		PSTF_EvalAs(foes[1], 'ChangeAIScript("",OVERRIDE)')
	end
	if f < 30 then return end
	if f % 5 == 0 then
		PSTF_SetHp(foes[1], 1000, 1000)
		for i = 0, 7 do local p = PSTF_PartyId(i) if p ~= -1 then PSTF_SetHp(p, 300, 300) end end
	end
	if not c then
		if f < free then return end
		n = n + 1
		c = cases[n]
		if not c then
			if #bad > 0 then PSTF_Note('TEST FAIL: spell_areas_odd: ' .. #bad .. ' of ' .. #cases .. ' differ: ' .. table.concat(bad, ', '))
			else note('ok, ' .. good .. ' casts') end
			pstfTestTick = nil
			return
		end
		c.who, c.at, c.try = mages[n % #mages + 1], f, 0
		local _, _, hp = PSTF_SpritePos(foes[1], 1)
		while (not hp or hp <= 0) and #foes > 1 do
			table.remove(foes, 1)
			_, _, hp = PSTF_SpritePos(foes[1], 1)
			PSTF_MakeEnemy(foes[1])
			PSTF_EvalAs(foes[1], 'ChangeAIScript("",OVERRIDE)')
		end
		if c.face then PSTF_EvalAs(c.who, 'Face(' .. c.face .. ')', 1) end
		return
	end
	local t = f - c.at
	-- cones freeze their target: it stays, and the caster goes round it
	if c.foe and wx and t < 40 and t % 12 == 1 then
		local a = c.dir * math.pi / 4
		PSTF_EvalAs(c.who, string.format('JumpToPoint([%d.%d])', wx - math.cos(a) * 150, wy - math.sin(a) * 112), 1)
	elseif c.foe and t < 40 and t % 12 == 1 then
		local a = c.dir * math.pi / 4
		local px, py = PSTF_SpritePos(c.who, 1)
		PSTF_EvalAs(foes[1], string.format('JumpToPoint([%d.%d])', px + math.cos(a) * 150, py + math.sin(a) * 112), 1)
	end
	if c.level and t == 45 then levels(c.who, c.level) end  -- after the jumps: they throw away what is queued
	if t < 80 then return end
	if t == 80 then
		if c.level then c.has = PSTF_Stat(c.who, 34, 68, 69) end
		if c.foe then c.target = nearest(c.who) or foes[1] end
		if c.foe and not wx then wx, wy = PSTF_SpritePos(c.target, 1) end
		c.pics = {}
		PSTF_AreaSearches()
		PSTF_EvalAs(c.who, string.format('SpellNoDec(%s,%d)', c.foe and 'NearestEnemyOf(Myself)' or 'Myself', c.id), 1)
	end
	local x, y = PSTF_SpritePos(c.target or c.who, 1)
	local px, py = PSTF_SpritePos(c.who, 1)
	local on, shown = PSTF_SpellAreaAim(c.who, c.res, x, y, c.target or -1)
	c.now = on == 1 and shown or ''
	if on == 1 and c.pics[#c.pics] ~= shown then c.pics[#c.pics + 1] = shown end
	for line in PSTF_AreaSearches():gmatch('[^;]+') do
		local e = shape(line)[1]
		local key = line:match('(.-) filter') or line
		local lasts = c.res == 'SPWI602' or c.miss and e and e[3] ~= 60
		if line:find('by ' .. c.by, 1, true) and not (lasts and seen[key]) then
			if lasts then seen[key] = true end
			local best, pic = 9999, nil
			for i = #c.pics, math.max(1, #c.pics - (c.lag or 30)), -1 do
				for _, m in ipairs(shape(c.pics[i])) do
					local o = off(m, e)
					if o < best then best, pic = o, m end
				end
			end
			local text = string.format('%d px off | shown %s | engine %s | caster %d,%d target %d,%d', best, pic and table.concat(pic, ',') or '-', line:match('(.-) filter') or line, px, py, x, y)
			if e and #e == 6 and e[1] == e[3] and e[1] == e[5] and e[2] == e[4] and e[2] == e[6] then  -- too close: the engine's cone is one point and reaches nobody
				return finish('too close, no cone | shown now: ' .. (c.now == '' and 'nothing' or c.now), #shape(c.now) == 0)
			elseif c.many then
				c.got = (c.got or 0) + 1
				c.worst = math.max(c.worst or 0, best)
				if c.got == c.many then return finish(c.got .. ' bursts, worst ' .. c.worst .. ' px off', c.worst <= TOL) end
			elseif c.r and e[3] ~= c.r then
				return finish('radius ' .. e[3] .. ', the rules say ' .. c.r .. ' (levels ' .. c.has .. '): ' .. text, false)
			elseif c.miss and e[3] ~= 60 then
				return finish('a miss, the knife lies there: ' .. text, true)
			else
				return finish(text, best <= (c.tol or TOL))
			end
		end
	end
	if c and t > (c.wait or 420) then
		c.try = c.try + 1
		if c.try < 3 then c.at, c.who = f, mages[(n + c.try) % #mages + 1] if c.face then PSTF_EvalAs(c.who, 'Face(' .. c.face .. ')', 1) end return end
		return finish('the engine never looked; shown ' .. (c.pics[1] or 'nothing'), false)
	end
end
