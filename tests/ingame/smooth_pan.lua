-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test of the camera and screen effects that the engine counts in drawn frames ([smooth] screen_effects, edge_scroll).
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\smooth_pan.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'}
--      -Until 'smooth_pan: ok|TEST FAIL' -Close
-- 1. A scripted screen shake takes one engine step per world tick although several frames are drawn per tick.
-- 2. So does the fade between two menus (8 steps: 4 x 75 darker, 4 x 75 lighter).
-- 3. Toggle check: PSTF_ScreenFx(0) = the engine's way, a step per drawn frame: both are over in half the ticks or less.
-- 4. The mouse at the right, left, top and bottom edge scrolls at one speed (within 6 %); PSTF_KeyScroll(1, 0) spreads them.
local f, phase, t = 0, 'start', Infinity_GetClockTicks()
local tno, seen, on, runs = nil, 0, 1, {}
local W, H, i, speed = 0, 0, 1, {}
local function note(s) PSTF_Note('smooth_pan: ' .. s) end
local function fail(m) PSTF_Note('TEST FAIL: smooth_pan: ' .. m) PSTF_ScreenFx(1) PSTF_KeyScroll(0, 1) pstfDlgTest = nil end
local function now() return Infinity_GetClockTicks() end
local function go(p) phase, t = p, now() end
local edges
local rule = 1

function pstfDlgTest()
	local ms = now() - t
	if phase == 'start' then
		if ms < 1500 then return end
		tno = PSTF_PartyId(0)
		W, H = Infinity_GetScreenSize()
		PSTF_Input(string.format('move %d %d', W / 2, H / 2))
		edges = {{'right', W - 1, H / 2, 3}, {'left', 0, H / 2, 7}, {'top', W / 2, 0, 1}, {'bottom', W / 2, H - 1, 5}}
		go('shake')
	elseif phase == 'shake' then
		if ms < 300 then return end
		seen = select(2, PSTF_ScreenFx(on))
		PSTF_EvalAs(tno, 'ScreenShake([12.8],24)')
		go('shaking')
	elseif phase == 'shaking' then
		local _, n, ticks, draws, steps = PSTF_ScreenFx()
		if n == seen then
			if ms > 6000 then return fail('the shake never ended or never began') end
			return
		end
		note(string.format('fx %d: shake %d ticks, %d draws, %d steps', on, ticks, draws, steps))
		runs['shake' .. on] = {ticks, draws, steps}
		seen = select(6, PSTF_ScreenFx())
		Infinity_PushMenu('PSTF_DESC')
		go('menu')
	elseif phase == 'menu' then
		if ms < 400 then return end
		Infinity_TransitionMenu('PSTF_DESC')
		go('fading')
	elseif phase == 'fading' then
		local _, _, _, _, _, n, ticks, draws, steps = PSTF_ScreenFx()
		if n == seen then
			if ms > 4000 then return fail('the menu fade never ended or never began') end
			return
		end
		note(string.format('fx %d: menu fade %d ticks, %d draws, %d steps', on, ticks, draws, steps))
		runs['fade' .. on] = {ticks, draws, steps}
		Infinity_PopMenu('PSTF_DESC')
		if on == 1 then on = 0 return go('shake') end
		for _, k in ipairs({'shake', 'fade'}) do
			local a, b = runs[k .. 1], runs[k .. 0]
			if a[2] < 2 * a[3] then return fail(k .. ': fewer than two draws per step, nothing to test at this frame rate') end
			if math.abs(a[1] - a[3]) > 1 then return fail(string.format('%s: %d steps in %d ticks', k, a[3], a[1])) end
			if b[1] > a[1] / 2 then return fail(k .. ': as long with the rule off: the toggle check found nothing') end
		end
		if runs.fade1[3] ~= 8 then return fail('the menu fade took ' .. runs.fade1[3] .. ' steps, the engine takes 8') end
		PSTF_ScreenFx(1)
		go('edge')
	elseif phase == 'edge' then
		if ms < 300 then return end
		local e = edges[i]
		PSTF_KeyScroll(1, rule)
		PSTF_CenterOn(tno)
		PSTF_Input(string.format('move %d %d', e[2], e[3]))
		go('scrolling')
	elseif phase == 'scrolling' then
		if ms < 150 then return end
		PSTF_KeyScroll(1)
		go('measure')
	elseif phase == 'measure' then
		if ms < 450 then return end
		local _, _, frames, tms, dx, dy = PSTF_KeyScroll(1)
		local e = edges[i]
		PSTF_Input(string.format('move %d %d', W / 2, H / 2))
		if frames < 5 then return fail(e[1] .. ' edge: only ' .. frames .. ' scrolled frames') end
		local v = math.sqrt(dx * dx + dy * dy) / tms * 1000
		note(string.format('edge %s, rule %d: %d,%d in %d ms = %d px/s', e[1], rule, dx, dy, tms, v))
		speed[#speed + 1] = v
		i = i + 1
		if i <= #edges then return go('edge') end
		local lo, hi = math.min(table.unpack(speed)), math.max(table.unpack(speed))
		if rule == 1 then
			if hi / lo > 1.06 then return fail(string.format('edge scrolling runs at %d to %d px/s', lo, hi)) end
			rule, i, speed = 0, 1, {}
			return go('edge')
		end
		if hi / lo < 1.2 then return fail('edge speeds are even with the rule off: the toggle check found nothing') end
		PSTF_KeyScroll(0, 1)
		note('ok')
		pstfDlgTest = nil
	end
end
