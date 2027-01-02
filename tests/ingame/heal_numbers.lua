-- SPDX-License-Identifier: GPL-2.0-or-later
-- Healing shows its number over everybody, not only over the party ([tbc] combat_text). The engine posts "Heal N" for EA 2 alone.
-- A thug hurt to 10 of 60 hit points uses Bandages, a Blood Clot Charm and a Heart Charm; each "+N" over it must be what it
-- gained. Then a party member is healed once: one number, the engine's, not two.
-- Needs a foe the party can see. Shots with the menus: PSTF_SHOT_DIR.
--   tools\itest.ps1 -Save 000000126 -Lua tests\ingame\heal_numbers.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'heal_numbers: ok|TEST FAIL' -Timeout 200
-- Prefix pstfHealOff = true: combat_text off, no number may show (the engine's own way).
local n, foe, me, step, at, gained, told, seen = 0, -1, -1, 0, 0, 0, 0, {}
local ITEMS = {'BANDAGE', 'CLOTCHRM', 'HEARCHRM'}
local function note(m) PSTF_Note('heal_numbers: ' .. m) end
local function fail(m) PSTF_Note('TEST FAIL: heal_numbers: ' .. m) pstfTestTick = nil end
local function numbers(id) -- new heal lines over id since the last look
	local sum, count = 0, 0
	for i = 1, 24 do
		local on, _, _, _, _, k, _, t, _, _, _, _, _, _, _, who, slot, t0 = PSTF_CombatText(i)
		if on == 1 and k == 4 and who == id then
			local key = t0 .. '|' .. t .. '|' .. i
			if not seen[t0 .. t] then seen[t0 .. t] = key sum = sum + tonumber((string.gsub(t, '%+', ''))) count = count + 1 end
		end
	end
	return sum, count
end
local hp, count = 0, 0
local function hpOf(id) return (select(3, PSTF_Stats(id))) end
function pstfTestTick()
	n = n + 1
	if n == 2 then
		if pstfHealOff then PSTF_OptSet('tbc.combat_text', 0) end
		me = PSTF_PartyId(0)
		foe = PSTF_MakeEnemyNearest()
		if not foe or foe == -1 then return fail('no foe') end
		PSTF_EvalAs(foe, 'ChangeAIScript("",0)', 1)
		PSTF_EvalAs(foe, 'ClearActions(Myself)', 1)
		for i = 0, 8 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_EvalAs(p, 'ChangeAIScript("",0)', 1) end end
		note('foe ' .. foe .. ', party sees it: ' .. tostring(PSTF_Seen(foe)))
	end
	if n < 40 then return end
	local s, c = 0, 0
	if step > 0 then s, c = numbers(step <= #ITEMS and foe or me) told = told + s count = count + c end
	if step == 0 or n - at > 150 then
		if step > 0 then
			local id = step <= #ITEMS and foe or me
			local now = hpOf(id)
			gained = now - hp
			note(string.format('%s: hp %d > %d, numbers +%d in %d line(s)', ITEMS[step] or 'party', hp, now, told, count))
			if gained <= 0 then return fail('nobody was healed: nothing proved') end
			if pstfHealOff then if count > 0 and step <= #ITEMS then return fail('a number with combat_text off') end
			elseif told ~= gained or count ~= 1 then return fail('the number is not what was healed') end
		end
		step = step + 1
		if step > #ITEMS + 1 then
			if pstfHealOff then PSTF_OptSet('tbc.combat_text', 1) end
			note('ok') pstfTestTick = nil return
		end
		at, told, count = n, 0, 0
		if step <= #ITEMS then
			PSTF_SetHp(foe, 10, 60) hp = 10
			PSTF_EvalAs(foe, 'GiveItemCreate("' .. ITEMS[step] .. '",Myself,1,0,0)', 1)
		else
			PSTF_SetHp(me, 10, 60) hp = 10
			PSTF_StatusFxApply(me, 17, 7, 0, 0)
		end
	elseif n - at == 15 and step <= #ITEMS then
		PSTF_EvalAs(foe, 'UseItem("' .. ITEMS[step] .. '",Myself)', 1)
	end
end
