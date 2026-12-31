-- SPDX-License-Identifier: GPL-2.0-or-later
-- A click on one of several foes with the same script name, on a way that leads round others (the player's odd_orders.log of
-- 2026-12-30: the Nameless One got round to the rat he was sent at, then left for another one across the map: the order at the
-- end of the way went by the name "Cran_Rat", which the whole pack has). Four rats round him, a companion in the straight way
-- to each; a real click on each in turn.
-- Fails when he goes for another rat ("another target"), needs 3 clicks whose way led round somebody.
--   tools\itest.ps1 -Save 000000126 -Lua tests\ingame\tbc_same_name.lua -Env @{PSTF_TEST_TICK='1'} -Until 'tbc_same_name: ok|TEST FAIL' -Timeout 150
local n, me, x0, y0, was, at, turn, rats, mine = 0, -1, 0, 0, -1, 0, 0, {}, {}
local clicked, round0, rounds, odd, seen, arr0 = false, 0, 0, 0, 0, 0
local AT = {{190, 0}, {-190, 0}, {150, 100}, {-150, 100}}
local function note(m) PSTF_Note('tbc_same_name: ' .. m) end
local function fail(m) PSTF_Note('TEST FAIL: tbc_same_name: ' .. m) pstfTestTick = nil end
local function jump(id, x, y) PSTF_EvalAs(id, string.format('JumpToPoint([%d.%d])', math.floor(x), math.floor(y)), 1) end
local function party() local r = {} for i = 0, 5 do local p = PSTF_PartyId(i) if p and p ~= -1 then r[#r + 1] = p end end return r end
local function target() return (turn - 1) % 4 + 1 end
-- Everybody jumps to its place at the start of its own turn (one who waits for its turn takes no orders). The next one to click
-- goes to the west, two companions into the straight way there, the other rats round him.
local function place(id)
	if id == me then return jump(me, x0, y0) end
	for i, r in ipairs(rats) do
		if r == id then local a = AT[(i - turn - 1) % 4 == 0 and 2 or ({1, 3, 4, 1})[i]] return jump(id, x0 + a[1], y0 + a[2]) end
	end
	for i, p in ipairs(party()) do
		if p == id then
			if i <= 3 then jump(p, x0 - 95, y0 + (i == 2 and -8 or 14)) else jump(p, x0 + 20 * i, y0 - 170) end
		end
	end
end
function pstfTestTick()
	n = n + 1
	if n == 2 then
		me = PSTF_PartyId(0)
		PSTF_SmartPath(-1, 0) -- leg by leg: only then the attack is ordered again at the end
		PSTF_SharedTurns(0) PSTF_Swarm(0) PSTF_AttackEndsTurn(0)
		x0, y0 = PSTF_SpritePos(me, 1)
		for _, p in ipairs(party()) do mine[p] = true end
	end
	-- of several orders in one tick only the first runs, and one who waits for its turn takes none: one rat at a time until four are there
	if n >= 4 and n < 700 and n % 12 == 4 and #rats < 4 then
		local a, who = AT[#rats + 1], PSTF_TbcCurrent()
		PSTF_EvalAs(who ~= -1 and who or me, string.format('CreateCreature("RAT",[%d.%d],0)', math.floor(x0 + a[1]), math.floor(y0 + a[2])), 1)
	end
	if n < 14 then return end
	if n > 5000 then return fail('took too long') end
	local cur = PSTF_TbcCurrent()
	if cur == -1 then if n > 600 then fail('no fight') end return end
	if #rats < 4 then
		if n > 700 then return fail('only ' .. #rats .. ' rats came') end
		for i = 1, 40 do
			local id = PSTF_FightId(i)
			if not id or id == -1 then break end
			local known = mine[id]
			for _, r in ipairs(rats) do if r == id then known = true end end
			if not known and #rats < 4 then
				rats[#rats + 1] = id
				for l = 0, 7 do PSTF_EvalAs(id, 'ChangeAIScript("",' .. l .. ')', 0) end
			end
		end
	end
	if n % 10 == 0 then
		for p in pairs(mine) do PSTF_SetHp(p, 400, 400) end
		for _, r in ipairs(rats) do PSTF_SetHp(r, 900, 900) end
	end
	if cur ~= was then
		if was == me and clicked then
			local _, o, last = PSTF_OrderWatch()
			local _, _, _, arr = PSTF_SmartPath()
			local wrong = o > odd and last:find('another target', 1, true) ~= nil
			note(string.format('turn %d: rat %X, way round somebody: %s, odd: %s', turn, rats[target()], tostring(arr > arr0), o > odd and last or 'nothing'))
			if arr > arr0 then rounds = rounds + 1 end
			if wrong then return fail('he went for another rat') end
			if turn >= 8 or rounds >= 4 then
				if rounds < 3 then return fail('only ' .. rounds .. ' ways round somebody: nothing proved') end
				pstfTestTick = nil
				return note('ok')
			end
		end
		was, at, clicked = cur, n, false
		if #rats == 4 then place(cur) end
		if cur == me and #rats == 4 then
			turn = turn + 1
			local _, o = PSTF_OrderWatch()
			local _, _, _, a = PSTF_SmartPath()
			odd, arr0 = o, a
		end
		return
	end
	local t = n - at
	if cur ~= me or #rats < 4 then if t > 3 and n % 4 == 0 then PSTF_EndTurn() end return end
	if t == 12 then PSTF_CenterAt(x0, y0) end
	if t == 22 then
		local x, y = PSTF_ObjectPoint(rats[target()])
		PSTF_Input(string.format('world %d %d; wait 300; click 1', math.floor(x), math.floor(y)))
		clicked = true
	end
	if t > 130 and n % 4 == 0 then PSTF_EndTurn() end
end
