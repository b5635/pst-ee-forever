-- SPDX-License-Identifier: GPL-2.0-or-later
-- A Diablo hero bleeds: a thug's real blows on him must be FLESH (blood), not the sparks of the creature whose animation id has the same
-- low byte (the assassin was a METAL drone, the necromancer with a hammer Nordom). Then every hero's five weapon sets by PSTF_GoreHit.
-- Run: tools\mp\test_heroes.ps1 -Only assassin -Tests hero_blood
local FACE = { amazon = 9, assassin = 10, barbarian = 11, druid = 12, necromancer = 13, paladin = 14, sorceress = 15, warlock = 16 }
local FIRST = { amazon = 0x300, assassin = 0x310, barbarian = 0x200, druid = 0x320, necromancer = 0x330, paladin = 0x340, sorceress = 0x350,
	warlock = 0x360 }
local hero = pstfHero or 'assassin'
local t, id, foe, before, over = 0, nil, nil, 0, false
local function say(s) PSTF_Note('hero_blood: ' .. s) end
local function fail(s) if not over then over = true say('TEST FAIL ' .. s) end end
function pstfDlgTest()
	if over then return end
	t = t + 1
	if t == 40 then
		local why = PSTF_CgCreate(hero, 1, FACE[hero], 'Bul-Kathos', 9, 3, 9, 0, 0, 0, 0, 6, 1, 2, 0, 2, 0, 4)
		if why ~= '' then fail('refused: ' .. why) end
	elseif t == 300 then
		local how
		how, id = PSTF_CgState()
		if how ~= 'joined' then return fail(how) end
		PSTF_SetHp(id, 300, 300)
		foe = PSTF_MakeEnemyNearest(id)
		PSTF_EvalAs(id, 'JumpToPoint([1700.1950])', 1)
		PSTF_SetHp(foe, 300, 300)
		PSTF_EvalAs(foe, 'ChangeStat(Myself,THAC0,-10,SET)', 1)
	elseif t == 400 then
		before = select(4, PSTF_GoreState())
	end
	if t <= 400 then return end
	-- nobody else is hit here: only this thug is hostile, and he is told whom to attack
	local _, _, _, events, _, _, _, mat = PSTF_GoreState()
	if events > before then
		say('a real blow on the ' .. hero .. ': ' .. mat)
		if mat ~= 'FLESH' then return fail('a real blow gave ' .. mat) end
		local bad = ''
		for name, first in pairs(FIRST) do
			for i = 0, 4 do
				local m = PSTF_GoreHit(id, 2, 0, 0xF000 + first + i)
				if m ~= 'FLESH' then bad = bad .. ' ' .. name .. '+' .. i .. '=' .. m end
			end
		end
		if bad ~= '' then return fail('not blood:' .. bad) end
		say('ok')
		over = true
	elseif t > 3000 then
		fail('never took a blow')
	elseif t % 200 == 10 then
		local x, y = PSTF_SpritePos(id, 1)
		PSTF_EvalAs(foe, 'JumpToPoint([' .. math.floor(x - 40) .. '.' .. math.floor(y + 10) .. '])', 1)
		PSTF_CenterOn(id)
	elseif t % 200 == 30 then
		PSTF_EvalAs(foe, 'Attack(Player6)', 1)
	end
end
