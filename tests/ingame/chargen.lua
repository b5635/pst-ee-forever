-- SPDX-License-Identifier: GPL-2.0-or-later
-- Character maker ([mp] character_maker): opens the panel from the options screen with real clicks, makes a tiefling
-- fighter, checks she joins with the chosen name, face, race and abilities, looks at her record sheet and inventory, saves,
-- takes her out and makes a second, different one (the engine must read the rewritten creature file, not a kept copy).
-- Run (the ini with [mp] enabled=1 and [party] enabled=0):
--   tools\with_ini.ps1 -Set 'mp.enabled=1','party.enabled=0' -Run { tools\launch.ps1 -Save 000000126 -Lua tests\ingame\chargen.lua
--     -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'; PSTF_SHOT_DIR='<dir>'; PSTF_SHOT_EVERY_MS='1000'}
--     -Until 'chargen: ok|TEST FAIL' -Close }
-- mp.character_maker=0 fails it at the first step: the toggle check.
local step, t, bad = 1, 0, false
local first, sw, sh
local function fail(s) bad = true; PSTF_Note('chargen: TEST FAIL ' .. s) end
local function check(ok, s) if not ok and not bad then fail(s) end return ok end
local function stats(id) return PSTF_Stat(id, 36, 40, 41, 38, 39, 42) end -- str dex con int wis cha (STATS.IDS)
local function click(x, y) PSTF_Input('move ' .. math.floor(x) .. ' ' .. math.floor(y) .. '; wait 60; click 1') end
local function panel(x, y) click((sw - 905) / 2 + x, (sh - 667) / 2 + y) end
local function idle() return PSTF_InputState() == 0 end
local function inParty(id) for i = 0, 7 do if PSTF_PartyId(i) == id then return i end end return nil end
local function size() local n = 0 for i = 0, 7 do if PSTF_PartyId(i) > 0 then n = n + 1 end end return n end
local function nameOf(id) local _, _, _, n, f = PSTF_CgState(id) return n, f end

local steps = {
	{ 30, function()
		sw, sh = Infinity_GetScreenSize()
		if not check(PSTF_CgState ~= nil and pstfCgOpen ~= nil, 'the character maker is not there') then return end
		check(size() == 5, 'the save has ' .. size() .. ' members, not 5')
		PSTF_Input('key escape')
	end },
	{ 60, function() click((sw - 1024) / 2 + 82, (sh - 768) / 2 + 649) end },
	{ 60, function()
		check(Infinity_IsMenuOnStack('PSTF_CHARGEN'), 'a click on New character did not open the panel')
		for _ = 1, 4 do pstfCgTurn('race', #pstfCgRaces, 1) end
		pstfCgTurn('face', #pstfCgFaces, 1)
		panel(409, 356)
	end },
	{ 60, function()
		check(pstfCg.bought[1] == 1, 'a click on + gave ' .. pstfCg.bought[1] .. ' points')
		check(pstfCgProblem() == 'points_left', 'problem ' .. pstfCgProblem())
		for a, n in ipairs({ 8, 9, 3 }) do for _ = 1, n do pstfCgRaise(a) end end
		pstfCgName = 'Kaelith Moor'
		check(pstfCgProblem() == '', 'problem ' .. pstfCgProblem())
	end },
	{ 90, function() panel(602, 599) end },
	{ 60, function()
		check(not Infinity_IsMenuOnStack('PSTF_CHARGEN'), 'the panel stayed open: ' .. pstfCg.msg)
		click((sw - 1024) / 2 + 722, (sh - 768) / 2 + 574) -- Back
	end },
	{ 240, function()
		local last, id = PSTF_CgState()
		first = id
		check(last == 'joined' and inParty(id) == 5, 'first: ' .. last .. ', slot ' .. tostring(inParty(id)))
		local n, f = nameOf(id)
		check(n == 'Kaelith Moor' and f == 'WMPANN', 'name ' .. n .. ', face ' .. f)
		check(stats(id) == '17,18,12,10,8,10', 'abilities ' .. stats(id))
		local why = PSTF_CgCreate('human_m', 1, 1, 'Seventh', 9, 9, 3, 0, 0, 0)
		check(why == 'party_full', 'a seventh member: "' .. why .. '"')
		e:GetActiveEngine():OnLeftPanelButtonClick(4)
	end },
	{ 90, function() Infinity_OnPortraitLClick(5) end },
	{ 150, function()
		local c = characters[currentID]
		PSTF_Note('chargen: sheet of ' .. tostring(currentID) .. ': ' .. tostring(c and c.name) .. ', ' .. tostring(c and c.pstPortrait))
		check(currentID == first and c.name == 'Kaelith Moor', 'record sheet shows ' .. tostring(c and c.name))
		check(PSTF_CgSheet(currentID, c.pstPortrait) == 'STPANN', 'sheet picture ' .. PSTF_CgSheet(currentID, c.pstPortrait))
		check(PSTF_CgSheet(PSTF_PartyId(0), 'STPX') == 'STPX', 'the Nameless One got another picture')
		e:GetActiveEngine():OnLeftPanelButtonClick(3)
	end },
	{ 150, function() e:GetActiveEngine():OnLeftPanelButtonClick(3) end },
	{ 90, function() PSTF_EvalAs(first, 'LeaveParty()') end },
	{ 120, function()
		check(size() == 5, 'she did not leave')
		check(PSTF_CgCreate('ghoul', 2, 6, 'Grist', 9, 9, 3, 0, 0, 0) == '', 'the second one was refused')
	end },
	{ 240, function()
		local last, id = PSTF_CgState()
		local n, f = nameOf(id)
		if last ~= 'joined' then PSTF_Actors(400) for i = 1, 3 do PSTF_FindActor('PFCG_', i) end end
		check(last == 'joined' and id ~= first and inParty(id) == 5, 'second: ' .. last)
		check(n == 'Grist' and f == 'WMPVHA', 'second: name ' .. n .. ', face ' .. f)
		check(stats(id) == '19,18,13,9,8,8', 'second: abilities ' .. stats(id))
		check(nameOf(first) == 'Kaelith Moor', 'the first one lost its name')
	end },
	{ 90, function() if not bad then PSTF_Note('chargen: ok') end end },
}
function pstfDlgTest()
	if bad or not steps[step] then return end
	t = t + 1
	if t < steps[step][1] then return end
	t = 0
	local f = steps[step][2]
	step = step + 1
	local ok, err = pcall(f)
	if not ok then fail('step ' .. (step - 1) .. ': ' .. tostring(err)) else PSTF_Note('chargen: step ' .. (step - 1)) end
end
PSTF_Note('chargen: go')
