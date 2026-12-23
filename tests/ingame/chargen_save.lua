-- SPDX-License-Identifier: GPL-2.0-or-later
-- Character maker and save games, in two runs. The first makes a character and saves the game as "PSTF chargen test"; the
-- second, started from that save, finds the same name, face and abilities in the party.
-- Run: tools\mp\test_chargen_save.ps1 (it deletes the save it made).
local f, step, at = 0, 0, 0
local function finish(m) PSTF_Note('chargen_save: ' .. m) pstfDlgTest = nil end
local function look(id)
	local _, _, _, name, face = PSTF_CgState(id)
	return name .. '|' .. face .. '|' .. PSTF_Stat(id, 36, 38, 39, 40, 41, 42)
end
local WANT = 'Kaelith Moor|WMPANN|'
function pstfDlgTest()
	f = f + 1
	if f < 40 then return end
	if step == 0 then
		local id = PSTF_PartyId(5)
		if id and id ~= -1 then
			local got = look(id)
			PSTF_Note('chargen_save: loaded ' .. got)
			return finish(got:sub(1, #WANT) == WANT and 'reload ok' or 'TEST FAIL after the load: ' .. got)
		end
		local why = PSTF_CgCreate('tiefling_f', 1, 2, 'Kaelith Moor', 9, 9, 3, 0, 0, 0)
		if why ~= '' then return finish('TEST FAIL refused: ' .. why) end
		step, at = 1, f
	elseif step == 1 and f - at == 90 then
		local last, id = PSTF_CgState()
		if last ~= 'joined' then return finish('TEST FAIL ' .. last) end
		PSTF_Note('chargen_save: saving ' .. look(id))
		e:GetActiveEngine():OnLeftPanelButtonClick(7)
		step, at = 2, f
	elseif step == 2 and f - at == 60 then
		optionsScreen:SaveGame(0)
		step, at = 3, f
	elseif step == 3 and f - at == 90 then
		saveScreen:SaveGame(#gameSaves.files, 'PSTF chargen test')
		step, at = 4, f
	elseif step == 4 and f - at == 300 then
		finish('save ok')
	end
end
