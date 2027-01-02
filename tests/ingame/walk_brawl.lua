-- SPDX-License-Identifier: GPL-2.0-or-later
-- A whole turn-based fight that plays itself, for its walks: how many were not smooth, and which (combat.log WAY / STUTTER,
-- written out again here). The party is kept alive so that the fight lasts. Prefix keys: pstfBrawlTicks (how long, 6000),
-- pstfBrawlMax (walks that may be not smooth before it fails; nil = only report), pstfBrawlFoe = script name of whoever is made
-- hostile (nil = the save's own fight), pstfBrawlHp = the foes' hit points once they fight (nil = theirs),
-- pstfBrawlAt = {x, y}: the party starts there.
--   tools\itest.ps1 -Save 000700233 -Lua tests\ingame\walk_brawl.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'} -Until 'walk_brawl: ok|TEST FAIL' -Timeout 600
local n, mine, seen, turns, was = 0, {}, '', 0, -1
local LAST = pstfBrawlTicks or 6000
local function note(m) PSTF_Note('walk_brawl: ' .. m) end
-- Back and forth: a creature that walks back over its own way, in one turn or from one turn to the next.
local way, went, backs, all = {}, {}, 0, {}
local function ft(a, b) return math.sqrt(((a[1] - b[1]) / 16) ^ 2 + ((a[2] - b[2]) / 12) ^ 2) end -- cells, about a foot each
local function judge(id, w)
	local a, b, len, far = w[1], w[#w], 0, 0
	for i = 2, #w do len = len + ft(w[i - 1], w[i]) far = math.max(far, ft(a, w[i])) end
	local t = {}
	for i = 1, #w, math.max(1, math.floor(#w / 8)) do t[#t + 1] = w[i][1] .. ',' .. w[i][2] end
	local text = string.format('%X walked %.0f cells, %.0f from where it began; %s > %d,%d', id, len, ft(a, b), table.concat(t, ' '), b[1], b[2])
	if far >= 4 and far - ft(a, b) >= 3 then backs = backs + 1 note('BACK in one turn: ' .. text) end
	local p = went[id]
	if p and ft(p[1], p[2]) >= 4 and ft(a, b) >= 4 and ft(p[1], b) < 0.4 * ft(p[1], p[2]) then
		backs = backs + 1
		note(string.format('BACK from turn to turn: was %d,%d before; %s', p[1][1], p[1][2], text))
	end
	if ft(a, b) >= 2 then went[id] = {a, b} end
end
local function track()
	for id in pairs(all) do
		local x, y = PSTF_SpritePos(id, 1)
		if x and x ~= -1 then
			local w = way[id]
			if not w then way[id] = {{x, y}, still = 0}
			elseif w[#w][1] ~= x or w[#w][2] ~= y then w[#w + 1] = {x, y} w.still = 0
			else
				w.still = w.still + 1
				if w.still == 45 then if #w > 1 then judge(id, w) end way[id] = {{x, y}, still = 46} end
			end
		end
	end
end
-- Each body torn apart must be heard ([deaths]): reported, not judged.
local broke, listen, heard = 0, 0, 0
local function gibs()
	local b = select(9, PSTF_Deaths())
	if b > broke then broke, listen, heard = b, 20, 0 end
	if listen > 0 then
		listen = listen - 1
		if PSTF_SoundCopies('PFGIB') + PSTF_SoundCopies('PFGIB2') > 0 then heard = heard + 1 end
		if listen == 0 then note('a body broke up, its sound played for ' .. heard .. ' ticks') end
	end
end
local function finish(why)
	pstfTestTick = nil
	note(backs .. ' times back and forth')
	local w, bad, stops, longest, back, off = PSTF_WalkLog()
	local _, re, ended, arrived, laid, legs = PSTF_SmartPath()
	note(string.format('%s: %d turns, %d walks: %d not smooth, %d stops (longest %d ticks), %d turned round, %d left the way', why, turns, w, bad, stops, longest, back, off))
	note(string.format('%d re-routes, %d walks ended, %d arrived, %d ways laid, %d leg by leg', re, ended, arrived, laid, legs))
	if w < 8 then return PSTF_Note('TEST FAIL: walk_brawl: only ' .. w .. ' walks: nothing proved') end
	if pstfBrawlMax and bad > pstfBrawlMax then return PSTF_Note('TEST FAIL: walk_brawl: ' .. bad .. ' walks were not smooth') end
	note('ok')
end
function pstfTestTick()
	n = n + 1
	if n == 2 then
		PSTF_WalkLog(1)
		for i = 0, 8 do local p = PSTF_PartyId(i) if p and p ~= -1 then mine[p] = i end end
		if pstfBrawlAt then
			for p, i in pairs(mine) do
				PSTF_EvalAs(p, string.format('JumpToPoint([%d.%d])', pstfBrawlAt[1] + (i % 3) * 40, pstfBrawlAt[2] + math.floor(i / 3) * 30), 1)
			end
		end
	elseif n == 8 then
		local _, who = PSTF_Actors(1200)
		note('actors: ' .. tostring(who))
		for id in string.gmatch(who, '(%d+),%-?%d+,%-?%d+;') do all[tonumber(id)] = true end
	elseif n == 10 and pstfBrawlFoe then
		for i = 1, 12 do
			local id = PSTF_FindActor(pstfBrawlFoe, i)
			if not id or id == -1 then break end
			PSTF_MakeEnemy(id)
		end
	end
	if n < 14 then return end
	local cur = PSTF_TbcCurrent()
	if n % 10 == 0 then
		for p in pairs(mine) do PSTF_SetHp(p, 400, 400) end
		if pstfBrawlHp and cur ~= -1 then
			for id in pairs(all) do if not mine[id] and PSTF_Side(id) == 2 then PSTF_SetHp(id, pstfBrawlHp, pstfBrawlHp) end end
		end
	end
	track() gibs()
	if cur ~= was then was = cur if cur ~= -1 then turns = turns + 1 end end
	if n % 30 == 0 then
		local _, _, _, _, _, _, last = PSTF_WalkLog()
		if last and last ~= seen then seen = last note(last) end
	end
	if cur == -1 and turns > 0 and n % 400 == 0 then return finish('the fight is over') end
	if cur == -1 and turns == 0 and n > 1500 then PSTF_Note('TEST FAIL: walk_brawl: no fight') pstfTestTick = nil return end
	if n > LAST then return finish('time is up') end
end
