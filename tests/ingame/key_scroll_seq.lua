-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test: held-key sequences for keyboard scrolling ([smooth] key_scroll). Each step presses or releases
-- one key (WASD keymap) and checks the engine's key-scroll direction afterwards (PSTF_KeyScroll 2nd value:
-- 1 up, clockwise to 8 up-left, 0 none). The direction must always be the one the held keys give; of two
-- opposite keys the newer wins. Then the toggle check: with our rule off the engine drops a roll from up to
-- down while left is held (its own state machine), so the same steps must give its directions.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\key_scroll_seq.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'}
--      -Until 'key_scroll_seq: ok|TEST FAIL' -Close
local function note(s) PSTF_Note(s) end
local function now() return Infinity_GetClockTicks() end
local function idle() return (PSTF_InputState()) == 0 end

-- {action, expected direction after it}
local steps = {
	{'kdown a', 7}, {'kdown s', 6}, {'kup s', 7}, {'kup a', 0},          -- hold left, tap down
	{'kdown s', 5}, {'kdown a', 6}, {'kup s', 7}, {'kup a', 0},          -- hold down+left, let go of down
	{'kdown a', 7}, {'kdown w', 8}, {'kup a', 1}, {'kup w', 0},
	{'kdown d', 3}, {'kdown s', 4}, {'kup d', 5}, {'kdown a', 6}, {'kup s', 7}, {'kup a', 0},  -- roll round
	{'kdown a', 7}, {'kdown d', 3}, {'kup d', 7}, {'kup a', 0},          -- opposite keys: the newest wins
	{'kdown w', 1}, {'kdown s', 5}, {'kup s', 1}, {'kup w', 0},
	{'kdown a', 7}, {'kdown w', 8}, {'kdown s', 6}, {'kup s', 8}, {'kup w', 7}, {'kup a', 0},  -- three keys
}
-- Toggle check: with our rule off (PSTF_KeyScroll(1, 0)) the engine drops the roll from up to down.
local engineSteps = {
	{'kdown a', 7}, {'kdown w', 8}, {'kdown s', 8}, {'kup w', 7}, {'kup s', 7}, {'kup a', 0},
}
local i, phase, t, bad, mode = 1, 'start', now(), 0, 'ours'
local function go(p) phase, t = p, now() end

function pstfDlgTest()
	local ms = now() - t
	if phase == 'start' then
		if ms < 1500 then return end
		PSTF_Input('move 400 300')
		go('next')
	elseif phase == 'next' then
		if not idle() or ms < 120 then return end
		PSTF_Input(steps[i][1])
		go('check')
	elseif phase == 'check' then
		if not idle() or ms < 120 then return end
		local _, key = PSTF_KeyScroll(1)
		local want = steps[i][2]
		note(('key_scroll_seq: %s step %d %s -> direction %d (want %d)%s'):format(mode, i, steps[i][1], key, want,
			key == want and '' or '  WRONG'))
		if key ~= want then bad = bad + 1 end
		i = i + 1
		if i <= #steps then return go('next') end
		if bad > 0 then
			note(('TEST FAIL: %s: %d of %d steps left the wrong direction'):format(mode, bad, #steps))
			PSTF_KeyScroll(0, 1)
			pstfDlgTest = nil
			return
		end
		if mode == 'ours' then
			mode, steps, i = 'engine', engineSteps, 1
			PSTF_KeyScroll(1, 0)
			return go('next')
		end
		PSTF_KeyScroll(0, 1)
		note('key_scroll_seq: ok')
		pstfDlgTest = nil
	end
end
