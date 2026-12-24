-- SPDX-License-Identifier: GPL-2.0-or-later
-- Ice Knives that miss ([tbc] ice_knife), all-spells save 000000990. The Nameless One throws them at a foe with AC -20, with a THAC0 of 25:
--   1. real time: the knife lies on the ground for 5 s (75 ticks, + the few it falls), then melts;
--   2. a turn-based fight: his turn ends with the knife on the ground, it lies there through everybody else's turns and
--      melts when his next turn starts;
--   3. a foe put next to it in the foe's own turn sets it off there and then.
--   tools\launch.ps1 -Save 000000990 -Lua tests\ingame\ice_knife.lua -Env @{PSTF_TEST_TICK='1'}
--     -Until 'ice_knife: ok|TEST FAIL' -Close -Timeout 200
-- `tools\with_ini.ps1 -Set 'tbc.ice_knife=0'` must fail it: the toggle check.
local f, step, at, at0, tries = 0, 'setup', 0, 0, 0
local tno, foe, hx, hy = nil, 0x180018, 0, 0
local cur, base, others, ended = -1, nil, 0, false
local function note(m) PSTF_Note('ice_knife: ' .. m) end
local function fail(m) PSTF_Note('TEST FAIL: ice_knife: ' .. m) pstfTestTick = nil end
local function now() return (PSTF_Clocks(1)) end  -- world ticks, 15 a second (the test's own frames are more)
local function to(s) step, at, at0 = s, f, now() end
local function knives()
	local on, now, missed, melted, shattered, hook, x, y = PSTF_IceKnives(1)
	return {now = now, missed = missed, melted = melted, shattered = shattered, x = x, y = y}
end
local function jump(id, x, y) PSTF_EvalAs(id, string.format('JumpToPoint([%d.%d])', math.floor(x), math.floor(y)), 1) end
local function throw(nextStep)
	tries = tries + 1
	if tries > 12 then return fail('no usable miss in 12 casts (' .. step .. ')') end
	base, others, ended = knives(), 0, false
	PSTF_EvalAs(tno, 'SpellNoDec(NearestEnemyOf(Myself),2207)', 1)
	to(nextStep)
end
-- the knife of this throw is on the ground (or falling): the foe steps back, so only we decide who touches it
local function missed(nextStep, again)
	local k = knives()
	if k.missed > base.missed then
		jump(foe, hx - 60, hy + 140)
		return to(nextStep)
	end
	if f - at > 220 then to(again) end
end
function pstfTestTick()
	f = f + 1
	if f == 2 then
		PSTF_SharedTurns(0)  -- one turn at a time: this test follows a single creature's
		tno = PSTF_PartyId(0)
		hx, hy = PSTF_SpritePos(tno, 1)
		PSTF_CombatMode(0)
		PSTF_SetHp(foe, 1000, 1000)
		PSTF_EvalAs(foe, 'ChangeAIScript("",OVERRIDE)', 1)
		return
	end
	if f == 6 then PSTF_MakeEnemy(foe) end
	if f % 400 == 10 then  -- a miss nearly every time (the engine's own to-hit roll)
		PSTF_StatusFxApply(foe, 0, -20, 16, 3000)
		PSTF_StatusFxApply(tno, 54, 25, 1, 3000)
	end
	if f == 18 then note('foe AC ' .. tostring(PSTF_Stat(foe, 2)) .. ', caster THAC0 ' .. tostring(PSTF_Stat(tno, 7))) end
	if f < 20 then return end
	for i = 0, 7 do
		local p = PSTF_PartyId(i)
		if p and p ~= -1 then
			local _, _, h = PSTF_SpritePos(p, 1)
			if h and h > 0 and h < 40 then PSTF_SetHp(p, 200, 200) end
		end
	end
	local id, _, party = PSTF_TbcCurrent()
	local turn = id ~= cur
	if turn then cur = id if id ~= -1 and id ~= tno then others = others + 1 end end
	if f > 6000 then return fail('timed out in ' .. step) end

	if step == 'setup' then jump(foe, hx + 150, hy) return to('rt') end
	if step == 'rt' then
		if f - at == 1 then jump(foe, hx + 150, hy) end
		if f - at > 30 then return throw('rt miss') end
	elseif step == 'rt miss' then missed('rt lie', 'rt')
	elseif step == 'rt lie' then
		local k = knives()
		if k.shattered > base.shattered then note('real time: somebody touched it, again') return to('rt') end
		if k.melted > base.melted then
			local t = now() - at0
			if t < 75 or t > 95 then return fail('real time: it lay for ' .. t .. ' ticks, not 75 and the fall') end
			note('real time: melted ' .. t .. ' ticks after the miss')
			PSTF_CombatMode(1)
			return to('fight')
		end
		if now() - at0 > 110 then return fail('real time: still there after ' .. (now() - at0) .. ' ticks') end

	elseif step == 'fight' or step == 'touch' then
		-- the Nameless One's turn: throw; anybody else of the party passes
		if turn and party and cur ~= tno then PSTF_EndTurn() end
		if cur == tno and turn then jump(foe, hx + 150, hy) at = f end
		if cur == tno and f - at == 12 then return throw(step .. ' miss') end
		if f - at > 1500 then return fail('no turn of the Nameless One') end
	elseif step == 'fight miss' or step == 'touch miss' then
		local s = step:match('^%a+')
		missed(s .. ' lie', s)
		if step == s then PSTF_EndTurn() cur = -2 end
	elseif step == 'fight lie' or step == 'touch lie' then
		if not ended then ended = true PSTF_EndTurn() others = 0 at = f return end
		if party and cur ~= tno and turn then PSTF_EndTurn() end
		local k = knives()
		if step == 'touch lie' and cur == foe and turn then jump(foe, k.x, k.y) note('the foe steps next to it') end
		if k.shattered > base.shattered then
			if step == 'fight lie' then note('fight: somebody touched it, again') cur = -2 return to('fight') end
			if cur ~= foe then note('touch: set off by somebody else, again') cur = -2 return to('touch') end
			note('fight: it went off in the turn of the foe that touched it')
			PSTF_Note('ice_knife: ok')
			pstfTestTick = nil
			return
		end
		if k.melted > base.melted then
			if cur ~= tno then return fail(string.format("it melted in %X's turn", cur)) end
			if others == 0 then return fail('it melted before anybody else had a turn') end
			if step == 'touch lie' then return fail('the foe stood next to it and nothing happened') end
			note(string.format('fight: it lay through %d other turns, %d ticks, and melted at his next turn', others, f - at))
			return to('touch')
		end
		if cur == tno and others > 0 and f - at > 5 then
			tnoTurn = tnoTurn or f
			if f - tnoTurn > 15 then return fail('his next turn has started and it is still there') end
		else tnoTurn = nil end
	end
end
