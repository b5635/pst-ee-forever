-- SPDX-License-Identifier: GPL-2.0-or-later
-- Turns follow the turn order cards, and a buff cast on oneself says its name once (all-spells save 000000990).
-- 1. Two rounds of a fight, every party turn ended by the test: each turn belongs to somebody further right in the row
--    (PSTF_FightId = the cards) than the turn before it, also from one party member to the next.
-- 2. The Nameless One casts Armor (SPWI102) on himself in his first turn: the cast's line "Armor" shows, the buff is
--    on him, and no second line (a status that starts, kind 5) comes up over him.
--   tools\launch.ps1 -Save 000000990 -Lua tests\ingame\turn_order.lua -Env @{PSTF_TEST_TICK='1'} -Until 'turn_order: ok|TEST FAIL' -Close -Timeout 200
local n, foe, tno = 0, 0x180018, -1
local last, lastRound, turns, handed = -1, 0, 0, 0
local cast, said, buffed, wait = nil, false, false, 0
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) pstfTestTick = nil end
local function place(id)
	for i = 1, 40 do
		local o = PSTF_FightId(i)
		if o == -1 then return nil end
		if o == id then return i end
	end
end
local function inParty(id)
	for s = 0, 7 do if PSTF_PartyId(s) == id then return true end end
	return false
end
local function watchArmor()
	for i = 1, 24 do
		local on, _, _, _, _, k, _, t, _, _, _, _, _, _, _, id = PSTF_CombatText(i)
		if on == 1 and id == tno then
			if k == 0 and t == 'Armor' then said = true end
			if k == 5 then return fail('a second line over him when the buff started: "' .. tostring(t) .. '"') end
		end
	end
	local _, list = PSTF_Status(tno, 1)
	if string.find(tostring(list), 'SPWI102') then buffed = true end
end
function pstfTestTick()
	n = n + 1
	if n == 3 then
		tno = PSTF_PartyId(0)
		PSTF_Unapply(tno, 'SPWI102')
		PSTF_MakeEnemy(foe)
		PSTF_SetHp(foe, 1000, 1000)
		return
	end
	if n < 5 then return end
	if n > 5000 then return fail('no end: ' .. turns .. ' turns, buffed ' .. tostring(buffed)) end
	for s = 0, 7 do
		local p = PSTF_PartyId(s)
		if p ~= -1 then PSTF_SetHp(p, 400, 400) end
	end
	if cast then
		watchArmor()
		if not pstfTestTick then return end
	end
	local id, round, party, _, acting = PSTF_TbcCurrent()
	if id == -1 then return end
	if id ~= last then
		if last ~= -1 and round == lastRound then
			local a, b = place(last), place(id)
			if a and b and b <= a then return fail(string.format('round %d: card %d acted after card %d', round, b, a)) end
			if inParty(last) and inParty(id) then handed = handed + 1 end
		end
		PSTF_Note(string.format('turn_order: round %d, card %s acts (%s)', round, tostring(place(id)), inParty(id) and 'party' or 'foe'))
		last, lastRound, turns, wait = id, round, turns + 1, 0
	end
	if round >= 3 then
		if not said then return fail('no "Armor" line for the cast') end
		if not buffed then return fail('Armor is not on him') end
		if handed < 2 then return fail('no party member followed another: nothing tested') end
		PSTF_Note(string.format('turn_order: ok (%d turns, %d from one party member to the next; Armor said once)', turns, handed))
		pstfTestTick = nil
		return
	end
	wait = wait + 1
	if not party then return end
	if id == tno and not cast then
		cast = n
		PSTF_EvalAs(tno, 'SpellNoDec(Myself,2102)')
		return
	end
	if id == tno and n - cast < 150 then return end  -- the buff lands and its line would show
	if wait > 5 and not acting and wait % 10 == 0 then PSTF_EndTurn() end
end
