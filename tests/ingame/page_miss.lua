-- SPDX-License-Identifier: GPL-2.0-or-later
-- Crash of 2026-12-22 (a player's log, AR0202 -> AR0201: C0000005 at Torment.exe+5F098E on the inflating threads): the
-- engine asks for an area's last HD page while other pages still wait in the read-ahead's queue (PageReadAhead::Hurry).
-- PSTF_PAGE_SLOW_MS slows our threads, and the map screen asks for every page of the area at once, the last one too.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\page_miss.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1';
--      PSTF_PAGE_SLOW_MS='1000'} -Until 'page_miss: ok|TEST FAIL' -Close
-- A CRASH block in the log fails the run (launch.ps1). Without PSTF_PAGE_SLOW_MS the engine finds its pages ready and
-- the test fails: nothing was tested.
local function note(s) PSTF_Note(s) end
local function fail(msg) note('TEST FAIL: ' .. msg) pstfDlgTest = nil end
local t = Infinity_GetClockTicks()
local opened = false

function pstfDlgTest()
	if not opened then
		opened = true
		note('page_miss: opening the map')
		e:GetActiveEngine():OnLeftPanelButtonClick(1)
		return
	end
	if Infinity_GetClockTicks() - t < 20000 then return end
	pstfDlgTest = nil
	local p = {PSTF_HiresPages()}
	if p[1] ~= 1 then return fail('preload_pages is off') end
	if p[18] < 1 then return fail('the engine never missed the last page with jobs waiting (PSTF_PAGE_SLOW_MS set?)') end
	if p[3] ~= p[4] or p[7] ~= 0 then return fail('the read-ahead did not finish ' .. p[2]) end
	note(('page_miss: ok (%s: %d pages, the engine inflated %d itself, %d times the last one)'):format(p[2], p[4], p[15], p[18]))
end
