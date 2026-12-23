-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test for [sound] max_voices (src/modules/sound).
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\sound_voices.lua
--      -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'} -Until 'sound_voices: ok|TEST FAIL' -Close -Timeout 200
-- 1. the mixer's limit is 64; 80 long sounds on one channel fill it exactly, all 64 are still there half a second
--    later, and OpenAL has sources left (for the music and the movies).
-- 2. the mixer restarted as in world map travel still has 64 (vanilla: 8) and fills again.
-- Toggle check: with_ini.ps1 -Set 'sound.max_voices=0' fails it at once with a limit of 12.
-- Prefix pstfWantVoices = N for another ini value.
local WANT = pstfWantVoices or 64
local RES, CHANNEL = 'VV828', 14  -- PST Revoiced's corpse line, several seconds; MONSTER: no "clear on play"
local function note(s) PSTF_Note(s) end
local function fail(msg) note('TEST FAIL: ' .. msg) pstfDlgTest = nil end
local function now() return Infinity_GetClockTicks() end
PSTF_SameSound(0)  -- this test fills the mixer with copies of one sound; same_sound_once would cut them
local phase, t, round = 'start', now(), 1

local function fill()
	local played = 0
	for _ = 1, WANT + 16 do
		if PSTF_PlaySound(RES, CHANNEL) > 0 then played = played + 1 end
	end
	local limit, used = PSTF_SoundVoices()
	note('sound_voices: round ' .. round .. ': ' .. played .. ' of ' .. (WANT + 16) .. ' played, ' .. used .. ' of ' .. limit .. ' voices')
	return limit, used
end

function pstfDlgTest()
	local ms = now() - t
	if phase == 'start' then
		if ms < 1500 then return end
		local limit, used, _, free = PSTF_SoundVoices()
		note('sound_voices: limit ' .. limit .. ', in use ' .. used .. ', sources free ' .. free)
		if limit ~= WANT then return fail('limit ' .. limit .. ', expected ' .. WANT) end
		local _, n = fill()
		if n ~= WANT then return fail(n .. ' voices after filling, expected ' .. WANT) end
		phase, t = 'hold', now()
	elseif phase == 'hold' then
		if ms < 500 then return end
		local limit, used, peak, free = PSTF_SoundVoices()
		note('sound_voices: after 500 ms ' .. used .. ' of ' .. limit .. ', peak ' .. peak .. ', sources free ' .. free)
		if used < WANT - 2 then return fail('only ' .. used .. ' of ' .. WANT .. ' voices still playing') end
		if free < 8 then return fail('only ' .. free .. ' OpenAL sources left') end
		if round == 2 then
			note('sound_voices: ok')
			pstfDlgTest = nil
			return
		end
		if not PSTF_SoundRestart() then return fail('the mixer did not restart') end
		round, phase, t = 2, 'again', now()
	elseif phase == 'again' then
		if ms < 500 then return end
		local limit = PSTF_SoundVoices()
		if limit ~= WANT then return fail('limit ' .. limit .. ' after a restart, expected ' .. WANT) end
		local _, n = fill()
		if n ~= WANT then return fail(n .. ' voices after the restart, expected ' .. WANT) end
		phase, t = 'hold', now()
	end
end
