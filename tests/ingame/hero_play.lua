-- SPDX-License-Identifier: GPL-2.0-or-later
-- A Diablo hero (character maker) out in the world: walks, runs, swings each weapon at a thug, casts, is hit, is knocked down.
-- Each must play its own picture sequence, and the spoken lines must come with an order.
-- Run as hero.lua, with -Until 'hero_play: ok|TEST FAIL'.
-- Which hero: the line "pstfHero = 'warlock'" in front of the file; the Barbarian without it (tools\mp\test_heroes.ps1 runs all eight).
pstfCgLevelAuto = false -- no Level Up of its own as part of the making (chargen_screens.h): this test goes on in the world
local H = ({ amazon = { 'A', 'AMZ', 9, 1 }, assassin = { 'S', 'ASN', 10, 1 }, barbarian = { 'B', 'BRB', 11 }, druid = { 'D', 'DRU', 12 },
	necromancer = { 'N', 'NEC', 13 }, paladin = { 'P', 'PAL', 14 }, sorceress = { 'C', 'SOR', 15, 1 }, warlock = { 'W', 'WRL', 16 } })[pstfHero or 'barbarian']
H = { id = pstfHero or 'barbarian', letter = H[1], code = H[2], face = H[3], voice = H[4] and 7 or 4, says = H[4] and 'FEMALE2' or 'MALE4' }
local step, t, bad, id, foe, seen, x0, y0 = 1, 0, false, nil, nil, {}, 0, 0
local function fail(s) if not bad then bad = true PSTF_Note('hero_play: TEST FAIL ' .. s) end end
local function act(s) PSTF_EvalAs(id, s, 1) end
local function body() return (select(2, PSTF_CgItems(id))) end
local function heard()
	for c in string.gmatch('BCDLMEFGHIJKST123456789XY', '.') do if PSTF_SoundCopies(H.says .. c) > 0 then return true end end
	return false
end
-- the thug beside him, and the camera on him
local function stay()
	local x, y = PSTF_SpritePos(id, 1)
	PSTF_EvalAs(foe, 'JumpToPoint([' .. math.floor(x - 40) .. '.' .. math.floor(y + 10) .. '])', 1)
	PSTF_CenterOn(id)
end
-- { frames at most, name, start, done(): what must be seen }
local function swing(slot, set)
	-- one attack a round (6 s): the frames must outlast the round the last weapon's swing began, at 144 frames a second too
	return { 2700, 'swing ' .. set, function()
		PSTF_SetHp(foe, 500, 500) PSTF_SetHp(id, 200, 200)
		act('SelectWeaponAbility(' .. slot .. ',0)')
	end, function()
		if t % 240 == 40 then stay() end
		if t % 240 == 60 then act('Attack(NearestEnemyOf(Myself))') end
		if body() ~= set then seen.attack = nil end
		return t > 60 and body() == set and seen.attack
	end }
end
local steps = {
	{ 300, 'join', function()
		local why = PSTF_CgCreate(H.id, 1, H.face, 'Bul-Kathos', 9, 3, 9, 0, 0, 0, 0, 8, 0, 2, 0, 2, 0, H.voice)
		if why ~= '' then fail('refused: ' .. why) end
	end, function()
		local last, i = PSTF_CgState()
		id = i
		return last == 'joined' and body() == H.letter .. 'LA'
	end },
	{ 300, 'voice', function() PSTF_CenterOn(id) PSTF_ClickObject(id) end, heard },
	{ 600, 'walk', function() x0, y0 = PSTF_SpritePos(id, 1) act('MoveToPoint([' .. math.floor(x0 - 150) .. '.' .. math.floor(y0 + 60) .. '])') end, function()
		local x, y = PSTF_SpritePos(id, 1)
		return math.abs(x - x0) + math.abs(y - y0) > 90
	end },
	{ 900, 'foe', function() foe = PSTF_MakeEnemyNearest(id) end, function()
		return t > 60
	end },
	swing(35, H.letter .. 'LA'), swing(36, H.letter .. 'LD'), swing(37, H.letter .. 'LH'), swing(38, H.letter .. 'LC'), swing(10, H.letter .. 'LF'),
	{ 600, 'cast', function() PSTF_SetHp(foe, 0) PSTF_CenterOn(id) act('ForceSpell(Myself,1101)') end, function()
		-- a made character chants; a short cast has BG2's one chant for everybody (hero_class.lua checks the voices of men and women)
		local v = { PSTF_CastChants(-1, 1) }
		return seen.cast and tostring(v[#v]):find(string.format('%X SPPR101 PFCHSP', id), 1, true) ~= nil
	end },
	{ 60, 'end', function() end, function() return t > 30 end },
}
local ANIM = { [0] = 'attack', [11] = 'attack', [12] = 'attack', [13] = 'attack', [8] = 'attack', [2] = 'cast', [3] = 'cast', [32] = 'cast' }
local last
function pstfDlgTest()
	if bad or not steps[step] then return end
	if t == 0 then
		seen = {}
		local ok, err = pcall(steps[step][3])
		if not ok then return fail(steps[step][2] .. ': ' .. tostring(err)) end
	end
	t = t + 1
	if id and id ~= -1 then
		local cycle, seq = PSTF_AnimProbe(id):match('^%S+ (%S+) %S+ (%S+)')
		seq = tonumber(seq)
		if ANIM[seq] then seen[ANIM[seq]] = true end
		local now = steps[step][2] .. ' ' .. tostring(seq)
		if now ~= last then last = now PSTF_Note('hero_play: ' .. now .. ' cycle ' .. tostring(cycle) .. ' set ' .. body()) end
	end
	local ok, done = pcall(steps[step][4])
	if not ok then return fail(steps[step][2] .. ': ' .. tostring(done)) end
	if done then
		PSTF_Note('hero_play: ' .. steps[step][2] .. ' done')
		step, t = step + 1, 0
		if not steps[step] then PSTF_Note('hero_play: ok') end
	elseif t >= steps[step][1] then
		fail(steps[step][2] .. ': not seen in ' .. t .. ' frames, set ' .. body())
	end
end
PSTF_Note('hero_play: go')
