-- SPDX-License-Identifier: GPL-2.0-or-later
-- The Nexus crash of 2026-12-10 (Torment.exe+1A05DF, CGameArea::SetListenPosition reading past AR0208's visibility map),
-- reproduced as a player gets there: save 026 stands in the Hive (AR0200) before the mausoleum, the party walks through
-- the travel region to0208, AR0208 is fresh (its fog of war is real), the map opens.
-- PSTF_VisGuardPage(1) puts the visibility map at the end of a page with a no-access page after it, so a read past its
-- end faults at once instead of only when the heap happens to end there (the reporter's luck, every time).
-- Prefix `pstfGuardOff = true` turns [sound] listen_guard off for the run: the game must crash at Torment.exe+1A05DF.
-- Run: tools\launch.ps1 -Save 000700026 -Lua tests\ingame\map_crash.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'}
--      -Until 'map_crash: ok|TEST FAIL' -Close -Timeout 240
local function note(s) PSTF_Note(s) end
local function fail(msg) note('TEST FAIL: ' .. msg) PSTF_VisGuardPage(0) pstfDlgTest = nil end
local function now() return Infinity_GetClockTicks() end
local phase, t = 'start', now()
local function go(p) phase, t = p, now() end
local reg, alt, from, retried

local function guard()
	local g = {PSTF_ListenGuard()}
	return ('calls %d, guarded %d, cells past the end %d, last index %d of %d, view %d,%d rect %dx%d'):format(
		g[2], g[3], g[4], g[5], g[6], g[7], g[8], g[9], g[10])
end

function pstfDlgTest()
	local ms = now() - t
	if phase == 'start' then
		if ms < 2000 then return end
		for id, kind, name, x, y in string.gmatch(PSTF_Regions(), '(%-?%d+):(%a+):%-?%d+:%-?%d+:([^:]*):[^:]*:(%-?%d+),(%-?%d+);') do
			if name:lower() == 'to0208' then reg = {id = tonumber(id), x = tonumber(x), y = tonumber(y)} end
			if name == 'TravelTrigger1' then alt = {id = tonumber(id), x = tonumber(x), y = tonumber(y)} end
		end
		if not reg then return fail('no travel region to0208 in ' .. PSTF_AreaRes()) end
		from = PSTF_AreaRes()
		for i = 0, 5 do
			local p = PSTF_PartyId(i)
			if p and p ~= -1 then PSTF_EvalAs(p, ('JumpToPoint([%d.%d])'):format(reg.x + 40 + 25 * i, reg.y + 120), 1) end
		end
		go('click')
	elseif phase == 'click' then
		if ms < 1500 then return end
		local x, y = PSTF_ObjectPoint(reg.id)
		if x == -1 and alt then  -- to0208 takes no click here; TravelTrigger1 covers the same door
			note('map_crash: to0208 has no click point, trying TravelTrigger1')
			reg = alt
			x, y = PSTF_ObjectPoint(reg.id)
		end
		if x == -1 then x, y = reg.x, reg.y end
		PSTF_CenterAt(x, y)
		PSTF_ClickObject(reg.id, x, y)
		note(('map_crash: travel click on to0208 at %d,%d in %s'):format(x, y, from))
		go('travel')
	elseif phase == 'travel' then
		if PSTF_AreaRes() == from then
			if ms > 6000 and not retried and PSTF_RegionEnter then
				retried = true
				PSTF_RegionEnter(PSTF_PartyId(0), reg.id)
				note('map_crash: no travel after the click; the leader enters the region')
			end
			if ms > 30000 then return fail('the party did not travel') end
			return
		end
		note('map_crash: arrived in ' .. PSTF_AreaRes())
		go('settle')
	elseif phase == 'settle' then
		if ms < 4000 or PSTF_Cutscene() == 1 then return end
		note('map_crash: world before the map: ' .. guard())
		PSTF_ListenGuard(1, 0)
		local n = PSTF_VisGuardPage(1)
		if n == 0 then return fail('could not move the visibility map') end
		if pstfGuardOff then
			PSTF_ListenGuard(0)
			note('map_crash: listen_guard OFF; the map opens now (expect a crash at Torment.exe+1A05DF)')
		end
		note(('map_crash: visibility map (%d bytes) ends at a no-access page; opening the map'):format(n))
		e:GetActiveEngine():OnLeftPanelButtonClick(1)
		go('map')
	elseif phase == 'map' then
		if ms < 4000 then return end
		note('map_crash: map open 4 s, no crash: ' .. guard())
		if pstfGuardOff then note('map_crash: guard off and no crash: the scan found an explored cell first') end
		e:GetActiveEngine():OnLeftPanelButtonClick(1)
		go('close')
	elseif phase == 'close' then
		if ms < 1000 then return end
		PSTF_VisGuardPage(0)
		note('map_crash: ok')
		pstfDlgTest = nil
	end
end
