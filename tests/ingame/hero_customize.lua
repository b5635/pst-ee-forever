-- SPDX-License-Identifier: GPL-2.0-or-later
-- Customize (chargen_menu.h AddCustomize, chargen_screens.h PSTF_CG_CUSTOM): a hero joins with the experience of level 3, the record screen
-- offers Level Up and, in place of Biography, Customize. Another appearance and voice set are picked there; the body, the record sheet's
-- picture, the bar face's resref and the voice set must change, nothing else (class, name, items).
-- Run: tools\mp\test_heroes.ps1 -Only barbarian -Tests hero_customize (or as hero.lua, with -Until 'hero_customize: ok|TEST FAIL').
pstfCgLevelAuto = false -- no Level Up of its own as part of the making (chargen_screens.h): this test goes on in the world
local H = ({ amazon = { 'A', 'AMZ', 9, 1 }, assassin = { 'S', 'ASN', 10, 1 }, barbarian = { 'B', 'BRB', 11 }, druid = { 'D', 'DRU', 12 },
	necromancer = { 'N', 'NEC', 13 }, paladin = { 'P', 'PAL', 14 }, sorceress = { 'C', 'SOR', 15, 1 }, warlock = { 'W', 'WRL', 16 } })[pstfHero or 'barbarian']
H = { id = pstfHero or 'barbarian', letter = H[1], face = H[3], voice = H[4] and 7 or 4 }
-- the other look: the next hero along, as the screen's right arrow gives it
local letters = { amazon = 'A', assassin = 'S', barbarian = 'B', druid = 'D', necromancer = 'N', paladin = 'P', sorceress = 'C', warlock = 'W' }
local codes = { amazon = 'AMZ', assassin = 'ASN', barbarian = 'BRB', druid = 'DRU', necromancer = 'NEC', paladin = 'PAL', sorceress = 'SOR', warlock = 'WRL' }
local t, id, over, items0, slot = 0, nil, false, nil, nil
local want, wantVoice = nil, H.voice == 4 and 8 or 3
local function say(s) PSTF_Note('hero_customize: ' .. s) end
local function fail(s) if not over then over = true say('TEST FAIL ' .. s) end end
local function check(ok, s) if not ok then fail(s) end return ok end
function pstfDlgTest()
	if over then return end
	t = t + 1
	if t == 40 then
		local why = PSTF_CgCreate(H.id, 1, H.face, 'Bul-Kathos', 9, 3, 9, 0, 0, 0, 0, 8, 0, 2, 0, 2, 0, H.voice)
		if why ~= '' then fail('refused: ' .. why) end
	elseif t == 300 then
		local how
		how, id = PSTF_CgState()
		if not check(how == 'joined', how) then return end
		for n = 0, 7 do if PSTF_PartyId(n) == id then slot = n end end
		local ours, race, voice = PSTF_CgOurs(id)
		check(ours == 1 and race == H.id and voice == H.voice, 'PSTF_CgOurs ' .. tostring(ours) .. ' ' .. tostring(race) .. ' ' .. tostring(voice))
		items0 = PSTF_CgItems(id)
		e:GetActiveEngine():OnLeftPanelButtonClick(4)
	elseif t == 360 then
		Infinity_OnPortraitLClick(slot)
	elseif t == 420 then
		if not check(currentID == id, 'the record screen shows somebody else') then return end
		check(characterScreen:IsLevelUpButtonClickable(), 'no Level Up: the new character does not have the experience of level 3')
		if not check(pstfCgCustomizable(), 'no Customize for our character') then return end
		pstfCgCustomOpen()
	elseif t == 480 then
		if not check(Infinity_IsMenuOnStack('PSTF_CG_CUSTOM'), 'Customize opened nothing') then return end
		check(pstfCuLook() and pstfCuLook().id == H.id and pstfCu.voice == H.voice, 'the screen does not start at the character as it is')
		pstfCuTurn(1)
		want = pstfCuLook().id
		pstfCuVoice(wantVoice)
		pstfCuDone()
	elseif t == 560 then
		check(not Infinity_IsMenuOnStack('PSTF_CG_CUSTOM'), 'Done left the screen open: ' .. tostring(pstfCu.msg))
		local _, race, voice = PSTF_CgOurs(id)
		local items, set = PSTF_CgItems(id)
		local _, _, _, name, face = PSTF_CgState(id)
		say('now ' .. tostring(race) .. ' voice ' .. tostring(voice) .. ' set ' .. tostring(set) .. ' face ' .. tostring(face) .. ' sheet ' .. PSTF_CgSheet(id, ''))
		check(race == want, 'look ' .. tostring(race) .. ', expected ' .. tostring(want))
		check(voice == wantVoice, 'voice ' .. tostring(voice) .. ', expected ' .. wantVoice)
		check(tostring(set):sub(1, 1) == letters[want], 'body set ' .. tostring(set))
		check(face == 'WMP' .. codes[want] and PSTF_CgSheet(id, '') == 'STP' .. letters[want] .. 'LF', 'portraits ' .. tostring(face))
		check(name == 'Bul-Kathos' and PSTF_Class(id) == 2 and items == items0, 'something else changed: ' .. tostring(name) .. ' ' .. tostring(items))
		e:GetActiveEngine():OnLeftPanelButtonClick(4)
		if not over then say('ok') over = true end
	end
end
