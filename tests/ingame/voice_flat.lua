-- SPDX-License-Identifier: GPL-2.0-or-later
-- A voice with no place (dialogue, a bestiary entry read aloud) is never muffled or given the room's echo while it plays, also when
-- OpenAL gives it the source and buffer numbers of a placed sound that is over (sound_space.cpp Started, space_logic.h SoundStarted).
-- Each round: placed sounds play and end, then voices start on every kind of voice channel; for a second the walls are looked at again
-- (every 150 ms). PSTF_SoundDry's 15th value counts filters put on a sound with no place: up to 0.6.2 it went up.
-- tools\itest.ps1 -Save 000000126 -Lua tests\ingame\voice_flat.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'}
--   -Until 'voice_flat: ok|TEST FAIL' -Timeout 90
local PLACED, MONSTER = 'PFDTHR2', 14                      -- a short sound of the mod on a 3D channel
local VOICE = 'VT31737'                                    -- a bestiary entry, 35 s
local FALLBACK = 'PFCHMM01'                                -- without the read-aloud files: a chant, 8 s
local ROUNDS, CHANNELS = 4, {0, 7}                         -- NARRATIO (read-aloud, examine), dialogue
local round, step, t = 0, 'wait', Infinity_GetClockTicks()
local id, x, y, first, voices = nil, 0, 0, nil, 0
local function dry() return {PSTF_SoundDry()} end
local function done() PSTF_SameSound(1) pstfDlgTest = nil end
local function fail(m) PSTF_Note('TEST FAIL: voice_flat: ' .. m) done() end
local function to(s) step, t = s, Infinity_GetClockTicks() end

function pstfDlgTest()
	local ms = Infinity_GetClockTicks() - t
	if step == 'wait' then
		if ms < 2500 then return end
		first = dry()
		if #first < 15 then return fail('PSTF_SoundDry has no 15th value') end
		if ({PSTF_SoundSpace()})[5] ~= 1 then return fail('no sound filters (sound.surround on?): the test proves nothing') end
		PSTF_SameSound(0)  -- copies of one sound on purpose
		id = PSTF_PartyId(0)
		x, y = PSTF_SpritePos(id, 1)
		to('placed')
	elseif step == 'placed' then
		round = round + 1
		for k = 0, 7 do PSTF_PlaySound(PLACED, MONSTER, id, x + 30 * math.cos(k), y + 20 * math.sin(k)) end
		to('over')
	elseif step == 'over' and ms > 1200 then
		for _, ch in ipairs(CHANNELS) do
			local played = PSTF_PlaySound(VOICE, ch)
			if played == 0 then played = PSTF_PlaySound(FALLBACK, ch) end
			if played < 3000 then return fail('no long voice played on channel ' .. ch) end
			voices = voices + 1
		end
		to('listen')
	elseif step == 'listen' and ms > 1000 then
		if round < ROUNDS then return to('placed') end
		local d = dry()
		local taken, inherited = d[15] - first[15], d[3] - first[3]
		PSTF_Note('voice_flat: ' .. voices .. ' voices, ' .. inherited .. ' on a source number a placed sound had, filters put on a voice: ' .. taken)
		if inherited == 0 then return fail('no voice got a used source number: the test proves nothing') end
		if taken > 0 then return fail(taken .. ' times a voice was taken for a sound behind a wall') end
		PSTF_Note('voice_flat: ok')
		done()
	end
end
