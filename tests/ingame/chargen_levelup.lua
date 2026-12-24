-- SPDX-License-Identifier: GPL-2.0-or-later
-- Level Up as part of the making (chargen_module.cpp LevelUp, chargen_screens.h pstfCgLevelStep): a thief is made and, once it has
-- joined, the record screen opens on it by itself with the game's Level Up up (CHARGEN_PROFICIENCIES). Its skill points are spent
-- there, Done, and it must be at level 3 with thief skills, without anybody pressing Level Up.
-- Run: as hero.lua, with -Lua tests\ingame\chargen_levelup.lua -Until 'chargen_levelup: ok|TEST FAIL' -Timeout 100.
local H = ({ amazon = 9, assassin = 10, barbarian = 11, druid = 12, necromancer = 13, paladin = 14, sorceress = 15, warlock = 16 })
local hero = pstfHero or 'barbarian'
local t, id, over, joined, opened = 0, nil, false, nil, nil
local function say(s) PSTF_Note('chargen_levelup: ' .. s) end
local function fail(s) if not over then over = true say('TEST FAIL ' .. s) end end
local function check(ok, s) if not ok then fail(s) end return ok end
pstfCgLevelAuto = true
function pstfDlgTest()
	if over then return end
	t = t + 1
	if t == 40 then
		local why = PSTF_CgCreate(hero, 2, H[hero], 'Kessa', 3, 9, 9, 0, 0, 0)
		if why ~= '' then fail('refused: ' .. why) end
	elseif t > 40 and not joined then
		local how
		how, id = PSTF_CgState()
		if how == 'joined' then joined = t
		elseif t > 500 then fail('did not join: ' .. tostring(how)) end
	elseif joined and not opened then
		if Infinity_IsMenuOnStack('CHARGEN_PROFICIENCIES') then
			opened = t
			say('Level Up opened ' .. (t - joined) .. ' frames after the join')
			check(currentID == id, 'the record screen shows somebody else')
		elseif t - joined > 600 then
			fail('no Level Up opened by itself (record screen ' .. tostring(e:GetActiveEngine() == characterScreen) .. ')')
		end
	elseif opened and t == opened + 60 then
		local n = chargen.extraSkillPoints
		for i = 1, 200 do -- the thief's points, in turn over the four skills
			if not createCharScreen:IsThiefSkillPlusMinusButtonClickable() or chargen.extraSkillPoints == 0 then break end
			createCharScreen:OnThiefSkillPlusMinusButtonClick(chargen.thief_skill[i % 4 + 1].id, true)
		end
		say('skill points ' .. tostring(n) .. ', left ' .. tostring(chargen.extraSkillPoints))
		if check(createCharScreen:IsDoneButtonClickable(), 'Level Up can not be accepted') then createCharScreen:OnDoneButtonClick() end
	elseif opened and t == opened + 150 then
		say('levels ' .. PSTF_Stat(id, 34, 68, 69) .. ' max hp ' .. PSTF_Stat(id, 1) .. ' thief skills ' .. PSTF_Stat(id, 26, 27, 28, 29))
		check(tonumber((PSTF_Stat(id, 34))) >= 3, 'level ' .. PSTF_Stat(id, 34) .. ' after the Level Up')
		check(PSTF_Stat(id, 26, 27, 28, 29) ~= '0,0,0,0', 'no thief skills after the Level Up')
		check(not characterScreen:IsLevelUpButtonClickable(), 'Level Up still offered: the character is not at level 3')
		e:GetActiveEngine():OnLeftPanelButtonClick(4)
		if not over then say('ok') over = true end
	end
end
