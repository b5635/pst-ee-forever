-- SPDX-License-Identifier: GPL-2.0-or-later
-- Layer views and the wipe ([lighting] enabled=1): PSTF_LightDebug 9 height map, 10 normals, 11 ambient
-- occlusion each repaint most of the view; PSTF_LightSplit(0.5) shows the engine's own picture on the left half
-- (about half the lit change), PSTF_LightSplit(1) all of it (only the bone line at the right edge differs).
-- Shots: pst_forever\logs\layer_<name>.bmp (the showcase video's layers).
--   tools\launch.ps1 -Save 000000990 -Lua tests\ingame\lighting_layers.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'lighting_layers: ok|TEST FAIL' -Close
local f, step, wait = 0, 1, 0
local litDiff = nil
local function note(s) PSTF_Note('lighting_layers: ' .. s) end
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) pstfTestTick = nil end

-- one measured frame: set the mode/split, wait, check, return diff, total once done
local function measure(mode, split, splitMode)
	if wait == 0 then
		PSTF_LightDebug(mode)
		PSTF_LightSplit(split, splitMode or 4)
	end
	wait = wait + 1
	if wait == 6 then PSTF_LightCheck() end
	if wait == 8 then PSTF_LightShot(string.format('pst_forever\\logs\\layer_%d_%s.bmp', mode, split < 0 and 'full' or tostring(split))) end
	if wait < 9 then return nil end
	local done, diff, total = PSTF_LightCheckResult()
	if done ~= 1 then
		if wait > 80 then fail('check never ran (composite not reached)') end
		return nil
	end
	wait = 0
	note(string.format('mode %d split %.2f: %d of %d px changed', mode, split, diff, total))
	return diff, total
end

local steps = {
	function() local d, t = measure(0, -1) if not d then return false end
		if d == 0 then fail('lit frame identical to the engine one') end
		litDiff = d return true end,
	function() local d, t = measure(9, -1) if not d then return false end
		if d < t * 0.5 then fail('height view changed only ' .. d .. ' of ' .. t) end return true end,
	function() local d, t = measure(10, -1) if not d then return false end
		if d < t * 0.5 then fail('normals view changed only ' .. d .. ' of ' .. t) end return true end,
	function() local d, t = measure(11, -1) if not d then return false end
		if d < t * 0.3 then fail('AO view changed only ' .. d .. ' of ' .. t) end return true end,
	function() local d, t = measure(0, 0.5) if not d then return false end
		if d < litDiff * 0.2 or d > litDiff * 0.8 then fail(string.format('half wipe changed %d px, lit %d', d, litDiff)) end
		return true end,
	function() local d, t = measure(0, 1.0) if not d then return false end
		if d > t * 0.01 then fail('full wipe (all vanilla) still changed ' .. d .. ' px') end return true end,
	function() local d, t = measure(10, 0.5, 9) if not d then return false end
		if d < t * 0.5 then fail('height|normals wipe changed only ' .. d) end return true end,
}

function pstfTestTick()
	f = f + 1
	if f < 60 then return end
	if steps[step]() then step = step + 1 end
	if step > #steps then
		PSTF_LightSplit(-1)
		PSTF_LightDebug(0)
		note('ok')
		pstfTestTick = nil
	end
end
