-- SPDX-License-Identifier: GPL-2.0-or-later
-- Which left-panel button opens the journal, and under which menu name the installed skin puts it
-- (Book of Torment skins the journal: JOURNAL_NEW family, or the original-skin JOURNAL_ORIGINAL).
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\journal_probe.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'journal_probe: ok|TEST FAIL' -Close -Timeout 200
local f, b = 0, 0
local names = {'JOURNAL', 'JOURNAL_NEW', 'JOURNAL_NEW_MODE', 'JOURNAL_NEW_BESTIARY', 'JOURNAL_NEW_ORIGINAL', 'JOURNAL_ORIGINAL'}
function fail(msg)
	PSTF_Note('journal_probe: FAIL ' .. msg)
	pstfTestTick = nil
	error(msg)
end
function pstfTestTick()
	f = f + 1
	if b > 7 and f % 30 == 15 then
		PSTF_Note('journal_probe: ok')
		pstfTestTick = nil
		return
	end
	if b > 7 then return end
	if f % 30 == 1 then
		e:GetActiveEngine():OnLeftPanelButtonClick(b)
		PSTF_Note('journal_probe: clicked left panel button ' .. b)
	end
	if f % 30 == 0 then
		local up = {}
		for _, n in ipairs(names) do
			if Infinity_IsMenuOnStack(n) then table.insert(up, n) end
		end
		PSTF_Note('journal_probe: button ' .. (b - 1) .. ': screen ' .. tostring(PSTF_Screen()) .. ', menus: ' ..
			(#up > 0 and table.concat(up, ', ') or 'none'))
		for _, n in ipairs(up) do Infinity_PopMenu(n) end
		b = b + 1
	end
end
