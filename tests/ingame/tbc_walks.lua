-- SPDX-License-Identifier: GPL-2.0-or-later
-- Walks in a turn-based fight: no stops on the way, no turning round, and the way that was shown (the player's report of
-- 2026-12-30). The Nameless One is sent by real clicks on the ground, to eight points round him, past companions who stand in the
-- straight way. Prefix `pstfWalksOff = true` = the engine's own way (must fail). The log of every walk (PSTF_WalkLog) and of every click (PSTF_OrderWatch) is the judge.
--   tools\itest.ps1 -Save 000000126 -Lua tests\ingame\tbc_walks.lua -Env @{PSTF_TEST_TICK='1'} -Until 'tbc_walks: ok|TEST FAIL' -Timeout 150
local n, me, x0, y0, was, at, k, clicked = 0, -1, 0, 0, -1, 0, 0, false
local mine, walks0, bad0, odd0, bad, odd, done, longest = {}, 0, 0, 0, 0, 0, 0, 0
local TO = {{-190, 0}, {190, 0}, {-150, 90}, {150, 90}, {-190, -20}, {160, -60}, {-120, 120}, {190, 30}}
local function note(m) PSTF_Note('tbc_walks: ' .. m) end
local function jump(id, x, y) PSTF_EvalAs(id, string.format('JumpToPoint([%d.%d])', math.floor(x), math.floor(y)), 1) end
local function finish()
	pstfTestTick = nil
	note(string.format('%d walks: %d not smooth, %d not as shown, longest stop %d ticks', done, bad, odd, longest))
	local _, _, _, _, laid, legs = PSTF_SmartPath()
	note(string.format('%d ways laid into the path, %d walked leg by leg', laid, legs))
	if done < 6 then return PSTF_Note('TEST FAIL: tbc_walks: too few walks: nothing proved') end
	if bad > 0 or odd > 0 then return PSTF_Note('TEST FAIL: tbc_walks: a walk stopped, turned round or took another way') end
	note('ok')
end
function pstfTestTick()
	n = n + 1
	if n == 2 then
		me = PSTF_PartyId(0)
		PSTF_SharedTurns(0) PSTF_Swarm(0)
		PSTF_SmartPath(-1, pstfWalksOff and 0 or 1)
		x0, y0 = PSTF_SpritePos(me, 1)
		for i = 0, 5 do local p = PSTF_PartyId(i) if p and p ~= -1 then mine[p] = i end end
	elseif n == 6 then
		PSTF_EvalAs(me, string.format('CreateCreature("RAT",[%d.%d],0)', math.floor(x0 + 300), math.floor(y0 - 60)), 1)
	end
	if n < 14 then return end
	if n > 4000 then return finish() end
	if n % 10 == 0 then for p in pairs(mine) do PSTF_SetHp(p, 400, 400) end end
	local cur = PSTF_TbcCurrent()
	if cur == -1 then if n > 600 then PSTF_Note('TEST FAIL: tbc_walks: no fight') pstfTestTick = nil end return end
	if cur ~= was then
		if was == me and clicked then
			local w, b, _, l, _, _, last = PSTF_WalkLog()
			local _, o, text = PSTF_OrderWatch()
			if w > walks0 then done = done + 1 end
			if b > bad0 then bad = bad + 1 note('walk ' .. k .. ': ' .. last) end
			if o > odd0 then odd = odd + 1 note('walk ' .. k .. ': ' .. text) end
			longest = math.max(longest, l)
			if k >= #TO then return finish() end
		end
		was, at, clicked = cur, n, false
		-- everybody goes to its place at the start of its own turn: two in the way of the next walk, the others apart
		if cur == me then k = k + 1 jump(me, x0, y0)
		elseif mine[cur] then
			local to, i = TO[k % #TO + 1], mine[cur]
			if i <= 2 then jump(cur, x0 + to[1] * 0.5, y0 + to[2] * 0.5 + (i == 1 and -8 or 14)) else jump(cur, x0 + 24 * i, y0 - 170) end
		end
		return
	end
	local t = n - at
	if cur ~= me then if mine[cur] and t > 5 and n % 4 == 0 then PSTF_EndTurn() end return end
	if t == 12 then PSTF_CenterAt(x0, y0) end
	if t == 22 then
		local w, b = PSTF_WalkLog()
		local _, o = PSTF_OrderWatch()
		walks0, bad0, odd0 = w, b, o
		PSTF_Input(string.format('world %d %d; wait 300; click 1', math.floor(x0 + TO[k][1]), math.floor(y0 + TO[k][2])))
		clicked = true
	end
	if t > 110 and n % 4 == 0 then PSTF_EndTurn() end
end
