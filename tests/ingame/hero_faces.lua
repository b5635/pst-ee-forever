-- SPDX-License-Identifier: GPL-2.0-or-later
-- The bar face of a Diablo hero in each state it has a picture for: well, hurt, poisoned, held, asleep. Checks the state is on, then takes
-- three pictures of it: face_<state>_<n>.bmp in the folder pstfShots (tools\mp\test_heroes.ps1 -Tests hero_faces sets it). Look at them.
-- Run: as hero.lua, with -Until 'hero_faces: ok|TEST FAIL' -Timeout 100.
pstfCgLevelAuto = false -- no Level Up of its own as part of the making (chargen_screens.h): this test goes on in the world
local H = ({ amazon = { 'A', 'AMZ', 9, 1 }, assassin = { 'S', 'ASN', 10, 1 }, barbarian = { 'B', 'BRB', 11 }, druid = { 'D', 'DRU', 12 },
	necromancer = { 'N', 'NEC', 13 }, paladin = { 'P', 'PAL', 14 }, sorceress = { 'C', 'SOR', 15, 1 }, warlock = { 'W', 'WRL', 16 } })[pstfHero or 'barbarian']
H = { id = pstfHero or 'barbarian', letter = H[1], code = H[2], face = H[3], voice = H[4] and 7 or 4, says = H[4] and 'FEMALE2' or 'MALE4' }
local t, id, over = 0, nil, false
local function say(s) PSTF_Note('hero_faces: ' .. s) end
local function fail(s) if not over then over = true say('TEST FAIL ' .. s) end end
-- STATE.IDS: 0x1 asleep, 0x20 helpless, 0x4000 poisoned. Each state ends before the next one starts.
local states = {
	{ 'well', function() end, 0 },
	{ 'hurt', function() PSTF_SetHp(id, 8, 60) end, 0 },
	{ 'poisoned', function() PSTF_SetHp(id, 60, 60) PSTF_StatusFxApply(id, 25, 1, 2, 9) end, 0x4000 },
	{ 'held', function() PSTF_SetHp(id, 60, 60) PSTF_StatusFxApply(id, 109, 0, 2, 9) end, 0x20 },
	{ 'asleep', function() PSTF_StatusFxApply(id, 39, 0, 0, 9) end, 0x20 },
}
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
	end
	if t <= 300 then return end
	local n, at = math.floor((t - 301) / 1100) + 1, (t - 301) % 1100
	local s = states[n]
	if not s then over = true return say('ok') end
	if at == 20 then s[2]()
	elseif at == 140 or at == 190 or at == 240 then
		local st = tonumber((PSTF_State(id))) or 0
		say(s[1] .. ': state ' .. st)
		if s[3] ~= 0 and math.floor(st / s[3]) % 2 ~= 1 then return fail(s[1] .. ' is not on') end
		if pstfShots then PSTF_Shot(pstfShots .. '/face_' .. s[1] .. '_' .. math.floor((at - 90) / 50) .. '.bmp', 1) end
	end
end
