-- SPDX-License-Identifier: GPL-2.0-or-later
-- A Diablo hero (character maker): goes through the creation screen with real clicks, makes a chaotic neutral fighter, checks
-- name, face, alignment, abilities, starting items, then changes weapon and sees the animation set follow, casts and
-- walks. Needs the art in <game>\pst_forever\assets\chargen (tools\deploy.ps1 copies it where it was made).
-- Run: tools\with_ini.ps1 -Set 'mp.enabled=1','party.enabled=0','dev.starting_gear=1' -Run { tools\launch.ps1 -Save 000000126 -Lua tests\ingame\hero.lua
--   -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'; PSTF_SHOT_DIR='<dir>'; PSTF_SHOT_EVERY_MS='700'} -Until 'hero: ok|TEST FAIL' -Close }
-- Which hero: the line "pstfHero = 'warlock'" in front of the file; the Barbarian without it (tools\mp\test_heroes.ps1 runs all eight).
local H = ({ amazon = { 'A', 'AMZ', 9, 1 }, assassin = { 'S', 'ASN', 10, 1 }, barbarian = { 'B', 'BRB', 11 }, druid = { 'D', 'DRU', 12 },
	necromancer = { 'N', 'NEC', 13 }, paladin = { 'P', 'PAL', 14 }, sorceress = { 'C', 'SOR', 15, 1 }, warlock = { 'W', 'WRL', 16 } })[pstfHero or 'barbarian']
H = { id = pstfHero or 'barbarian', letter = H[1], code = H[2], face = H[3], voice = H[4] and 7 or 4, says = H[4] and 'FEMALE2' or 'MALE4' }
local step, t, bad, id, sw, sh, row = 1, 0, false, nil, nil, nil, nil
local function fail(s) if not bad then bad = true PSTF_Note('hero: TEST FAIL ' .. s) end end
local function check(ok, s) if not ok then fail(s) end return ok end
local function click(x, y) PSTF_Input('move ' .. math.floor(x) .. ' ' .. math.floor(y) .. '; wait 60; click 1') end
-- the screens (chargen_screens.h), by real clicks: w, h = the screen's size
local function on(w, h, x, y) click((sw - w) / 2 + x, (sh - h) / 2 + y) end
local function hub(i) on(1024, 768, 213, 195 + (i - 1) * 42) end
local function list(i) on(860, 708, 196, 132 + (i - 1) * 40) end
local function listDone() on(860, 708, 543, 655) end
local function plus(i) on(860, 708, 344, 132 + (i - 1) * 50) end
local function accept() on(1024, 768, 633, 712) end
local function body() local i, b = PSTF_CgItems(id) return b, i end
local function wants(b, why) local is, items = body() PSTF_Note('hero: ' .. why .. ': ' .. is .. ' ' .. items) check(is == b, why .. ': set ' .. is .. ', not ' .. b) end
-- one of the voice's lines playing now
function heard(voice)
	for c in string.gmatch('BCDLMEFGHIJKST123456789XY', '.') do if PSTF_SoundCopies(voice .. c) > 0 then return voice .. c end end
end
local function act(s) PSTF_EvalAs(id, s) end
local steps = {
	{ 30, function()
		sw, sh = Infinity_GetScreenSize()
		if not check(pstfCgOpen ~= nil, 'the character maker is not there') then return end
		for i, r in ipairs(pstfCgRaces) do if r.id == H.id then row = i end end
		check(row, 'the ' .. H.id .. ' is not offered')
		PSTF_Input('key escape')
	end },
	{ 60, function() click((sw - 1024) / 2 + 82, (sh - 768) / 2 + 649) end },
	{ 60, function() check(Infinity_IsMenuOnStack('PSTF_CHARGEN'), 'a click on New character did not open the screen') hub(1) end },
	{ 50, function() for c = 1, 4 do check(pstfCgRowOk(c), 'class ' .. c .. ' is not offered') end list(4) end },
	{ 50, function() check(pstfCg.cls == 4, 'a click on Priest picked ' .. pstfCg.cls) list(1) end },
	{ 50, function() check(pstfCg.cls == 1, 'a click on Fighter picked ' .. pstfCg.cls) listDone() end },
	{ 50, function() hub(2) end },
	{ 50, function() list(6) end }, -- chaotic neutral
	{ 50, function() check(pstfCg.align == 6, 'alignment ' .. pstfCg.align) listDone() end },
	{ 50, function() hub(3) end },
	{ 50, function() pstfCg.bought, pstfCg.roll = {0, 0, 0, 0, 0, 0}, 75 plus(1) end }, -- the roll itself: chargen_screens.lua
	{ 50, function()
		check(pstfCg.bought[1] == 1, 'a click on + gave ' .. pstfCg.bought[1])
		for a, n in ipairs({ 8, 3, 9 }) do for _ = 1, n do pstfCgMore(a) end end
		listDone()
	end },
	{ 50, function() hub(4) end },
	{ 50, function() plus(2) end }, -- axes
	{ 50, function()
		check(pstfCg.stars[2] == 1, 'a click on + gave ' .. pstfCg.stars[2] .. ' in axes')
		pstfCgMore(2) pstfCgMore(2)
		check(pstfCg.stars[2] == 3, 'more than three in axes')
		pstfCgMore(4) pstfCgMore(1) pstfCgMore(5) -- a fighter made at level 3 has five
		listDone()
	end },
	{ 50, function() hub(5) end },
	-- the look and the voice on one screen, Customize's
	{ 50, function() check(pstfCu.creating, 'Appearance is not the Customize screen') for _ = 1, row - 1 do pstfCuTurn(1) end end },
	{ 30, function() check(pstfCuLook().id == H.id and pstfCuLook().faceNo == H.face, 'the arrows show ' .. pstfCuLook().id) check((pstfCu.voice > 5) == (H.voice > 5), 'starts with voice ' .. pstfCu.voice) list(H.voice) end },
	{ 25, function()
		check(pstfCu.voice == H.voice, 'voice ' .. pstfCu.voice)
		check(heard(H.says), 'a click on a voice played nothing')
		listDone()
	end },
	{ 30, function() check(pstfCgRace().id == H.id and pstfCg.voice == H.voice and pstfCg.done == 5, 'kept ' .. pstfCgRace().id .. ' voice ' .. pstfCg.voice) end },
	{ 50, function() hub(6) end },
	{ 50, function() pstfCgName = 'Bul-Kathos' end },
	{ 50, function() on(460, 270, 328, 211) end },
	{ 60, function() check(pstfCgReady(), 'not ready: ' .. pstfCgProblem()) accept() end },
	{ 60, function()
		check(not Infinity_IsMenuOnStack('PSTF_CHARGEN'), 'the screen stayed open: ' .. pstfCg.msg)
		click((sw - 1024) / 2 + 722, (sh - 768) / 2 + 574)
	end },
	{ 240, function()
		local last, i, _, n, f = PSTF_CgState()
		id = i
		if not check(last == 'joined' and n == 'Bul-Kathos' and f == 'WMP' .. H.code, last .. ', ' .. tostring(n) .. ', ' .. tostring(f)) then return end
		check(PSTF_Stat(id, 36, 40, 41, 38, 39, 42) == '18,12,18,9,9,9', 'abilities ' .. PSTF_Stat(id, 36, 40, 41, 38, 39, 42))
		check(PSTF_Stat(id, 89, 92, 96, 97, 115) == '1,3,0,1,0', 'weapon skills ' .. PSTF_Stat(id, 89, 92, 96, 97, 115))
		wants(H.letter .. 'LA', 'starts in leather with the axe')
		PSTF_CenterOn(id)
	end },
	{ 90, function() listen = true PSTF_ClickObject(id) end },
	{ 90, function()
		PSTF_Note('hero: a click on him says ' .. tostring(listen))
		check(type(listen) == 'string', 'a click on him: no line of his voice')
		listen = nil
		e:GetActiveEngine():OnLeftPanelButtonClick(4)
	end },
	{ 60, function() Infinity_OnPortraitLClick(5) end },
	{ 120, function()
		local c = characters[currentID]
		PSTF_Note('hero: sheet ' .. tostring(c.name) .. ' ' .. tostring(c.pstPortrait) .. ' -> ' .. PSTF_CgSheet(currentID, c.pstPortrait))
		check(Infinity_FetchString(c.race) == Infinity_FetchString(19746), 'race on the record sheet: ' .. tostring(c.race))
		check(currentID == id and PSTF_CgSheet(currentID, c.pstPortrait) == 'STP' .. H.letter .. 'LF', 'record sheet picture ' .. PSTF_CgSheet(currentID, c.pstPortrait))
		e:GetActiveEngine():OnLeftPanelButtonClick(3)
	end },
	{ 150, function() e:GetActiveEngine():OnLeftPanelButtonClick(3) end },
	-- { frames at most, action, the set it must lead to, why }
	{ 400, 'SelectWeaponAbility(36,0)', H.letter .. 'LD', 'the second weapon' },
	{ 400, 'SelectWeaponAbility(37,0)', H.letter .. 'LH', 'the third weapon' },
	{ 400, 'SelectWeaponAbility(38,0)', H.letter .. 'LC', 'the fourth weapon' },
	{ 400, 'SelectWeaponAbility(35,0)', H.letter .. 'LA', 'the first weapon' },
	{ 60, function() e:GetActiveEngine():OnLeftPanelButtonClick(3) end },
	{ 150, function() e:GetActiveEngine():OnLeftPanelButtonClick(3) end },
	{ 60, function() if not bad then PSTF_Note('hero: ok') end end },
}
function pstfDlgTest()
	if bad or not steps[step] then return end
	if listen == true then listen = heard(H.says) or true end
	t = t + 1
	local s = steps[step]
	if s[3] then
		if t == 60 then act(s[2]) end
		local on = t > 60 and body():sub(1, #s[3]) == s[3]
		if on or t == s[1] then
			wants(on and body() or s[3], s[4])
			step, t = step + 1, 0
		end
		return
	end
	if t < s[1] then return end
	t = 0
	step = step + 1
	local ok, err = pcall(steps[step - 1][2])
	if not ok then fail('step ' .. (step - 1) .. ': ' .. tostring(err)) else PSTF_Note('hero: step ' .. (step - 1)) end
end
PSTF_Note('hero: go')
