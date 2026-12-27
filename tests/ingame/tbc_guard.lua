-- SPDX-License-Identifier: GPL-2.0-or-later
-- Block's guard pose lets go. A thug with a lot of hit points blocks in each of its turns, the party swings at it. Once the
-- swing at it is over, it must lower its weapon at once (it used to stand frozen half way through its
-- own swing until its next turn), and the animation must have left the attack cycle for good.
--   tools\itest.ps1 -Save 000000126 -Lua tests\ingame\tbc_guard.lua -Env @{PSTF_TEST_TICK='1'}
--     -Until 'tbc_guard: ok|TEST FAIL' -Timeout 150
local thug = 0x180018
local NEED, MOST = 3, 8 -- guards measured, world ticks it may hold the swing after the one at it is over
local n, was, at, ordered = 0, -1, 0, false
local held, frozen, still, heldCycle, guards, worst, stale = 0, 0, 0, -1, 0, 0, 0
local function fail(m) PSTF_Note('TEST FAIL: tbc_guard: ' .. m) pstfTestTick = nil end
local function nums(s) local t = {} for v in s:gmatch('%-?%d+') do t[#t + 1] = tonumber(v) end return t end
local function swinging(id) -- an attack sequence: 0, 8, 11, 12, 13 (engine::IsAttackSequence)
	local q = nums(PSTF_AnimProbe(id))[4]
	return q == 0 or q == 8 or q == 11 or q == 12 or q == 13
end
local function member(id) for i = 0, 7 do if PSTF_PartyId(i) == id then return true end end return false end
local function near(id, dx, dy)
	local x, y = PSTF_SpritePos(PSTF_PartyId(0), 1)
	PSTF_EvalAs(id, string.format('JumpToPoint([%d.%d])', math.floor(x + dx), math.floor(y + dy)), 1)
end
function pstfTestTick()
	n = n + 1
	if n == 2 then near(thug, 50, 0)
	elseif n == 4 then for l = 0, 7 do PSTF_EvalAs(thug, 'ChangeAIScript("",' .. l .. ')', 0) end
	elseif n == 12 then PSTF_MakeEnemy(thug) PSTF_SetHp(thug, 900, 900)
	elseif n == 7 then -- most swings miss: a miss keeps the block, a hit spends it and lowers the guard
		for i = 0, 5 do if PSTF_PartyId(i) ~= -1 then PSTF_EvalAs(PSTF_PartyId(i), 'ChangeStat(Myself,THAC0,30,SET)', 1) end end
	end
	if n < 14 then return end
	if n > 6000 then return fail('took too long, ' .. guards .. ' guards') end
	local cur = PSTF_TbcCurrent()
	if cur == -1 then if n > 400 then fail('no fight') end return end
	local g, anim = nums(PSTF_Guard(thug)), nums(PSTF_AnimProbe(thug))
	-- the pose: on, with nobody swinging any more
	if g[1] ~= 0 and cur ~= thug then
		if g[1] == 2 then held, heldCycle = held + 1, anim[2] end
		-- only the held phase: raising and lowering move, and so does the flourish as it takes Block
		if g[1] ~= 2 or swinging(cur) then still = 0 else still = still + 1 end
		frozen = math.max(frozen, still)
	elseif held > 0 then
		-- a guard ended by the hit itself was never left standing: it says nothing
		if frozen >= 3 then guards, worst = guards + 1, math.max(worst, frozen) end
		PSTF_Note(string.format('tbc_guard: guard %d: held %d ticks, longest with nobody swinging %d, anim %s', guards, held, frozen, PSTF_AnimProbe(thug)))
		held, frozen, still = 0, 0, 0
	end
	-- the pose off, the sprite standing, the animation still on the attack cycle
	if g[1] == 0 and heldCycle ~= -1 and anim[2] == heldCycle and (anim[4] == 1 or anim[4] == 6 or anim[4] == 7 or anim[4] == 9) then
		stale = stale + 1
		if stale > 5 then return fail('the guard is off but the animation still shows the attack cycle: ' .. PSTF_AnimProbe(thug)) end
	else stale = 0 end
	if guards >= NEED and held == 0 then
		PSTF_Note(string.format('tbc_guard: %d guards, longest frozen after the swing %d ticks', guards, worst))
		if worst > MOST then return fail('it stood frozen ' .. worst .. ' ticks after the swing at it') end
		PSTF_Note('tbc_guard: ok')
		pstfTestTick = nil
		return
	end
	if cur ~= was then
		was, at, ordered = cur, n, false
		PSTF_SetHp(PSTF_PartyId(0), 400, 400)
		PSTF_SetHp(thug, 900, 900)
		if cur == thug then PSTF_Maneuver('block') end
		return
	end
	if n - at == 4 and member(cur) and not ordered then
		ordered = true
		PSTF_EvalAs(cur, 'Attack(NearestEnemyOf(Myself))', 1)
	end
	local wait = cur == thug and 40 or 90
	if n - at > wait and n % 5 == 0 then PSTF_EndTurn() end
end
