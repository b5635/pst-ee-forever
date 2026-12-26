-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test: a real click on the roll panel while it rolls skips to the result (roll_menu.cpp pstfDrSkip).
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\roll_skip.lua
--      -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'} -Until 'roll_skip: ok|TEST FAIL' -Close -Timeout 200
-- 1. success, a click on the moving die; 2. failure, a click on the panel's lower part; each lands on its sound's place
--    and Continue comes at the usual distance; 3. a click 100 ms after the throw (a double click) does not skip.
-- Shots: pst_forever/logs/roll_skip_{won,lost}_{hit,banner}.bmp
local function note(s) PSTF_Note(s) end
local function fail(msg) note('TEST FAIL: ' .. msg) pstfDlgTest = nil end
local function now() return Infinity_GetClockTicks() end
local runs = {
	{ name = 'won', nat = 12, total = 17, out = 1, at = 900, to = 5373, dy = 0 },
	{ name = 'lost', nat = 3, total = 8, out = 0, at = 900, to = 5672, dy = 150 },
	{ name = 'double', nat = 12, total = 17, out = 1, at = 60 },
}
local i, phase, t = 0, 'start', now()

function pstfDlgTest()
	local r = runs[i]
	if phase == 'start' then
		if now() - t < 1500 then return end
		i = i + 1
		r = runs[i]
		if not r then note('roll_skip: ok') pstfDlgTest = nil return end
		pstfDrOpen{ title = 'Skip Test', ab = 'Strength', card = 0, mod = 5, dc = 14,
			roll = function() return r.nat, r.total, r.out end, done = function() end }
		if not pstfDr.open then return fail('the panel did not open') end
		phase, t = 'open', now()
	elseif phase == 'open' then
		if now() - t < 500 then return end
		pstfDrRollClick()
		phase = 'roll'
	elseif phase == 'roll' then
		if pstfDrMs() < r.at then return end
		PSTF_Input(('move %d %d; click 1'):format(pstfDr.dx, pstfDr.dy + (r.dy or 0)))
		phase, t = 'click', now()
	elseif phase == 'click' then
		if not r.to then
			if pstfDr.skipped then return fail('a double click skipped at ' .. pstfDr.skipped .. ' ms') end
			if now() - t < 1200 then return end
			pstfDrClose()
			phase, t = 'start', now()
			return
		end
		if not pstfDr.skipped then
			if now() - t > 1500 then return fail(r.name .. ': the click did not skip') end
			return
		end
		local ms = pstfDrMs()
		note(('roll_skip: %s: skipped at %d ms, now at %d'):format(r.name, pstfDr.skipped, ms))
		if ms < r.to or ms > r.to + 150 then return fail(r.name .. ': the panel is at ' .. ms .. ', want ' .. r.to) end
		PSTF_LightShot('pst_forever/logs/roll_skip_' .. r.name .. '_hit.bmp')
		phase, t = 'end', now()
	elseif phase == 'end' then
		if not pstfDrContinueOn() then
			if now() - t > 3000 then return fail(r.name .. ': no Continue') end
			return
		end
		PSTF_LightShot('pst_forever/logs/roll_skip_' .. r.name .. '_banner.bmp')
		note(('roll_skip: %s: Continue %d ms after the skip'):format(r.name, now() - t))
		pstfDrContinue()
		phase, t = 'start', now()
	end
end
