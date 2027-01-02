-- SPDX-License-Identifier: GPL-2.0-or-later
-- The game stops the music softly while no song is loaded: the engine starts its "silence" entry, which has no file, and
-- musicGetFrequency (win 140477590) reads the frequency of file number 0: crash Torment.exe+47A22D. Only the engine's own script actions
-- here: a forced stop, a song marked as current without starting (flag 0, Normal), a soft stop. Three rounds.
-- tools\itest.ps1 -Save 000000126 -Lua tests\ingame\music_end.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'}
--   -Until 'music_end: ok|TEST FAIL' -Timeout 90       (needs the game's music volume above 0)
-- Prefix pstfMusicOff = true = the engine's own way: must crash at Torment.exe+47A22D.
local ROUNDS = 3
local round, step, t, id, before = 0, 'wait', Infinity_GetClockTicks(), nil, 0
local function playing() return (PSTF_MusicSources():match('^[^|]*') or ''):find('%d+:%d+ 2 ') ~= nil end  -- state 2 = plays; the engine leaves its silent source behind, stopped
local function note(m) PSTF_Note('music_end: ' .. m) end
local function fail(m) PSTF_Note('TEST FAIL: music_end: ' .. m) pstfDlgTest = nil end
local function to(s) step, t = s, Infinity_GetClockTicks() end
local function caught() return PSTF_MusicFix and select(2, PSTF_MusicFix()) or -1 end

function pstfDlgTest()
	local ms = Infinity_GetClockTicks() - t
	if step == 'wait' and ms > 2500 then
		id = PSTF_PartyId(0)
		if PSTF_MusicFix and pstfMusicOff then PSTF_MusicFix(0) end
		PSTF_EvalAs(id, 'SetMusic(9,0)')  -- slot MISC4 = No_music
		to('stop')
	elseif step == 'stop' and ms > 500 then
		round, before = round + 1, caught()
		PSTF_EvalAs(id, 'StartMusic(9,1)')
		to('silent')
	elseif step == 'silent' and ms > 500 then
		if playing() then
			if ms > 8000 then return fail('the music does not stop: ' .. PSTF_MusicSources()) end
			return
		end
		PSTF_EvalAs(id, 'StartMusic(0,0)')
		to('marked')
	elseif step == 'marked' and ms > 500 then
		if playing() then return fail('flag 0 started the song: the test proves nothing') end
		note('round ' .. round .. ': soft stop with no song loaded')
		PSTF_EvalAs(id, 'StartMusic(9,0)')
		to('stopped')
	elseif step == 'stopped' and ms > 2000 then
		note('alive, asked without a song file: ' .. (caught() - before))
		if PSTF_MusicFix and caught() == before then return fail('the engine never asked without a song file: the test proves nothing') end
		PSTF_EvalAs(id, 'StartMusic(0,1)')
		to('area')
	elseif step == 'area' and ms > 3000 then
		note('the area song: ' .. PSTF_MusicSources())
		if not playing() then return fail('the area song does not start again') end
		if round < ROUNDS then return to('stop') end
		note('ok')
		pstfDlgTest = nil
	end
end
