-- SPDX-License-Identifier: GPL-2.0-or-later
-- A Diablo hero takes blows and dies: joins, a thug beats on him, the hit and death motions must show, with the hurt and dying lines of the voice chosen.
-- Fights are real time here: the character maker needs mp.enabled, which keeps turn-based combat off.
-- Run: as hero.lua, with -Until 'hero_fight: ok|TEST FAIL' -Timeout 100.
-- Which hero: the line "pstfHero = 'warlock'" in front of the file; the Barbarian without it (tools\mp\test_heroes.ps1 runs all eight).
pstfCgLevelAuto = false -- no Level Up of its own as part of the making (chargen_screens.h): this test goes on in the world
local H = ({ amazon = { 'A', 'AMZ', 9, 1 }, assassin = { 'S', 'ASN', 10, 1 }, barbarian = { 'B', 'BRB', 11 }, druid = { 'D', 'DRU', 12 },
	necromancer = { 'N', 'NEC', 13 }, paladin = { 'P', 'PAL', 14 }, sorceress = { 'C', 'SOR', 15, 1 }, warlock = { 'W', 'WRL', 16 } })[pstfHero or 'barbarian']
H = { id = pstfHero or 'barbarian', letter = H[1], code = H[2], face = H[3], voice = H[4] and 7 or 4, says = H[4] and 'FEMALE2' or 'MALE4' }
local t, id, foe, hits, hp0, over = 0, nil, nil, 0, 0, false
local last
local seen = {}
local function say(s) PSTF_Note('hero_fight: ' .. s) end
local function fail(s) if not over then over = true say('TEST FAIL ' .. s) end end
function pstfDlgTest()
	if over then return end
	t = t + 1
	if t == 40 then
		local why = PSTF_CgCreate(H.id, 1, H.face, 'Bul-Kathos', 9, 3, 9, 0, 0, 0, 0, 8, 0, 2, 0, 2, 0, H.voice)
		if why ~= '' then fail('refused: ' .. why) end
	elseif t == 300 then
		local how
		how, id = PSTF_CgState()
		if how ~= 'joined' then return fail(how) end
		PSTF_SetHp(id, 60, 60)
		foe = PSTF_MakeEnemyNearest(id)
		PSTF_EvalAs(id, 'JumpToPoint([1700.1950])', 1)
		PSTF_SetHp(foe, 300, 300)
		PSTF_EvalAs(foe, 'ChangeStat(Myself,THAC0,-10,SET)', 1)  -- a thug with bad luck misses for the whole test
	end
	if t <= 300 then return end
	local cycle, seq = PSTF_AnimProbe(id):match('^%S+ (%S+) %S+ (%S+)')
	local now = tostring(seq) .. ' cycle ' .. tostring(cycle)
	if now ~= last then last = now seen[seq] = true say('t ' .. t .. ' sequence ' .. now) end
	if t < 1500 and t % 200 == 110 then
		local x, y = PSTF_SpritePos(id, 1)
		PSTF_EvalAs(foe, 'JumpToPoint([' .. math.floor(x - 40) .. '.' .. math.floor(y + 10) .. '])', 1)
		PSTF_CenterOn(id)
	elseif t < 1500 and t % 200 == 130 then
		PSTF_EvalAs(foe, 'Attack(Player6)', 1)
	elseif t == 1500 then
		PSTF_EvalAs(id, 'Kill(Myself)', 1)
	elseif t == 2100 then
		-- lin CGameAnimationTypePlanescapeCharacter::SetSequence: 4 = hit, 5 = dies
		if not seen['4'] then return fail('never took a blow') end
		if not seen['5'] then return fail('never died') end
		local _, _, _, cries, file = PSTF_CgItems(id)
		say('cries ' .. tostring(cries) .. ', last ' .. tostring(file))
		if cries < 2 or file ~= H.says .. 'M' then return fail('his own voice did not cry out') end
		say('ok')
		over = true
	end
end
