-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test of [sound] listen_guard (engine/sound.cpp ListenDetour, rules modules/sound/listen_logic.h) and of the
-- map screen's first open (Nexus report 2026-12-10: AR0208, the map stutters when it opens for the first time in an
-- area, and the game crashed in CGameArea::SetListenPosition reading row 113 of a 111-row visibility map).
-- Run: tools\launch.ps1 -Save 000700027 -Lua tests\ingame\map_listen.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'}
--      -Until 'map_listen: ok|TEST FAIL' -Close
-- 0. [hires] preload_pages: AR0208's 60 HD pages are read ahead before the map opens (PSTF_HiresPages; with
--    preload_pages=0 the test fails here: the toggle check), and inflated ahead; the map copies them instead of
--    inflating each on the game thread. The map's first frames are then logged (PSTF_Perf).
-- 1. the world: the listener runs through our hook every frame (calls grow).
-- 2. the map screen opens (OnLeftPanelButtonClick(1)): logs the view the engine scans with, the frames it took
--    (PSTF_Perf worst), and whether the scan would leave the map (guarded calls).
--    The map's view must reach past the bottom of the visibility map (the engine scans rows past its end whenever
--    the centre row and column are unexplored). PSTF_ListenGuard(1, 1) makes every cell read as unexplored to the
--    guard (a fresh area), so the map's calls must take the guarded path: guarded > 0, cells past the end > 0.
local function note(s) PSTF_Note(s) end
local function fail(msg) note('TEST FAIL: ' .. msg) pstfDlgTest = nil end
local function now() return Infinity_GetClockTicks() end
local phase, t = 'start', now()
local function go(p) phase, t = p, now() end
local base = {}
local pagesBase = {}

local function guard()
	local g = {PSTF_ListenGuard()}
	return {on = g[1], calls = g[2], guarded = g[3], past = g[4], last = g[5], cells = g[6], vx = g[7], vy = g[8],
		rw = g[9], rh = g[10], mw = g[11], mh = g[12]}
end

-- The lowest row the engine's vertical scan reads (listen_logic.h): (view_y + 16 + 32 * (rows - 1)) / 32.
local function lowestRow(g)
	local rows = math.floor(g.rh / 32)
	if rows <= 0 then return -1 end
	return math.floor((g.vy + 16 + 32 * (rows - 1)) / 32)
end

local function describe(g, what)
	note(('map_listen: %s: view %d,%d rect %dx%d, map %dx%d cells, lowest scanned row %d, calls %d, guarded %d, past %d')
		:format(what, g.vx, g.vy, g.rw, g.rh, g.mw, g.mh, lowestRow(g), g.calls, g.guarded, g.past))
end

function pstfDlgTest()
	local ms = now() - t
	if phase == 'start' then
		if ms < 2000 then return end
		local p = {PSTF_HiresPages()}
		if p[1] ~= 1 then return fail('preload_pages is off: the map reads its pages from disk') end
		if p[7] == 1 or p[2] ~= 'AR0208' then
			if ms > 30000 then return fail('the pages of AR0208 were not read ahead in 30 s') end
			return
		end
		if p[4] == 0 or p[3] ~= p[4] then return fail(('%d of %d pages of %s read ahead'):format(p[3], p[4], p[2])) end
		note(('map_listen: %d HD pages (%.1f MB) of %s read ahead in %.0f ms, %d inflated ahead (%.0f MB held)')
			:format(p[3], p[5], p[2], p[6], p[12], p[16]))
		if p[12] == 0 then return fail('no page of AR0208 was inflated ahead: the map inflates them on the game thread') end
		pagesBase = {served = p[14], inflates = p[15]}
		local g = guard()
		if g.on ~= 1 then return fail('listen guard is off') end
		if g.calls == 0 then return fail('no SetListenPosition call came through the hook') end
		describe(g, 'world')
		base = g
		PSTF_Perf(1)
		PSTF_ListenGuard(1, 1)
		e:GetActiveEngine():OnLeftPanelButtonClick(1)
		go('map')
	elseif phase == 'map' then
		if ms < 3000 then return end
		note('map_listen: map open: ' .. tostring(PSTF_Perf()))
		local p = {PSTF_HiresPages()}
		note(('map_listen: the map took %d pages inflated ahead, the engine inflated %d itself (longest %.1f ms)')
			:format(p[14] - pagesBase.served, p[15] - pagesBase.inflates, p[17]))
		if p[14] <= pagesBase.served then return fail('the map took no page inflated ahead') end
		local g = guard()
		describe(g, 'map')
		if g.calls <= base.calls then return fail('the listener is not called with the map open') end
		if lowestRow(g) < g.mh then return fail(('the map view scans down to row %d of %d: no read past the end to guard')
			:format(lowestRow(g), g.mh)) end
		if g.guarded == 0 or g.past == 0 then return fail('the map view with nothing explored was not guarded') end
		if g.last < g.cells then return fail(('guarded, but the largest index %d is inside the map (%d cells)'):format(g.last, g.cells)) end
		PSTF_ListenGuard(1, 0)
		e:GetActiveEngine():OnLeftPanelButtonClick(1)
		go('done')
	elseif phase == 'done' then
		if ms < 1000 then return end
		note('map_listen: ok')
		pstfDlgTest = nil
	end
end
