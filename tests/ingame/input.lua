-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test of the real-input probe (PSTF_Input, src/modules/dev/input_probe.cpp): events pushed into SDL's
-- queue reach the engine as a hand's would.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\input.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'}
--      -Until 'input: ok|TEST FAIL' -Close -Timeout 200
-- 1. screen -> window -> screen round trip is exact at 5 points.
-- 2. the mouse moved onto the Nameless One's feet: PSTF_CursorWorld = that world point, the engine picks him.
-- 3. key 'i' (Inventory) opens a screen, 'g'... Escape/'i' again returns to the world.
-- 4. a left click on the ground 120 px right of him: he walks there (the engine's own click path).
local function note(s) PSTF_Note(s) end
local function fail(msg) note('TEST FAIL: ' .. msg) pstfDlgTest = nil end
local function now() return Infinity_GetClockTicks() end
local phase, t = 'start', now()
local function go(p) phase, t = p, now() end
local tno, x0, y0

local function pos(id)
	local x, y = PSTF_SpritePos(id, 1)
	return x, y
end
local function idle() return (PSTF_InputState()) == 0 end

function pstfDlgTest()
	local ms = now() - t
	if phase == 'start' then
		if ms < 1500 then return end
		tno = PSTF_PartyId(0)
		if not tno or tno == -1 then return fail('no Nameless One') end
		for _, p in ipairs({{0, 0}, {10, 10}, {400, 300}, {799, 599}, {1023, 700}}) do
			local wx, wy, bx, by = PSTF_ScreenToWindow(p[1], p[2])
			if wx == -1 or bx ~= p[1] or by ~= p[2] then
				return fail(('round trip %d,%d -> window %d,%d -> %d,%d'):format(p[1], p[2], wx, wy, bx, by))
			end
		end
		note('input: round trip exact')
		x0, y0 = pos(tno)
		PSTF_Input(('world %d %d'):format(x0, y0))
		go('hover')
	elseif phase == 'hover' then
		if not idle() or ms < 300 then return end
		local wx, wy, sx, sy, picked = PSTF_CursorWorld()
		note(('input: cursor world %d,%d (want %d,%d), screen %d,%d, picked %d'):format(wx, wy, x0, y0, sx, sy, picked))
		if math.abs(wx - x0) > 2 or math.abs(wy - y0) > 2 then return fail('the cursor is not where it was moved') end
		if picked ~= tno then return fail(('the engine picked %d, not the Nameless One %d'):format(picked, tno)) end
		PSTF_Input('key i')
		go('inv')
	elseif phase == 'inv' then
		if PSTF_Screen() == 'world' then
			if ms > 3000 then return fail('key i opened no screen') end
			return
		end
		if ms < 800 then return end
		note('input: key i -> screen ' .. PSTF_Screen())
		PSTF_Input('key i')
		go('back')
	elseif phase == 'back' then
		if PSTF_Screen() ~= 'world' then
			if ms > 3000 then return fail('key i again did not close the screen') end
			return
		end
		if ms < 800 then return end
		PSTF_Input(('world %d %d; click 1'):format(x0 + 120, y0))
		go('walk')
	elseif phase == 'walk' then
		local x, y = pos(tno)
		if math.abs(x - (x0 + 120)) <= 16 and math.abs(y - y0) <= 16 then
			note(('input: ground click walked him to %d,%d (clicked %d,%d)'):format(x, y, x0 + 120, y0))
			note('input: ok')
			pstfDlgTest = nil
			return
		end
		if ms > 6000 then return fail(('no walk to the clicked point: he stands at %d,%d'):format(x, y)) end
	end
end
