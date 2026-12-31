-- SPDX-License-Identifier: GPL-2.0-or-later
-- The player's click against what comes of it (combat.log CLICK / WALKED / ODD, logs\odd_orders.log), real clicks of the mouse on
-- a Hive thug (save 000000126):
--   1. a plain attack: one click, a swing at that thug, nothing odd;
--   2. the click, then the Nameless One is made to attack the other thug: "another target" with that thug's id;
--   3. the click, then he is made to walk straight up instead: "another order" or "walked away from the line shown".
--   tools\itest.ps1 -Save 000000126 -Lua tests\ingame\order_watch.lua -Env @{PSTF_TEST_TICK='1'} -Until 'order_watch: ok|TEST FAIL'
local A, B = 0x180018, 0x1C001C
local n, me, was, at, turn, x0, y0 = 0, -1, -1, 0, 0, 0, 0
local clicks0, odd0, struck, forced = 0, 0, false, false
local said = ''  -- every odd text of this turn
local function note(m) PSTF_Note('order_watch: ' .. m) end
local function fail(m) PSTF_Note('TEST FAIL: order_watch: step ' .. turn .. ': ' .. m) pstfTestTick = nil end
local function jump(id, x, y) PSTF_EvalAs(id, string.format('JumpToPoint([%d.%d])', math.floor(x), math.floor(y)), 1) end
local function place()
	jump(me, x0, y0) jump(A, x0 + 200, y0) jump(B, x0 - 110, y0)
end
local function check()  -- his turn is over: what was logged for it
	local clicks, odd = PSTF_OrderWatch()
	local last = said
	note(string.format('step %d: %d click(s), %d odd, struck %s, last "%s"', turn, clicks - clicks0, odd - odd0, tostring(struck), last))
	if clicks - clicks0 ~= 1 then return fail('the click was not seen once') end
	if turn == 1 and not struck then return fail('he never swung: nothing proved') end
	if turn == 1 and odd ~= odd0 then return fail('a plain attack is called odd') end
	if turn > 1 and not forced then return fail('the other order was never given') end
	if turn > 1 and odd == odd0 then return fail('nothing odd was logged') end
	if turn == 2 and not (last:find('another target', 1, true) and last:find('(1C001C)', 1, true)) then return fail('not the other thug') end
	if turn == 3 and not (last:find('another order', 1, true) or last:find('walked away', 1, true) or last:find('never attacked', 1, true)) then return fail('not the walk') end
	if turn == 3 then PSTF_Note('order_watch: ok') pstfTestTick = nil end
	return true
end
function pstfTestTick()
	n = n + 1
	if n == 2 then
		me = PSTF_PartyId(0)
		PSTF_SharedTurns(0)
		x0, y0 = PSTF_SpritePos(me, 1)
		place()
	elseif n == 6 then
		for _, id in ipairs({A, B}) do
			for l = 0, 7 do PSTF_EvalAs(id, 'ChangeAIScript("",' .. l .. ')', 0) end
		end
	elseif n == 12 then
		for _, id in ipairs({A, B}) do PSTF_MakeEnemy(id) PSTF_SetHp(id, 900, 900) end
	end
	if n < 14 then return end
	if n > 4000 then return fail('took too long') end
	local cur = PSTF_TbcCurrent()
	if cur == -1 then
		if n > 400 then fail('no fight') end
		return
	end
	if cur ~= was then
		if was == me and turn > 0 and not check() then return end
		if not pstfTestTick then return end
		was, at = cur, n
		if cur == me then
			PSTF_SetHp(me, 400, 400)
			turn, struck, forced, said = turn + 1, false, false, ''
			clicks0, odd0 = PSTF_OrderWatch()
			place()
		end
		return
	end
	local t = n - at
	if cur ~= me then
		if t > 5 and n % 5 == 0 then PSTF_EndTurn() end
		return
	end
	if t == 20 then PSTF_CenterAt(x0, y0) end
	if t == 30 then
		local x, y = PSTF_ObjectPoint(A)
		PSTF_Input(string.format('world %d %d; wait 400; click 1', math.floor(x), math.floor(y)))
	end
	local clicks, odd, last = PSTF_OrderWatch()
	if odd > odd0 and not said:find(last, 1, true) then said = said .. last .. ' | ' end
	if clicks > clicks0 and turn > 1 and not forced then
		forced = true
		if turn == 2 then PSTF_EvalAs(me, 'Attack(NearestEnemyOf(Myself))', 1)
		else PSTF_EvalAs(me, string.format('MoveToPoint([%d.%d])', math.floor(x0), math.floor(y0 - 200)), 1) end
	end
	local _, swung = PSTF_TbcAttacks()
	if swung > 0 then struck = true end
	if t > 200 and n % 10 == 0 then PSTF_PlayerEndTurn() end
	if t > 600 then fail('his turn hangs') end
end
