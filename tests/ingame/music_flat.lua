-- SPDX-License-Identifier: GPL-2.0-or-later
-- Music never gets the wall filter or the room's echo. The game makes a new OpenAL source and buffers when music starts again, past the
-- mixer (lin soundLoad 6E06E0), so after a stretch with no music a track can get the numbers of a placed sound that is over.
-- (With music playing all the time it keeps its number and nothing happens: the gap is what matters.)
-- Each round: the music stops, placed sounds play and end, the area's song starts again. PSTF_SoundDry's 16th value = looks at music that had
-- such numbers (0 = the test proves nothing), 17th = filters put on it: up to 0.6.2 it went up.
-- tools\itest.ps1 -Save 000000126 -Lua tests\ingame\music_flat.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'}
--   -Until 'music_flat: ok|TEST FAIL' -Timeout 90       (needs the game's music volume above 0)
local PLACED, MONSTER, ROUNDS = 'PFDTHR2', 14, 5
local round, step, t = 0, 'wait', Infinity_GetClockTicks()
local id, x, y, first
local function playing() return PSTF_MusicSources():match('^%d') ~= nil end
local function note(m) PSTF_Note('music_flat: ' .. m) end
local function done() PSTF_SameSound(1) PSTF_EvalAs(id, 'StartMusic(0,1)') pstfDlgTest = nil end
local function fail(m) PSTF_Note('TEST FAIL: music_flat: ' .. m) done() end
local function to(s) step, t = s, Infinity_GetClockTicks() end

function pstfDlgTest()
	local ms = Infinity_GetClockTicks() - t
	if step == 'wait' then
		if ms < 2500 then return end
		id = PSTF_PartyId(0)
		first = {PSTF_SoundDry()}
		if #first < 17 then return fail('PSTF_SoundDry has no 17th value') end
		if ({PSTF_SoundSpace()})[5] ~= 1 then return fail('no sound filters (sound.surround on?): the test proves nothing') end
		PSTF_SameSound(0)  -- copies of one sound on purpose
		x, y = PSTF_SpritePos(id, 1)
		PSTF_EvalAs(id, 'SetMusic(9,0)')  -- slot MISC4 = No_music
		to('stop')
	elseif step == 'stop' and ms > 300 then
		round = round + 1
		PSTF_EvalAs(id, 'StartMusic(9,1)')
		to('silent')
	elseif step == 'silent' and ms > 200 then
		if playing() then
			if ms > 8000 then return fail('the music does not stop: ' .. PSTF_MusicSources()) end
			return
		end
		for k = 0, 11 do PSTF_PlaySound(PLACED, MONSTER, id, x + 30 * math.cos(k), y + 20 * math.sin(k)) end
		to('over')
	elseif step == 'over' and ms > 900 then
		PSTF_EvalAs(id, 'StartMusic(0,1)')
		to('listen')
	elseif step == 'listen' and ms > 3000 then
		note('round ' .. round .. ': ' .. PSTF_MusicSources())
		if not playing() then return fail('the area song does not play') end
		if round < ROUNDS then return to('stop') end
		local d = {PSTF_SoundDry()}
		local met, put = d[16] - first[16], d[17] - first[17]
		note(round .. ' starts, looks at music with a finished sound\'s numbers: ' .. met .. ', filters put on music: ' .. put)
		if put > 0 then return fail(put .. ' times music was taken for a sound behind a wall') end
		if met == 0 then return fail('no track got a finished sound\'s numbers: the test proves nothing') end
		note('ok')
		done()
	end
end
