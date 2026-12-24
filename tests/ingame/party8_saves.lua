-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test: the load and save lists show all nine portraits of a 9-member save (save 000000201): the row's
-- portraits 6 to 8 (save_portraits.cpp) are there, a save with a smaller party has none, and both lists hold the extra
-- items. The 9-member row is put first, for the shots (PSTF_SHOT_DIR).
-- Run: tools\launch.ps1 -Save 000000201 -Lua tests\ingame\party8_saves.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1';
--      PSTF_SHOT_DIR='<dir>'; PSTF_SHOT_EVERY_MS='700'} -Until 'party8_saves: ok|TEST FAIL' -Close
local f, step, at = 0, 0, 0
local function fail(m) PSTF_Note('TEST FAIL: party8_saves: ' .. m) pstfDlgTest = nil end

local function check(what)
	local files = gameSaves and gameSaves.files
	if not files or #files == 0 then return 'the ' .. what .. ' list is empty' end
	local big, small
	for i, r in ipairs(files) do
		if r.hasPortrait6 == nil or r.hasPortrait7 == nil or r.hasPortrait8 == nil or not r.portrait6 then return what .. ' row ' .. i .. ' has no field for the 7th portrait' end
		if tostring(r.fileName):find('000000201', 1, true) then big = i end
		if r.hasPortrait5 == 0 and r.hasPortrait6 ~= 0 then return what .. ' row ' .. i .. ' has a 7th portrait but no 6th' end
		if r.hasPortrait6 == 0 then small = i end
	end
	if not big then return 'save 000000201 is not in the ' .. what .. ' list' end
	local r = files[big]
	if r.hasPortrait6 ~= 1 or r.hasPortrait7 ~= 1 or r.hasPortrait8 ~= 1 then return 'the 9-member save shows no 7th, 8th or 9th portrait' end
	if r.portrait6 == r.portrait7 or r.portrait7 == r.portrait8 then return 'two of the portraits 7 to 9 are the same picture' end
	if not small then return 'no smaller save to compare with' end
	PSTF_Note(string.format('party8_saves: %s list: %d rows, row %d has nine portraits, row %d does not', what, #files, big, small))
	table.remove(files, big)
	table.insert(files, 1, r)
end

function pstfDlgTest()
	f = f + 1
	if f < 40 then return end
	if step == 0 then
		e:GetActiveEngine():OnLeftPanelButtonClick(7)
		step, at = 1, f
	elseif step == 1 and f - at == 60 then
		optionsScreen:SaveGame(0)
		step, at = 2, f
	elseif step == 2 and f - at == 90 then
		if not Infinity_IsMenuOnStack('SAVE') then return fail('the save screen did not open') end
		local why = check('save')
		if why then return fail(why) end
		step, at = 3, f
	elseif step == 3 and f - at == 240 then  -- time for a shot
		saveScreen:OnMainCancelButtonClick()  -- back to the options screen
		step, at = 5, f
	elseif step == 5 and f - at == 60 then
		optionsScreen:LoadGame()  -- last: its Back button ends the game and goes to the main menu
		step, at = 6, f
	elseif step == 6 and f - at == 90 then
		if not Infinity_IsMenuOnStack('LOAD') then return fail('the load screen did not open') end
		local why = check('load')
		if why then return fail(why) end
		step, at = 7, f
	elseif step == 7 and f - at == 240 then
		PSTF_Note('party8_saves: ok')
		pstfDlgTest = nil
	end
end
