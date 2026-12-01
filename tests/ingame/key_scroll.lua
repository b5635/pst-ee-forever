-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test of keyboard camera scrolling ([smooth] key_scroll, engine/key_scroll.cpp): real key presses
-- (PSTF_Input) in all eight directions, two keys held at once for the diagonals. Needs the WASD key bindings
-- (pst_forever_config.exe --keymap): W up, A left, S down, D right.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\key_scroll.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'}
--      -Until 'key_scroll: ok|TEST FAIL' -Close
-- 1. each key combination puts the engine's key-scroll direction where it should be (8 = W+A ...).
-- 2. our rule: every direction moves at the same speed (within 6 %), diagonals equal on both axes.
-- 3. toggle check: PSTF_KeyScroll(1, 0) = the engine's step: up/down 0.75 of across, and its dropped sub-pixel
--    rest makes left/up faster than right/down (measured 646/495 vs 481/330 px/s): fastest/slowest >= 1.3.
local function note(s) PSTF_Note(s) end
local function fail(msg) note('TEST FAIL: ' .. msg) PSTF_KeyScroll(0, 1) pstfDlgTest = nil end
local function now() return Infinity_GetClockTicks() end
local function idle() return (PSTF_InputState()) == 0 end

local HOLD = 500
local cases = {
	{'d', 3, 'right'}, {'a', 7, 'left'}, {'w', 1, 'up'}, {'s', 5, 'down'},
	{'w a', 8, 'up-left'}, {'s d', 4, 'down-right'}, {'w d', 2, 'up-right'}, {'s a', 6, 'down-left'},
}
local engineCases = {{'d', 3, 'right'}, {'a', 7, 'left'}, {'w', 1, 'up'}, {'s', 5, 'down'}}  -- up first: room below
local list, results, mode = cases, {}, 'ours'
local i, phase, t = 1, 'start', now()
local function go(p) phase, t = p, now() end

local function keys(c, verb)
	local s = {}
	for k in c[1]:gmatch('%S+') do s[#s + 1] = verb .. ' ' .. k end
	PSTF_Input(table.concat(s, '; '))
end

local function speeds(r)
	return r.dist / r.ms * 1000, r.dx, r.dy
end

local function checkOurs()
	local sum = 0
	for _, r in ipairs(results) do sum = sum + speeds(r) end
	local mean = sum / #results
	for _, r in ipairs(results) do
		local v = speeds(r)
		if math.abs(v - mean) > mean * 0.06 then
			return fail(('%s scrolls at %.0f px/s, the mean is %.0f'):format(r.name, v, mean))
		end
		if r.dir % 2 == 0 and math.abs(math.abs(r.dx) - math.abs(r.dy)) > math.max(3, 0.06 * math.abs(r.dx)) then
			return fail(('%s moved %d,%d: the axes differ'):format(r.name, r.dx, r.dy))
		end
	end
	note(('key_scroll: all eight directions at %.0f px/s'):format(mean))
	return true
end

function pstfDlgTest()
	local ms = now() - t
	if phase == 'start' then
		if ms < 1500 then return end
		PSTF_KeyScroll(1, 1)
		PSTF_Input('move 400 300')  -- off the screen edges (edge scrolling)
		go('next')
	elseif phase == 'next' then
		if not idle() or ms < 300 then return end
		keys(list[i], 'kdown')
		go('hold')
	elseif phase == 'hold' then
		if not idle() or ms < 150 then return end
		local _, key = PSTF_KeyScroll(1)
		if key ~= list[i][2] then
			return fail(('keys %s: engine key direction %d, want %d (%s)'):format(list[i][1], key, list[i][2], list[i][3]))
		end
		go('measure')
	elseif phase == 'measure' then
		if ms < HOLD then return end
		local on, key, frames, tms, dx, dy, vx, vy = PSTF_KeyScroll(1)
		keys(list[i], 'kup')
		if frames < 5 then return fail(('%s: only %d scroll frames'):format(list[i][3], frames)) end
		local r = {name = list[i][3], dir = list[i][2], ms = tms, dx = dx, dy = dy,
			dist = math.sqrt(dx * dx + dy * dy)}
		results[#results + 1] = r
		note(('key_scroll: %s %s: %d frames %.0f ms moved %d,%d = %.0f px/s (view %d,%d)'):format(mode, r.name, frames,
			tms, dx, dy, speeds(r), vx, vy))
		go('release')
	elseif phase == 'release' then
		if not idle() or ms < 300 then return end
		local _, key = PSTF_KeyScroll(1)
		if key ~= 0 then return fail(('keys %s released: key direction still %d'):format(list[i][1], key)) end
		i = i + 1
		if i <= #list then return go('next') end
		if mode == 'ours' then
			if not checkOurs() then return end
			mode, list, results, i = 'engine', engineCases, {}, 1
			PSTF_KeyScroll(1, 0)
			return go('next')
		end
		local lo, hi = math.huge, 0
		for _, r in ipairs(results) do
			local v = speeds(r)
			lo, hi = math.min(lo, v), math.max(hi, v)
		end
		note(('key_scroll: engine step: slowest %.0f, fastest %.0f px/s'):format(lo, hi))
		if hi / lo < 1.3 then return fail('with our rule off every direction is as fast: the toggle check found nothing') end
		PSTF_KeyScroll(0, 1)
		note('key_scroll: ok')
		pstfDlgTest = nil
	end
end
