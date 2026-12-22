-- SPDX-License-Identifier: GPL-2.0-or-later
-- How the engine opens and closes the journal screen: left panel button 2 twice (toggle?), and whether
-- the bestiary popup (JOURNAL_NEW_BESTIARY) survives a close and a re-open (the tab state global).
-- Out of a fight, so the watch never interferes.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\journal_toggle.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'journal_toggle: ok|TEST FAIL' -Close -Timeout 200
local f = 0
local names = {'JOURNAL', 'JOURNAL_NEW', 'JOURNAL_NEW_MODE', 'JOURNAL_NEW_BESTIARY', 'JOURNAL_NEW_ORIGINAL', 'JOURNAL_ORIGINAL'}
function fail(msg)
	PSTF_Note('journal_toggle: FAIL ' .. msg)
	pstfTestTick = nil
	error(msg)
end
function state(what)
	local up = {}
	for _, n in ipairs(names) do
		if Infinity_IsMenuOnStack(n) then table.insert(up, n) end
	end
	PSTF_Note('journal_toggle: ' .. what .. ': screen ' .. tostring(PSTF_Screen()) .. ', ' ..
		(#up > 0 and table.concat(up, ',') or 'no journal menus'))
end
function pstfTestTick()
	f = f + 1
	if f == 2 then
		e:GetActiveEngine():OnLeftPanelButtonClick(2)
	elseif f == 8 then
		state('opened')
		e:GetActiveEngine():OnLeftPanelButtonClick(2)
	elseif f == 14 then
		state('second click')
	elseif f == 16 then
		e:GetActiveEngine():OnLeftPanelButtonClick(2)
	elseif f == 22 then
		state('third click')
	elseif f == 24 then
		Infinity_PushMenu('JOURNAL_NEW_BESTIARY')  -- the Bestiary button's own action
	elseif f == 30 then
		state('bestiary pushed')
		e:GetActiveEngine():OnLeftPanelButtonClick(2)
	elseif f == 36 then
		state('closed with bestiary up')
	elseif f == 38 then
		e:GetActiveEngine():OnLeftPanelButtonClick(2)
	elseif f == 44 then
		state('reopened')
		PSTF_Note('journal_toggle: ok')
		pstfTestTick = nil
	end
end
