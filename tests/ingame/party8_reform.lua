-- SPDX-License-Identifier: GPL-2.0-or-later
-- Reform Party with a 9-member party (save 000000201, [party] enabled): the record screen's Reform Party button opens
-- WORLD_PICKPARTY, which lists everyone but the Nameless One. The engine's menu has six slots; pick_party.h makes up to nine,
-- one per companion (the log line `party: Reform Party menu has 9 portrait slots` says so):
--   1. slots 0..7 show the eight companions' portraits, and nobody else is in the pick list;
--   2. a click on slot 7 (the eighth companion, past the engine's six) selects it for removal;
--   3. Done closes it with all nine still in the party (nothing removed).
-- Shots: PSTF_SHOT_DIR (the picker at the bottom of the screen).
--   tools\launch.ps1 -Save 000000201 -Lua tests\ingame\party8_reform.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'} -Until 'party8_reform: ok|TEST FAIL' -Close
local f, step, at = 0, 0, 0
local function fail(m) PSTF_Note('TEST FAIL: party8_reform: ' .. m) pstfDlgTest = nil end
local function count() return tonumber((PSTF_Party():match('count=(%d+)'))) or -1 end
function pstfDlgTest()
	f = f + 1
	if f < 20 then return end
	if step == 0 then
		if count() ~= 9 then return fail('the save has ' .. count() .. ' party members, not 9') end
		e:GetActiveEngine():OnLeftPanelButtonClick(4)  -- the record screen
		step, at = 1, f
		return
	end
	if step == 1 and f - at == 20 then
		reformFromRecord = 1
		characterScreen:OnReformPartyButtonClick()
		step, at = 2, f
		return
	end
	if step == 2 and f - at == 30 then
		if not Infinity_IsMenuOnStack('WORLD_PICKPARTY') then return fail('Reform Party did not open') end
		local got = {}
		for i = 0, 8 do got[#got + 1] = string.format('%d:%s', i, tostring(worldScreen:GetPickPartyPortrait(i))) end
		PSTF_Note('party8_reform: portraits ' .. table.concat(got, ' '))
		for i = 0, 7 do
			if (worldScreen:GetPickPartyPortrait(i) or '') == '' then return fail('slot ' .. i .. ' has no portrait') end
		end
		if (worldScreen:GetPickPartyPortrait(8) or '') ~= '' then return fail('a ninth portrait in the pick list with nobody waiting to join') end
		worldScreen:OnPickPartyPortraitButtonClick(7)
		step, at = 3, f
		return
	end
	if step == 3 and f - at == 10 then
		local sel, six = worldScreen:GetPickPartyRemoveCharacterId(), worldScreen:GetPickPartyCharacterId(7)
		PSTF_Note(string.format('party8_reform: slot 7 = %s, picked for removal %s', tostring(six), tostring(sel)))
		if sel == -1 or sel ~= six then return fail('a click on slot 7 did not pick the eighth companion') end
		worldScreen:OnPickPartyPortraitButtonClick(7)  -- unpick
		step, at = 4, f
		return
	end
	if step == 4 and f - at == 30 then  -- time for a shot of the picker
		worldScreen:OnPickPartyDoneButtonClick()
		step, at = 5, f
		return
	end
	if step == 5 and f - at == 20 then
		if Infinity_IsMenuOnStack('WORLD_PICKPARTY') then return fail('Done did not close Reform Party') end
		if count() ~= 9 then return fail('the party has ' .. count() .. ' members after Done') end
		PSTF_Note('party8_reform: ok')
		pstfDlgTest = nil
	end
end
