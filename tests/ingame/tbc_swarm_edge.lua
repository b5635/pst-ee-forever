-- SPDX-License-Identifier: GPL-2.0-or-later
-- Swarms, what can go wrong while one acts ([tbc] swarm, Hive save 000000126, party AI on, up to 8 rats at once). Each case
-- waits for a swarm of three or more whose turn just began, does something to it and checks how the turn goes on:
--   crowd   the rats come from one spot far off: all of them walk at once and nobody is reported stuck
--   first   its first creature dies: the others go on
--   other   one that is not the first dies: the others go on
--   stun    one is stunned: it loses its turn, the others act
--   aoo     two walk away out of melee reach at the same time: attacks of opportunity one by one, every turn ends
--   aookill the same, but the walkers have 1 HP: one killed by the reaction leaves the rest acting and nobody swings on
--   charm   one changes sides: it ends its turn, it is in no swarm with the rats afterwards
--   real    switch to real time in the middle of it and back: a new fight, swarms again
--   tno     a rat's own action kills the Nameless One: the fight ends inside that rat's turn, no crash
--   tools\itest.ps1 -Save 000000126 -Lua tests\ingame\tbc_swarm_edge.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'} -Until 'tbc_swarm_edge: ok|TEST FAIL' -Timeout 900
-- Prefix `pstfOnly = 'tno'` runs one case. Initiative is rolled once per fight: with no three rats in a row for two rounds the
-- test switches to real time and back for new rolls.
local f, ci, caseT, st, armed = 0, 1, 0, nil, false
local waitRound, waitOff, relocate
local rats, before, lastSet, spawned = {}, {}, {}, 0
local stuck0
local function note(t) PSTF_Note('tbc_swarm_edge: ' .. t) end
local function fail(t) PSTF_Note('TEST FAIL: tbc_swarm_edge: ' .. t) pstfTestTick = nil end
local function hx(i) return string.format('%X', i) end
local function ids()
	local t = {}
	for i in string.gmatch(PSTF_ActorRefs(), '(%-?%d+),%-?%d+;') do t[tonumber(i)] = true end
	return t
