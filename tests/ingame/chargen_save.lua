-- SPDX-License-Identifier: GPL-2.0-or-later
-- Character maker and save games, in two runs. The first makes a character and saves the game as "PSTF chargen test"; the
-- second, started from that save, finds the same name, face and abilities in the party. The Barbarian where his art is here (with
-- the hammer in hand: his animation set must come back too), else a tiefling.
-- Run: tools\mp\test_chargen_save.ps1 (it deletes the save it made).
pstfCgLevelAuto = false -- no Level Up of its own as part of the making (chargen_screens.h): this test goes on in the world
local f, step, at = 0, 0, 0
local function finish(m) PSTF_Note('chargen_save: ' .. m) pstfDlgTest = nil end
local function look(id)
	local _, _, _, name, face = PSTF_CgState(id)
	return name .. '|' .. face .. '|' .. PSTF_Stat(id, 36, 38, 39, 40, 41, 42) .. '|' .. select(2, PSTF_CgItems(id))
end
local barb = false
for _, r in ipairs(pstfCgRaces) do if r.id == 'barbarian' then barb = true end end
local WANT = barb and 'Bul-Kathos|WMPBRB|18,9,9,12,18,9|BLH' or 'Kaelith Moor|WMPANN|'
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
		local why
		if barb then
			why = PSTF_CgCreate('barbarian', 1, 11, 'Bul-Kathos', 9, 3, 9, 0, 0, 0, 0, 8, 0, 2, 0, 2, 0, 4)
		else
			why = PSTF_CgCreate('tiefling_f', 1, 2, 'Kaelith Moor', 9, 9, 3, 0, 0, 0)
		end
		if why ~= '' then return finish('TEST FAIL refused: ' .. why) end
		step, at = 1, f
	elseif step == 1 and f - at == 90 then
		local last, id = PSTF_CgState()
		if last ~= 'joined' then return finish('TEST FAIL ' .. last) end
		step, at = 1.3, f
	elseif step == 1.3 and f - at == 200 then
		if barb then PSTF_EvalAs(select(2, PSTF_CgState()), 'SelectWeaponAbility(37,0)') end
		step, at = 1.6, f
	elseif step == 1.6 and f - at == 200 then
		PSTF_Note('chargen_save: saving ' .. look(select(2, PSTF_CgState())))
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
