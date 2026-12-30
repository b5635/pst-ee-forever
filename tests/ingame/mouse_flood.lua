-- SPDX-License-Identifier: GPL-2.0-or-later
-- A mouse that reports 1000 moves a second must not hold a frame up (the pauses of 50 to 550 ms a player had, 2026-12-30: the
-- engine hit-tests all menu items for every single move). Four seconds of sweeps over the bottom bar and the street, first the
-- engine's way (must pause, else the test proves nothing), then merged (no frame over 40 ms, the mouse still arrives).
-- Run: tools\itest.ps1 -Save 000000126 -Lua tests\ingame\mouse_flood.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'}
--   -Until 'mouse_flood: ok|TEST FAIL' -Timeout 60
local hz = pstfFloodHz or 1000
local function now() return Infinity_GetClockTicks() end
local function worst() local s = tostring(PSTF_Perf()) return tonumber(s:match('worst=([%d.]+)')) or 0, tonumber(s:match('frames=(%d+)')) or 0 end
local step, at, old, oldFrames = 0, now(), 0, 0
local w, h = Infinity_GetScreenSize()
local function start(on)
	PSTF_MouseMoves(on)
	PSTF_Perf(1)
	return PSTF_MouseFlood(hz, 4000, math.floor(w * 0.3), math.floor(h * 0.95), math.floor(w * 0.7), math.floor(h * 0.5))
end
local function fail(why) pstfDlgTest = nil PSTF_MouseMoves(1) PSTF_Note('TEST FAIL: mouse_flood: ' .. why) end
function pstfDlgTest()
	local ms = now() - at
	if step == 0 and ms > 9000 then  -- the load and the HD preload are over
		if PSTF_MouseMoves() ~= 1 then return fail('the hook is not in') end
		if start(0) ~= 1 then return fail('no flood') end
		step, at = 1, now()
	elseif step == 1 and ms > 5000 then
		old, oldFrames = worst()
		if start(1) ~= 1 then return fail('no flood') end
		step, at = 2, now()
	elseif step == 2 and ms > 5000 then
		local new, frames = worst()
		local _, _, merged = PSTF_MouseMoves()
		PSTF_Note(string.format('mouse_flood: %d moves a second: longest frame %.1f ms (%d frames) the old way, %.1f ms (%d frames) merged, %d moves folded',
			hz, old, oldFrames, new, frames, merged))
		if old < 45 then return fail('the old way did not pause: nothing proven') end
		if new > 40 or merged < 100 then return fail('still pauses') end
		pstfDlgTest = nil
		PSTF_Note('mouse_flood: ok')
	end
end