end
local function acting()
	local t = {}
	for i in string.gmatch((PSTF_Swarm()), '%-?%d+') do t[#t + 1] = tonumber(i) end
	return t
end
local function has(t, id) for _, v in ipairs(t) do if v == id then return true end end return false end
local function txt(t) local s = '' for _, v in ipairs(t) do s = s .. ' ' .. hx(v) end return s end
local function spawn(n, dx, dy)
	before = ids()
	local x, y = PSTF_SpritePos(PSTF_PartyId(0), 1)
	for i = 1, n do
		PSTF_EvalAs(PSTF_PartyId(0), string.format('CreateCreature("RAT",[%d.%d],0)', math.floor(x + dx + (i % 4) * 22), math.floor(y + dy + math.floor(i / 4) * 18)))
	end
	spawned = f
end
local function kill(id) PSTF_EvalAs(id, 'Kill(Myself)', 1) end
local function away(id)
	-- a spot far from the Nameless One, beyond where it stands
	local x, y = PSTF_SpritePos(id, 1)
	local px, py = PSTF_SpritePos(PSTF_PartyId(0), 1)
	local dx, dy = x - px, y - py
	local l = math.max(1, math.sqrt(dx * dx + dy * dy))
	PSTF_EvalAs(id, string.format('MoveToPoint([%d.%d])', math.floor(x + dx / l * 260), math.floor(y + dy / l * 190)), 1)
end
-- start(set) when a swarm began; step(set, t) every tick after: true = the case is over, a string = failed
local cases = {
	{'crowd', start = function(set) st = {walk = 0, n = #set} end, step = function(set, t)
		local w = 0
		for _, id in ipairs(set) do local _, _, p = PSTF_Action(id, 1) if p == 1 then w = w + 1 end end
		if w > st.walk then st.walk = w end
		if not has(set, st.set[#st.set]) and not has(set, st.set[1]) and #set <= 1 then
			local _, n = PSTF_WalkStuck()
			if n > stuck0 then note('stuck walkers reported: ' .. (n - stuck0)) end
			if st.walk < 2 then  -- they were there already: back to the far spot, new rolls
				relocate = true
				return 'again'
			end
			note(string.format('crowd: %d acted, up to %d walked at once, %d ticks', st.n, st.walk, t))
			return true
		end
	end},
	{'first', start = function(set) kill(set[1]) end, step = function(set, t)
		if t > 5 and has(set, st.set[1]) then return 'the dead first one still acts' end
		if t == 6 and not has(set, st.set[2]) then return 'the others stopped with the first one' end
		return t > 6 and not has(set, st.set[2])
	end},
	{'other', start = function(set) kill(set[2]) end, step = function(set, t)
		if t > 5 and has(set, st.set[2]) then return 'the dead one still acts' end
		if t == 6 and not (has(set, st.set[1]) and has(set, st.set[3])) then return 'the others stopped with it' end
		return t > 6 and not has(set, st.set[1]) and not has(set, st.set[3])
	end},
	{'stun', start = function(set) PSTF_StatusFxApply(set[2], 45, 0, 0, 20) end, step = function(set, t)
		if not has(set, st.set[2]) and not st.lost then
			st.lost = t
			if not (has(set, st.set[1]) or has(set, st.set[3])) then return 'the whole swarm lost its turn' end
		end
		return st.lost and not has(set, st.set[1]) and not has(set, st.set[3])
	end},
	{'aoo', start = function(set) st.a0 = select(6, PSTF_Swarm()) end, step = function(set, t)
		if t == 2 then away(st.set[1]) away(st.set[2]) end
		local r, m = PSTF_Aoo()
		if r ~= -1 then st.seen = st.seen or {} st.seen[hx(r) .. '>' .. hx(m)] = true end
		if not has(set, st.set[1]) and not has(set, st.set[2]) and not has(set, st.set[3]) then
			local s, n = '', 0
			for k in pairs(st.seen or {}) do s, n = s .. ' ' .. k, n + 1 end
			note('aoo: ' .. n .. ' reaction(s):' .. s)
			if n == 0 then return 'again' end
			return true
		end
	end},
	{'aookill', start = function(set) for i = 1, 2 do PSTF_SetHp(set[i], 1) end st.low = true end, step = function(set, t)
		if t == 2 then away(st.set[1]) away(st.set[2]) end
		local r, m = PSTF_Aoo()
		if r ~= -1 then st.hit = true st.idle = 0 else st.idle = (st.idle or 0) + 1 end
		if r ~= -1 and not has(set, m) then
			st.orphan = (st.orphan or 0) + 1
			if st.orphan > 3 then return 'a reaction at ' .. hx(m) .. ' goes on, but it no longer acts' end
		end
		if not has(set, st.set[1]) and not has(set, st.set[2]) and not has(set, st.set[3]) then
			local d = 0
			for i = 1, 2 do local _, _, h = PSTF_SpritePos(st.set[i], 1) if not h or h <= 0 then d = d + 1 end end
			note('aookill: ' .. d .. ' of the two walkers died')
			if not st.hit then return 'again' end
			return true
		end
	end},
	{'charm', start = function(set) st.id = set[2] PSTF_EvalAs(set[2], 'ChangeEnemyAlly(Myself,ALLY)', 1) end, step = function(set, t)
		if t < 8 then return end
		if PSTF_Side(st.id, 1) ~= 1 then  -- knocked down: the order waits for its next turn
			return t > 1200 and 'it did not change sides' or nil
		end
		if st.round and select(2, PSTF_TbcCurrent()) > st.round and #set > 1 and has(set, st.id) then return 'the charmed one swarms with the rats' end
		if not st.round then st.round = select(2, PSTF_TbcCurrent()) end
		if select(2, PSTF_TbcCurrent()) >= st.round + 2 then rats[st.id] = nil kill(st.id) return true end
	end},
	{'real', start = function(set) PSTF_CombatMode(0, 'test') st.t = f end, step = function(set, t)
		if t < 60 then
			if t > 5 and PSTF_TbcCurrent() ~= -1 then return 'still in turns after the switch' end
			return
		end
		if t == 60 then PSTF_CombatMode(1, 'test') end
		return t > 60 and PSTF_TbcCurrent() ~= -1
	end},
	{'tno', start = function(set) st.x, st.y = PSTF_SpritePos(PSTF_PartyId(0), 1) PSTF_EvalAs(set[2], 'Kill("Nameless")', 1) st.keepDead = true end, step = function(set, t)
		if t < 60 then return end
		local x, y = PSTF_SpritePos(PSTF_PartyId(0), 1)
		if t > 900 then return 'he never got up' end
		if x and math.abs(x - st.x) + math.abs(y - st.y) > 200 then return true end
	end},
}
if pstfOnly then
	for _, c in ipairs(cases) do if c[1] == pstfOnly then cases = {c} break end end
end
-- the three a case works with can act: not knocked down, stunned or asleep (their turns are over at once, rightly)
function fit(set)
	for i = 1, 3 do
		local s = PSTF_State(set[i], 1)
		if PSTF_Pose(set[i]) ~= 0 or math.floor(s / 8) % 2 == 1 or math.floor(s / 32) % 2 == 1 then return false end
	end
	return true
end
local retries = 0
function pstfTestTick()
	f = f + 1
	if f == 2 then
		PSTF_Swarm(1, 8)
		stuck0 = select(2, PSTF_WalkStuck())
		spawn(8, -330, -120)
		return
	end
	if f < 4 then return end
	if f > 30000 then return fail('timeout in case ' .. cases[ci][1]) end
	if f - spawned < 60 and f % 3 == 0 then
		for id in pairs(ids()) do if not before[id] then rats[id] = true end end
	end
	local cur = PSTF_TbcCurrent()
	local c = cases[ci]
	if f % 5 == 0 or cur == -1 then
		for i = 0, 7 do
			local p = PSTF_PartyId(i)
			if p ~= -1 and not (st and st.keepDead) then PSTF_SetHp(p, 300, 300) end
		end
		local n = 0
		for id in pairs(rats) do
			local _, _, h = PSTF_SpritePos(id, 1)
			if h and h > 0 then
				n = n + 1
				if cur == -1 then PSTF_SetHp(id, 10, 10) end  -- a new fight must find them weak again
				if cur ~= -1 and f - spawned > 40 and not (st and st.low and (id == st.set[1] or id == st.set[2])) then PSTF_SetHp(id, 200, 200) end
			else rats[id] = nil end
		end
		if n < 5 and f - spawned > 200 and not armed then spawn(5, -120, -90) end
	end
	local set = acting()
	if armed then
		local t = f - caseT
		local r = c.step(set, t)
		if r == 'again' then
			retries = retries + 1
			if retries > 6 then return fail(c[1] .. ': never happened in 6 tries') end
			armed, st, waitRound = false, nil, nil
		elseif type(r) == 'string' then return fail(c[1] .. ': ' .. r)
		elseif r then
			note(c[1] .. ': passed after ' .. t .. ' ticks')
			armed, st, retries = false, nil, 0
			ci = ci + 1
			if ci > #cases then
				note('ok')
				pstfTestTick = nil
				return
			end
		elseif t > 6000 then return fail(c[1] .. ': not over after ' .. t .. ' ticks; acting:' .. txt(set)) end
	elseif #set >= 3 and not has(lastSet, set[1]) and fit(set) then
		armed, caseT, st = true, f, {}
		local s2 = {}
		for i, v in ipairs(set) do s2[i] = v end
		st.set = s2
		note(c[1] .. ': swarm of ' .. #set .. ':' .. txt(set))
		local keep = st
		c.start(set)
		st.set = keep.set
	end
	if not armed and cur ~= -1 then
		local round = select(2, PSTF_TbcCurrent())
		waitRound = waitRound or round
		if round >= waitRound + 2 or relocate then
			note(relocate and 'the rats go back, new rolls' or 'no three rats in a row: new rolls')
			PSTF_CombatMode(0, 'test')
			waitOff, waitRound = f, nil
		end
	elseif armed then waitRound = nil end
	if waitOff and relocate and f - waitOff == 20 then
		local x, y, n = PSTF_SpritePos(PSTF_PartyId(0), 1)
		n = 0
		for id in pairs(rats) do
			n = n + 1
			PSTF_EvalAs(id, string.format('JumpToPoint([%d.%d])', math.floor(x - 330 + (n % 4) * 22), math.floor(y - 120 + math.floor(n / 4) * 18)), 1)
		end
		relocate = nil
	end
	if waitOff and f - waitOff == 30 then PSTF_CombatMode(1, 'test') waitOff = nil end
	lastSet = set
end
