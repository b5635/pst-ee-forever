-- SPDX-License-Identifier: GPL-2.0-or-later
-- Smoothness benchmark of one save: every main-loop iteration of each phase goes to logs\frames_<area>_<phase>.csv
-- (PSTF_PerfRecord), read by tools/frames.py. Phases: arrive (the first 4 s), stand (3 s), walk (the party walks, 5 s), scroll
-- (the view moves across the area and back, 5 s), fight (three neighbours turn hostile, 20 s of turn-based combat).
-- All saves: tools\frame_bench.ps1. One:
--   tools\launch.ps1 -Save 000000126 -Lua tests\ingame\frame_bench.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TEST_TICK='1';
--     PSTF_TBC_AUTOPARTY='1'} -Until 'frame_bench: ok|TEST FAIL' -Close -Timeout 100
-- Fails only when nothing could be recorded; the numbers are judged by tools/frames.py.
local function now() return Infinity_GetClockTicks() end
local area = PSTF_AreaRes()
local phase, t, cx, cy, last = nil, 0, 0, 0, 0
local function go(p)
	if phase then PSTF_Note('frame_bench: ' .. area .. ' ' .. phase .. ': ' .. tostring(PSTF_Perf(1))) end
	phase, t = p, now()
	if p then
		if PSTF_PerfRecord(area .. '_' .. p) ~= 1 then PSTF_Note('TEST FAIL: no recording') pstfDlgTest = nil end
	else
		PSTF_PerfRecord()
	end
end
local function party(f)
	for i = 0, 8 do
		local id = PSTF_PartyId(i)
		if id and id ~= -1 then
			local x, y = PSTF_SpritePos(id)
			if x and x > 0 then f(id, math.floor(x), math.floor(y), i) end
		end
	end
end
PSTF_Perf(1)
go('arrive')
function pstfDlgTest()
	local ms = now() - t
	if phase == 'arrive' then
		if ms > 4000 then go('stand') end
	elseif phase == 'stand' then
		if ms > 3000 then
			go('walk')
			party(function(id, x, y) PSTF_EvalAs(id, ('MoveToPoint([%d.%d])'):format(x + 260, y + 120), 1) end)
			last = 0
		end
	elseif phase == 'walk' then
		if ms > 2500 and last == 0 then
			last = 1
			party(function(id, x, y) PSTF_EvalAs(id, ('MoveToPoint([%d.%d])'):format(x - 260, y - 120), 1) end)
		end
		if ms > 5000 then
			cx, cy = PSTF_SpritePos(PSTF_PartyId(0))
			go('scroll')
		end
	elseif phase == 'scroll' then
		local a = ms / 5000 * 2 * math.pi
		PSTF_CenterAt(math.floor(cx + 900 * math.sin(a)), math.floor(cy + 500 * math.sin(2 * a)))
		if ms > 5000 then
			PSTF_CenterAt(math.floor(cx), math.floor(cy))
			go('fight')
			local n = 0
			for i = 1, 3 do if PSTF_MakeEnemyNearest() ~= -1 then n = n + 1 end end
			PSTF_Note('frame_bench: ' .. n .. ' creatures made hostile')
			if n == 0 then t = t - 100000 end
		end
	elseif phase == 'fight' then
		if ms > 20000 then
			go(nil)
			PSTF_Note('frame_bench: ok')
			pstfDlgTest = nil
		end
	end
end
