-- SPDX-License-Identifier: GPL-2.0-or-later
-- The player's path that covers the fight HUD: a turn-based fight running, then the journal opened (left
-- panel button 2 -> the engine's JOURNAL menu, whose onopen pushes the Book of Torment skin, JOURNAL_NEW;
-- the journal's Bestiary button pushes JOURNAL_NEW_BESTIARY). The watch must pop the whole family while
-- the fight runs and push it back, bottom first, when the fight ends.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\journal_visual.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'; PSTF_SHOT_DIR='<dir>'; PSTF_SHOT_EVERY_MS='700'}
--      -Until 'journal_visual: ok|TEST FAIL' -Close -Timeout 300
local step, f, at, foe = 0, 0, 0, -1
function fail(msg)
	PSTF_Note('journal_visual: FAIL ' .. msg)
	pstfTestTick = nil
	error(msg)
end
function on(name) return Infinity_IsMenuOnStack(name) end
function pstfTestTick()
	f = f + 1
	if step == 0 then
		foe = PSTF_MakeEnemyNearest()
		PSTF_Note('journal_visual: nearest made hostile: ' .. tostring(foe))
		step, at = 1, f
	elseif step == 1 then
		if PSTF_TbcCurrent() ~= -1 and f - at > 10 then
			PSTF_SetHp(foe, 200, 200)  -- a fight that lasts while the journal is open
			PSTF_Note('journal_visual: fight on, foe given hp to last')
			step, at = 2, f
		elseif f - at > 300 then
			fail('no fight started')
		end
	elseif step == 2 then
		if f == at + 10 then
			e:GetActiveEngine():OnLeftPanelButtonClick(2)
			PSTF_Note('journal_visual: journal button clicked mid-fight')
		elseif f == at + 30 then
			Infinity_PushMenu('JOURNAL_NEW_BESTIARY')  -- the journal's Bestiary button action
			step, at = 3, f
		elseif f - at > 300 then
			fail('lost the fight while waiting')
		end
	elseif step == 3 then
		if f == at + 40 then
			for _, n in ipairs({'JOURNAL', 'JOURNAL_NEW', 'JOURNAL_NEW_BESTIARY'}) do
				if on(n) then fail(n .. ' still on the stack while the fight runs') end
			end
			PSTF_Note('journal_visual: fight on, journal and bestiary gone from the stack and the screen')
			PSTF_SetHp(foe, 1, 1)
			step, at = 4, f
		elseif f - at > 300 then
			fail('the fight never ended')
		end
	elseif step == 4 then
		if PSTF_TbcCurrent() == -1 and f - at > 10 then
			PSTF_Note('journal_visual: fight over')
			step, at = 5, f
		elseif f - at > 400 then
			fail('the fight never ended')
		end
	elseif step == 5 then
		if f - at > 20 then
			if not (on('JOURNAL') and on('JOURNAL_NEW') and on('JOURNAL_NEW_BESTIARY')) then
				fail('after the fight: JOURNAL=' .. tostring(on('JOURNAL')) .. ' JOURNAL_NEW=' .. tostring(on('JOURNAL_NEW')) ..
					' BESTIARY=' .. tostring(on('JOURNAL_NEW_BESTIARY')))
			end
			PSTF_Note('journal_visual: ok')
			pstfTestTick = nil
		end
	end
end
