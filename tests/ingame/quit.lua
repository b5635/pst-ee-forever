-- SPDX-License-Identifier: GPL-2.0-or-later
-- Quits the game as a player does: the "Are you sure you want to quit" box, then what its Yes button runs. The time from
-- there to the end of the process is measured by tools\quit_time.ps1, which starts this file.
-- Prefix pstfQuitAfter = ms to play first (default 15000: HD art still being read ahead).
local t0, shown = Infinity_GetClockTicks(), nil
function pstfDlgTest()
	local now = Infinity_GetClockTicks()
	if not shown then
		if now - t0 < (pstfQuitAfter or 15000) then return end
		shown = now
		Infinity_SetOverlay('QuitMenu')
	elseif now - shown > 500 then
		pstfDlgTest = nil
		PSTF_Note('quit: Yes pressed')
		Infinity_SetOverlay(nil)
		Infinity_ShutdownGame()
	end
end
