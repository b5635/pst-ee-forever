-- SPDX-License-Identifier: GPL-2.0-or-later
-- An active portal throws its sparks at the game's own rate ([smooth] screen_effects), not one per 6 drawn frames. Needs a save with one in
-- view (the player's save in Ravel's maze, AR0610). The second half is the engine's way (PSTF_ScreenFx(0)) and must count every draw.
--   tools\itest.ps1 -Save 000700229 -Lua tests\ingame\portal_sparks.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'portal_sparks: ok|TEST FAIL' -Timeout 90
local n, d0, h0, f0, rate = 0, 0, 0, 0, {}
local function look() local r = {PSTF_ScreenFx()} return r[10], r[11], PSTF_SmoothFrames() end
local function fail(m) PSTF_Note('TEST FAIL: portal_sparks: ' .. m) PSTF_ScreenFx(1) pstfTestTick = nil end
function pstfTestTick()
	n = n + 1
	if n == 60 or n == 360 then d0, h0, f0 = look() end
	if n ~= 300 and n ~= 600 then return end
	local d, h, f = look()
	local counted = (d - d0) - (h - h0)
	rate[#rate + 1] = counted / 240
	PSTF_Note(('portal_sparks: %s: %d frames, %d portal draws, %d held, %.2f counted a tick'):format(n == 300 and 'held' or 'engine', f - f0, d - d0, h - h0, counted / 240))
	PSTF_Note('portal_sparks: makers ' .. PSTF_ObjectIds())
	if d == d0 then return fail('no active portal in view') end
	local portals = (d - d0) / (f - f0)
	if n == 300 then
		if h == h0 or math.abs(rate[1] / portals - 1) > 0.1 then return fail('not one count per portal and tick') end
		PSTF_ScreenFx(0)
		return
	end
	PSTF_ScreenFx(1)
	if h ~= h0 or rate[2] < 1.2 * rate[1] then return fail('the engine\'s way is no faster: nothing measured') end
	PSTF_Note('portal_sparks: ok')
	pstfTestTick = nil
end
