-- SPDX-License-Identifier: GPL-2.0-or-later
-- Smart paths in the Hive (save 000000126, 6 members; [tbc] smart_paths, walk_watch.h): the nearest Hive creature turns
-- hostile (HP refilled) and the party AI fights it for three rounds. A foe in reach of four members flees through them
-- (its attacks of opportunity hold it on the spot: that is no stuck walk) and members walk round each other: no walker
-- may be reported stuck, and the run must not end a walk without a reason in the log.
--   tools\launch.ps1 -Save 000000126 -Lua tests\ingame\tbc_crowd_hive.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'} -Until 'tbc_crowd_hive: ok|TEST FAIL' -Close -Timeout 400
local f, foe, stuck0 = 0, -1, 0
local function note(t) PSTF_Note('tbc_crowd_hive: ' .. t) end
local function fail(msg) PSTF_Note('TEST FAIL: tbc_crowd_hive: ' .. msg) pstfTestTick = nil end
function pstfTestTick()
	f = f + 1
	if f == 2 then
		foe = PSTF_MakeEnemyNearest()
		if foe == -1 then return fail('no creature to make hostile') end
		PSTF_SmartPath(1)
		local _, n = PSTF_WalkStuck()
		stuck0 = n
		return
	end
	if f < 3 then return end
	if f % 10 == 3 then PSTF_SetHp(foe, 400, 400) end
	if f > 12000 then return fail('timeout') end
	local _, n = PSTF_WalkStuck()
	if n > stuck0 then return fail('a walker was reported stuck') end
	local cur, round = PSTF_TbcCurrent()
	if cur ~= -1 and round >= 4 then
		local on, rr, ends, arrived = PSTF_SmartPath()
		note(string.format('3 rounds: stuck 0, re-routes %d, walks ended %d, arrived %d', rr, ends, arrived))
		note('ok')
		pstfTestTick = nil
	end
end
