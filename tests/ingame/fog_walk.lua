-- SPDX-License-Identifier: GPL-2.0-or-later
-- Smoothness while the fog of war is uncovered: the party walks for 30 s from one unexplored spot to the next, as a player who
-- explores does (group move, the view follows), every drawn frame recorded (PSTF_PerfRecord, tools/frames.py).
-- Prefix pstfFog = {route = {{x, y}, ..}}: the map is uncovered first and the same spots are walked: what is left is the fog's
-- share. tools\fog_bench.ps1 runs both. One:
--   tools\launch.ps1 -Save 000000126 -Lua tests\ingame\fog_walk.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'}
--     -Until 'fog_walk: ok|TEST FAIL' -Close -Timeout 100
-- Fails when the walk uncovered next to nothing (it proves nothing then).
local function now() return Infinity_GetClockTicks() end
local cfg = pstfFog or {}
local route, area = {}, PSTF_AreaRes()
local lead = PSTF_PartyId(0)
local t0, t, n, gx, gy, bx, by, moved, base = now(), 0, 0, nil, nil, 0, 0, 0, 0
local function fail(s) PSTF_Note('TEST FAIL: fog_walk: ' .. s) pstfDlgTest = nil end
local function pos() local x, y = PSTF_SpritePos(lead) return math.floor(x), math.floor(y) end
local function nextGoal()
	n = n + 1
	if cfg.route then
		local p = cfg.route[n]
		if not p then return false end
		gx, gy = p[1], p[2]
	else
		gx, gy = PSTF_FogGoal(500)
		if gx < 0 then return false end
	end
	route[n] = ('{%d,%d}'):format(gx, gy)
	bx, by = pos()
	moved = now()
	PSTF_GroupMove(gx, gy)
	return true
end
local cells
cells, base = PSTF_Fog(cfg.route and 1 or 0)
if cells == 0 then return fail('no area') end
pcall(function() e:GetActiveEngine() game:SelectAll() end)
PSTF_LockCamera(lead)
function pstfDlgTest()
	local ms = now()
	if t == 0 then
		if ms - t0 < 4000 then return end  -- the load's own slow frames are not the fog's
		PSTF_Perf(1)
		t = ms
		if PSTF_PerfRecord(area .. '_' .. (cfg.route and 'seen' or 'fog')) ~= 1 then return fail('no recording') end
		if not nextGoal() then return fail('nowhere to go') end
		return
	end
	local x, y = pos()
	if math.abs(x - bx) + math.abs(y - by) > 24 then bx, by, moved = x, y, ms end
	local done = ms - t > 30000
	if not done and (math.abs(x - gx) + math.abs(y - gy) < 90 or ms - moved > 2500) then done = not nextGoal() end
	if done then
		PSTF_PerfRecord()
		pstfDlgTest = nil
		PSTF_LockCamera(-1)
		local _, ex = PSTF_Fog()
		PSTF_Note(('fog_walk: %s: %d spots in %d ms, %d cells uncovered of %d; %s'):format(area, n, ms - t, ex - base, cells, tostring(PSTF_Perf())))
		PSTF_Note('fog_walk: route ' .. table.concat(route, ','))
		if not cfg.route and ex - base < 60 then return fail('only ' .. (ex - base) .. ' cells uncovered') end
		PSTF_Note('fog_walk: ok')
	end
end
