-- SPDX-License-Identifier: GPL-2.0-or-later
-- The time over the pause gear (any save, nothing happens in the world). In the BG3 layout the combat mode plaque covers the
-- spot where the engine shows it, so the plaque says the time while the mouse is on the gear, running and paused, and the
-- combat mode again afterwards. The mouse moves for real (injected events).
--   tools\itest.ps1 -Save 000000126 -Lua tests\ingame\gear_time.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'} -Until 'gear_time: ok|TEST FAIL'
-- (look at it: add PSTF_SHOT_DIR='<dir>'; PSTF_SHOT_EVERY_MS='500')
local n = 0
local function fail(m) PSTF_Note('TEST FAIL: gear_time: ' .. m) pstfDlgTest = nil end
local function gear(sw, sh)
	local x = math.floor((sw - 1024) / 2)
	PSTF_Input('move ' .. (x + 60) .. ' ' .. (sh - 70) .. '; wait 60; move ' .. (x + 45) .. ' ' .. (sh - 62) .. '; wait 60; move ' .. (x + 43) .. ' ' .. (sh - 60))
end
local function check(what, on)
	local text, time = pstfModeText(), timer:GetCurrentClockTime()
	PSTF_Note('gear_time: ' .. what .. ': plaque "' .. text .. '", time ' .. time .. ', engine shows it ' .. tostring(forceClockTooltip))
	if (forceClockTooltip == true) ~= on then return fail(what .. ': the engine\'s hover is ' .. tostring(forceClockTooltip)) end
	if pstfBg3 and (text == time) ~= on then return fail(what .. ': the plaque says "' .. text .. '"') end
	if not pstfBg3 and text == time then return fail('classic layout: the plaque is not over the time') end
end
function pstfDlgTest()
	n = n + 1
	local sw, sh = Infinity_GetScreenSize()
	if n == 60 then PSTF_Input('move ' .. math.floor(sw / 2) .. ' 300') end
	if n == 100 then check('away', false) gear(sw, sh) end
	if n == 220 then check('on the gear', true) worldScreen:TogglePauseGame(true) end
	if n == 340 then check('on the gear, paused', true) PSTF_Input('move ' .. math.floor(sw / 2) .. ' 300; wait 60; move ' .. math.floor(sw / 2 + 5) .. ' 305') end
	if n == 440 then
		check('away again', false)
		if pstfDlgTest then PSTF_Note('gear_time: ok') pstfDlgTest = nil end
	end
end
