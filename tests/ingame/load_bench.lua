-- SPDX-License-Identifier: GPL-2.0-or-later
-- Stutter benchmark of an area's first seconds with everything on (HD areas, sprites, effects, lighting): each phase
-- notes PSTF_Perf (frames, hitches, worst, p99) and the HD pages copied ready vs inflated on the game thread; an HD
-- frame the engine had to wait for logs `hires: RES frame N read on the game thread` with the reason. Phases: the first 3 s after the save loads (area animations
-- run), the party's first walk, the map screen's first open, 3 s back in the world.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\load_bench.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'}
--      -Until 'load_bench: ok|TEST FAIL' -Close        (any save; 000700027 = AR0208, the 60-page map)
local function note(s) PSTF_Note(s) end
local function now() return Infinity_GetClockTicks() end
local phase, t = 'arrive', now()
local function go(p) phase, t = p, now() end

local function report(what)
	local p = {PSTF_HiresPages()}
	note(('load_bench: %s: %s; HD pages: %d copied ready, %d inflated by the engine'):format(what, tostring(PSTF_Perf()), p[14], p[15]))
	PSTF_Perf(1)
end

PSTF_Perf(1)
function pstfDlgTest()
	local ms = now() - t
	if phase == 'arrive' then
		if ms < 3000 then return end
		report('first 3 s in ' .. PSTF_AreaRes())
		for i = 0, 7 do
			local id = PSTF_PartyId(i)
			if id and id ~= -1 then
				local x, y = PSTF_ObjectPoint(id)
				if x and x > 0 then PSTF_EvalAs(id, ('MoveToPoint([%d.%d])'):format(x + 260, y + 120), 1) end
			end
		end
		go('walk')
	elseif phase == 'walk' then
		if ms < 3000 then return end
		report('the party\'s first walk (3 s)')
		e:GetActiveEngine():OnLeftPanelButtonClick(1)
		go('map')
	elseif phase == 'map' then
		if ms < 3000 then return end
		report('map screen, first open (3 s)')
		e:GetActiveEngine():OnLeftPanelButtonClick(1)
		go('back')
	elseif phase == 'back' then
		if ms < 3000 then return end
		report('back in the world (3 s)')
		note('load_bench: ok')
		pstfDlgTest = nil
	end
end
