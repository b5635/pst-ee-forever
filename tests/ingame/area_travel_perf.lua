-- SPDX-License-Identifier: GPL-2.0-or-later
-- Stutter around an area change, with the HD page read-ahead ([hires] preload_pages): the party travels from the Hive
-- (AR0400) to AR0402 by a click on the travel region (as a player), then every hitch of the next 10 s is in the log
-- (perf: hitch lines) and the read-ahead's state is noted (pages decoded and held, held ones let go of on travel).
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\area_travel_perf.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'}
--      -Until 'area_travel_perf: ok|TEST FAIL' -Close
local function note(s) PSTF_Note(s) end
local function fail(msg) note('TEST FAIL: ' .. msg) pstfDlgTest = nil end
local function now() return Infinity_GetClockTicks() end
local phase, t = 'start', now()
local function go(p) phase, t = p, now() end
local reg, from

local function pages(what)
	local p = {PSTF_HiresPages()}
	note(('area_travel_perf: %s: %s %d of %d pages, %d decoded, %d not, %.0f MB held, busy %d'):format(what, p[2], p[3], p[4],
		p[12], p[13], p[16], p[7]))
	return p
end

function pstfDlgTest()
	local ms = now() - t
	if phase == 'start' then
		if ms < 4000 then return end
		local p = pages('before travel')
		if p[1] ~= 1 then return fail('preload_pages is off') end
		for id, kind, name, x, y in string.gmatch(PSTF_Regions(), '(%-?%d+):(%a+):%-?%d+:%-?%d+:([^:]*):[^:]*:(%-?%d+),(%-?%d+);') do
			if name:lower() == 'to0402' then reg = {id = tonumber(id), x = tonumber(x), y = tonumber(y)} end
		end
		if not reg then return fail('no travel region to0402 in ' .. PSTF_AreaRes()) end
		for i = 0, 5 do
			local id = PSTF_PartyId(i)
			if id and id ~= -1 then PSTF_EvalAs(id, ('JumpToPoint([%d.%d])'):format(reg.x - 200 + 30 * i, reg.y + 140), 1) end
		end
		from = PSTF_AreaRes()
		go('click')
	elseif phase == 'click' then
		if ms < 1500 then return end
		local x, y = PSTF_ObjectPoint(reg.id)
		PSTF_CenterAt(x, y)
		PSTF_ClickObject(reg.id, x, y)
		PSTF_Perf(1)
		note('area_travel_perf: travel click')
		go('travel')
	elseif phase == 'travel' then
		if PSTF_AreaRes() == from then
			if ms > 30000 then return fail('the party did not travel') end
			return
		end
		note('area_travel_perf: arrived in ' .. PSTF_AreaRes() .. ' after ' .. ms .. ' ms: ' .. tostring(PSTF_Perf()))
		PSTF_Perf(1)
		go('after')
	elseif phase == 'after' then
		if ms < 10000 then return end
		note('area_travel_perf: 10 s after arriving: ' .. tostring(PSTF_Perf()))
		local p = pages('after travel')
		if p[2] == 'AR0400' then return fail('the read-ahead did not move to the new area') end
		note('area_travel_perf: ok')
		pstfDlgTest = nil
	end
end
