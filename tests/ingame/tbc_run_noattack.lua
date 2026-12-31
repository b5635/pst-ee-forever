-- SPDX-License-Identifier: GPL-2.0-or-later
-- A foe that ran has no action left: it may walk up, never swing (the player's report of 2026-12-30: a Cranium Rat ran, got round
-- others and attacked; more of them began a swing that was cut off). Two rats start each turn 38 ft from the party, which stands
-- close together, so most of their ways end round somebody.
-- Fails on a swing, or an attack animation, in a turn in which the foe ran; needs 4 runs that ended beside a party member.
--   tools\itest.ps1 -Save 000000126 -Lua tests\ingame\tbc_run_noattack.lua -Env @{PSTF_TEST_TICK='1'} -Until 'tbc_run_noattack: ok|TEST FAIL' -Timeout 150
local n, x0, y0, was, at = 0, 0, 0, -1, 0
local runs, near, swings, anims, turns = 0, 0, 0, 0, 0
local t = nil
local function note(m) PSTF_Note('tbc_run_noattack: ' .. m) end
local function party() local r = {} for i = 0, 5 do local p = PSTF_PartyId(i) if p and p ~= -1 then r[#r + 1] = p end end return r end
local mine = {}
local function jump(id, x, y) PSTF_EvalAs(id, string.format('JumpToPoint([%d.%d])', math.floor(x), math.floor(y)), 1) end
local function done(id)
	if not t then return end
	turns = turns + 1
	if t.ran then
		runs = runs + 1
		local x, y = PSTF_SpritePos(id, 1)
		local d = 99
		for _, p in ipairs(party()) do
			local px, py = PSTF_SpritePos(p, 1)
			if x and px then d = math.min(d, math.max(math.abs(px - x) / 16, math.abs(py - y) / 12)) end
		end
		if d <= 3.5 then near = near + 1 end
		if t.swung then swings = swings + 1 end
		if t.anim then anims = anims + 1 end
		note(string.format('%X ran, ended %.1f cells from the nearest, swung %s, attack animation %s', id, d, tostring(t.swung), tostring(t.anim)))
	end
	t = nil
	jump(id, x0 + 600, y0 + (turns % 2) * 60)
end
function pstfTestTick()
	n = n + 1
	if n == 2 then
		PSTF_SharedTurns(0) PSTF_Swarm(0)
		x0, y0 = PSTF_SpritePos(PSTF_PartyId(0), 1)
		for i, p in ipairs(party()) do mine[p] = true if i > 1 then jump(p, x0 + 34 * ((i - 1) % 3), y0 + 26 * math.floor((i - 1) / 3)) end end
	elseif n == 8 or n == 10 then  -- of several orders in one tick only the first runs
		PSTF_EvalAs(PSTF_PartyId(0), string.format('CreateCreature("RAT",[%d.%d],0)', math.floor(x0 + 200), math.floor(y0 + (n - 8) * 30)), 1)
	end
	if n < 12 then return end
	if n % 10 == 0 then for p in pairs(mine) do PSTF_SetHp(p, 400, 400) end end
	local cur = PSTF_TbcCurrent()
	if cur == -1 then if n > 600 then PSTF_Note('TEST FAIL: tbc_run_noattack: no fight') pstfTestTick = nil end return end
	if cur ~= was then
		if was ~= -1 and not mine[was] then done(was) end
		was, at = cur, n
		if not mine[cur] then t = {} PSTF_SetHp(cur, 400, 400) end
	end
	if mine[cur] then if n - at > 3 and n % 4 == 0 then PSTF_EndTurn() end
	elseif t then
		if PSTF_Stance(cur):sub(1, 1) == '1' then
			t.ran = true
			local _, s = PSTF_TbcAttacks()
			if s > 0 then t.swung = true end
			local q = tonumber(PSTF_AnimProbe(cur):match('(%-?%d+)%s*$')) or -1
			if q == 0 or q == 11 or q == 12 or q == 13 then t.anim = true end
		end
	end
	if near >= 6 or n > 5000 then
		pstfTestTick = nil
		note(string.format('%d foe turns, %d runs, %d ended beside someone, %d swung, %d began an attack', turns, runs, near, swings, anims))
		if near < 4 then return PSTF_Note('TEST FAIL: tbc_run_noattack: too few runs: nothing proved') end
		if swings > 0 or anims > 0 then return PSTF_Note('TEST FAIL: tbc_run_noattack: a foe that ran attacked') end
		note('ok')
	end
end
