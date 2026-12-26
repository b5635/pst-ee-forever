-- SPDX-License-Identifier: GPL-2.0-or-later
-- [sound] screen_distance, wall_muffle, room_echo (src/modules/sound/sound_space.cpp), the Hive or any save with walls near the party:
--   1. zoomed out, a sound near the edge of the picture plays; with screen_distance 0 the same one does not start (vanilla);
--   2. the listener's height follows the zoom;
--   3. a sound at a spot nobody of the party sees is muffled, one beside them is not, and with wall_muffle 0 neither is;
--   4. the area's echo is on, and room_echo 0 turns it off (pstfRoom = the room number the area must have).
-- tools\itest.ps1 -Save 000000126 -Lua tests\ingame\sound_space.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'}
--   -Until 'sound_space: ok|TEST FAIL' -Timeout 90
-- Toggle check: tools\with_ini.ps1 -Set 'sound.surround=0' fails it at once. An echo: save 000000076 with prefix pstfRoom.
-- Prefix pstfMeasure = true: plays one sound with each setting off and on and notes when; tools\speakers_measure.ps1 -Space records it.
local RES, CH = 'PFDTHR2', 14  -- a die thrown, 0.6 s, so what comes after it is the echo; MONSTER: a 3D channel
local ZOOM = 2.6
local step, t, n = 'wait', Infinity_GetClockTicks(), 0
local id, x, y, wx, wy, zoom0
local function note(m) PSTF_Note('sound_space: ' .. m) end
local function done() if zoom0 then PSTF_Zoom(zoom0) end PSTF_SoundSpace(1, 1, 100) pstfDlgTest = nil end
local function fail(m) PSTF_Note('TEST FAIL: sound_space: ' .. m) done() end
local function to(s) step, t = s, Infinity_GetClockTicks() end
local function S() return {PSTF_SoundSpace()} end  -- in, height, near, range, filters, muffled, behind, room, echo, seconds, placed
local function play(px, py)
	local a = S()[11]
	PSTF_PlaySound(RES, CH, id, px, py)
	return S()[11] - a
end
-- a spot no member of the party sees: tried in rings round the first one, close ones first
local function hidden()
	for r = 200, 700, 50 do
		for a = 0, 15 do
			local px, py = math.floor(x + r * math.cos(a * math.pi / 8)), math.floor(y + r * 0.75 * math.sin(a * math.pi / 8))
			local before = S()[6]
			if px > 0 and py > 0 and play(px, py) == 1 and S()[6] > before then return px, py, r end
		end
	end
end
-- name, zoom, place, screen, walls, echo
local ROWS = {{'edge_off', ZOOM, 'edge', 0, 0, 0}, {'edge_on', ZOOM, 'edge', 1, 0, 0}, {'near', 0, 'near', 1, 1, 0},
	{'wall_off', 0, 'wall', 1, 0, 0}, {'wall_on', 0, 'wall', 1, 1, 0}, {'echo_off', 0, 'near', 1, 1, 0}, {'echo_on', 0, 'near', 1, 1, 100}}

function pstfDlgTest()
	local ms = Infinity_GetClockTicks() - t
	if step == 'wait' then
		if ms < 2500 then return end
		local s = S()
		if s[1] ~= 1 then return fail('not installed') end
		if s[5] ~= 1 then return fail('no filters') end
		note('room=' .. s[8] .. ' echo=' .. s[9] .. ' seconds=' .. s[10] .. ' height=' .. s[2])
		if pstfRoom and s[8] ~= pstfRoom then return fail('room ' .. s[8]) end
		id = PSTF_PartyId(0)
		x, y = PSTF_SpritePos(id, 1)
		zoom0 = PSTF_Zoom()
		PSTF_SameSound(1, 1)
		PSTF_CenterAt(x, y)
		to('near')
	elseif step == 'near' and ms > 400 then
		local before = S()[6]
		if play(x + 40, y) ~= 1 or S()[6] ~= before then return fail('a sound beside the party is muffled') end
		local r
		wx, wy, r = hidden()
		if not wx then return fail('no spot out of sight here, take another save') end
		note('out of sight: ' .. wx .. ',' .. wy .. ', ring ' .. r)
		if S()[7] < 1 then return fail('muffled, but not counted now') end
		if pstfMeasure then n = 0 return to('next') end
		PSTF_SoundSpace(1, 0, 0)
		to('off')
	elseif step == 'off' and ms > 400 then
		local s = S()
		if s[7] ~= 0 then return fail('wall_muffle 0 still muffles') end
		if s[9] ~= 0 then return fail('room_echo 0 still echoes') end
		PSTF_SoundSpace(1, 1, 100)
		PSTF_Zoom(ZOOM)
		PSTF_CenterAt(x, y)
		to('zoomed')
	elseif step == 'zoomed' and ms > 500 then
		local s = S()
		local _, _, _, _, _, _, vx, vy, w = PSTF_ListenGuard()
		note('zoomed out: view ' .. w .. ' wide, height=' .. s[2] .. ' heard within ' .. s[4])
		if math.abs(s[2] - 200 * w / 1280) > 4 then return fail('height ' .. s[2] .. ' for a view ' .. w .. ' wide') end
		local cx, cy = PSTF_ViewCenter()
		n = cx + math.floor(w * 0.45)
		if play(n, cy) ~= 1 then return fail('a sound in the picture does not play') end
		PSTF_SoundSpace(0)
		to('vanilla')
	elseif step == 'vanilla' and ms > 300 then
		local cx, cy = PSTF_ViewCenter()
		if S()[2] ~= 200 then return fail('screen_distance 0: height ' .. S()[2]) end
		if play(n, cy) ~= 0 then return fail('screen_distance 0 plays it too: the test proves nothing') end
		note('ok')
		done()
	elseif step == 'next' and ms > 1200 then
		n = n + 1
		local r = ROWS[n]
		if not r then return to('last') end
		PSTF_SoundSpace(r[4], r[5], r[6])
		PSTF_Zoom(r[2] > 0 and r[2] or zoom0)
		PSTF_CenterAt(x, y)
		to('set')
	elseif step == 'last' and ms > 1500 then  -- the recording ends when the game closes
		note('ok')
		done()
	elseif step == 'set' and ms > 500 then
		local r = ROWS[n]
		local cx, cy = PSTF_ViewCenter()
		local _, _, _, _, _, _, _, _, w = PSTF_ListenGuard()
		local px, py = x + 40, y
		if r[3] == 'edge' then px, py = cx + math.floor(w * 0.45), cy end
		if r[3] == 'wall' then px, py = wx, wy end
		play(px, py)
		note('measure ' .. r[1])
		to('next')
	end
end
