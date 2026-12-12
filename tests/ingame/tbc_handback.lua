-- SPDX-License-Identifier: GPL-2.0-or-later
-- Switching to real time mid-fight ([tbc] handback_attack, Hive save 000000126, party AI on). A creature whose
-- script never attacks by itself (a thug with every script slot cleared: like a script that attacks only once, on a
-- trigger) fights only because each turn's nudge orders it to, and each turn end clears that order. Then:
--   1. handback_attack=0 (the toggle check, the old behaviour): after the switch it stands idle for 150 ticks;
--   2. back to turn-based, a new fight; handback_attack=1: after the switch it is ordered to attack at once
--      (PSTF_HandBack: an order) and swings at the party (attack sequence) within 150 ticks.
--   tools\launch.ps1 -Save 000000126 -Lua tests\ingame\tbc_handback.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'} -Until 'tbc_handback: ok|TEST FAIL' -Close -Timeout 400
local thug = 0x180018
local f, step, at, start, turns, swung, idle = 0, 0, 0, nil, 0, false, 0
local wasThug, lastAct = false, -2
local function mode() return (PSTF_CombatMode()) end
local function fail(m)
	PSTF_HandBack(1)
	PSTF_CombatMode(start or 1, 'tbc_handback test: put back')
	PSTF_Note('TEST FAIL: tbc_handback: ' .. m)
	pstfTestTick = nil
end
local function keepAlive()
	local _, _, h = PSTF_SpritePos(thug, 1)
	if h and h > 0 and h < 40 then PSTF_SetHp(thug, 90) end
	for s = 0, 7 do
		local p = PSTF_PartyId(s)
		if p and p ~= -1 then local _, _, ph = PSTF_SpritePos(p, 1) if ph and ph > 0 and ph < 20 then PSTF_SetHp(p, 40) end end
	end
end
local function action() return tonumber((PSTF_Action(thug, 1))) or -1 end
local function attackAnim() local seq = tostring(PSTF_AnimProbe(thug)):match("(-?%d+)%s*$") return tonumber(seq) == 0 end  -- "run cycle frame sequence"
-- the thug's turn came and went in the running fight: switch to real time now (its order is cleared)
local function afterThugTurn(cur)
	if cur == thug then wasThug = true return false end
	if wasThug and cur ~= -1 then wasThug = false turns = turns + 1 return true end
	return false
end
function pstfTestTick()
	f = f + 1
	if f == 2 then
		start = mode():match('^1 ') and 1 or 0
		if start == 0 then PSTF_CombatMode(1, 'tbc_handback test') end
		local x, y = PSTF_SpritePos(PSTF_PartyId(0), 1)
		PSTF_EvalAs(thug, string.format('JumpToPoint([%d.%d])', math.floor(x + 30), math.floor(y)), 1)
		return
	end
	-- after the jump (a take-over replaces the queue): every script slot cleared
	if f == 4 then for _, lvl in ipairs({0, 1, 2, 3, 4, 5, 6, 7}) do PSTF_EvalAs(thug, string.format('ChangeAIScript("",%d)', lvl), 0) end return end
	if f == 12 then PSTF_MakeEnemy(thug) return end
	if f < 14 then return end
	keepAlive()
	local cur = PSTF_TbcCurrent()
	if step == 0 or step == 10 then  -- a fight, and the thug's turn over
		if cur ~= -1 and afterThugTurn(cur) then
			local on = step == 0 and 0 or 1
			PSTF_HandBack(on)
			PSTF_Note(string.format('tbc_handback: the thug had its turn; switching to real time with handback_attack=%d', on))
			PSTF_CombatMode(0, 'tbc_handback test')
			step, at, swung, idle = step + 1, f, false, 0
		elseif f - at > 3000 then
			return fail('the thug never had a turn')
		end
		return
	end
	if step == 1 or step == 11 then
		if cur ~= -1 then return fail('a fight is running in real time') end
		if attackAnim() then swung = true end
		if action() == 0 then idle = idle + 1 end
		if action() ~= lastAct then
			lastAct = action()
			PSTF_Note(string.format('tbc_handback: +%d thug action %d (%s)', f - at, lastAct, table.concat({PSTF_Action(thug, 1)}, ' ')))
		end
		if f - at == 1 then
			local hb = PSTF_HandBack()
			PSTF_Note('tbc_handback: after the switch: ' .. hb .. ', thug action ' .. action())
			if step == 11 and not hb:match('^1 %d+ [1-9]') then return fail('no attack order at the hand-back: ' .. hb) end
			if step == 1 and not hb:match('^0 %d+ 0 ') then return fail('handback_attack=0 still ordered: ' .. hb) end
		end
		if f - at == 150 then
			PSTF_Note(string.format('tbc_handback: 150 ticks of real time: thug idle %d ticks, swung %s', idle, tostring(swung)))
			if step == 1 then
				if swung or idle < 140 then return fail('handback_attack=0: the scriptless thug did not stand (the toggle check)') end
				PSTF_HandBack(1)
				PSTF_CombatMode(1, 'tbc_handback test')
				step, at, wasThug = 10, f, false
			else
				if not swung then return fail('the thug never swung after the hand-back') end
				PSTF_CombatMode(start, 'tbc_handback test: put back')
				PSTF_Note('tbc_handback: ok')
				pstfTestTick = nil
			end
		end
	end
end
