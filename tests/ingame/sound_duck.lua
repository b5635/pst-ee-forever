-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test for [sound] duck (src/modules/sound/duck.cpp): music and background sounds under voice lines.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\sound_duck.lua
--      -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'} -Until 'sound_duck: ok|TEST FAIL' -Close -Timeout 200
-- Linux: python3 tests/linux/ingame.py GAME HOME --only sound_duck (same save and env).
-- 0. the critical miss sound (NOR196) on the dialogue channel (7) with no dialogue up, as in a fight: nothing goes down.
-- 1. examine 828 (Mortuary corpse, VV828) plays on NARRATIO: 600 ms later the level is 0.4 (duck=60) and the music's volume
--    is 40 % of the engine's own; something must be playing to lower (music or a background sound), or the test proves nothing.
-- 2. once the line has ended, hold + fade: the level is back at 1 and the music has the engine's volume again.
-- 3. toggle check: duck=0, examine 856: nothing goes down.
-- 4. duck=60 again, a voiced dialogue (DMORTE): its line on channel 7 lowers the music.
local function note(s) PSTF_Note(s) end
local function now() return Infinity_GetClockTicks() end
local phase, t, frames, keep, musicBase = 'start', now(), 0, 60, -1
local function go(p) phase, t, frames = p, now(), 0 end
local function done() PSTF_Duck(keep) pstfDlgTest = nil end
local function fail(msg) note('TEST FAIL: ' .. msg) done() end
local function near(a, b) return math.abs(a - b) < 0.02 end
local function line(tag)
	local pct, level, voices, amb, music, chans, times, gnow, gbase = PSTF_Duck()
	note(string.format('sound_duck: %s: duck %d, level %.3f, voices %d, background %d, music %d, channels %d, times %d, music gain %.3f of %.3f',
		tag, pct, level, voices, amb, music, chans, times, gnow, gbase))
	return level, voices, amb, music, gnow, gbase
end

function pstfDlgTest()
	local ms = now() - t
	frames = frames + 1
	if phase == 'start' then
		if ms < 1500 then return end
		keep = PSTF_Duck()
		PSTF_Duck(60)
		if PSTF_VoiceCount(0) ~= 0 or PSTF_VoiceCount(7) ~= 0 then return fail('a voice plays before the test') end
		local level = line('before')
		if level ~= 1 then return fail('lowered with no voice playing: ' .. level) end
		if PSTF_PlaySound('NOR196', 7) == 0 then return fail('NOR196 did not play') end
		go('fight')
	elseif phase == 'fight' then
		if ms < 200 then return end
		local level = line('channel 7, no dialogue')
		if PSTF_VoiceCount(7) < 1 then return fail('NOR196 already over after ' .. ms .. ' ms') end
		if level ~= 1 then return fail('a fight sound on channel 7 lowered the music: ' .. level) end
		if not PSTF_Examine(828) then return fail('PSTF_Examine could not build a STR_RES') end
		go('down')
	elseif phase == 'down' then
		if ms < 600 then return end
		local level, voices, amb, music, gnow, gbase = line('voice')
		if voices < 1 then return fail('examine 828 did not play') end
		if not near(level, 0.4) then return fail('level ' .. level .. ' under a voice, want 0.4') end
		if amb + music == 0 then return fail('nothing to lower here (no music, no background sound): pick a save with music') end
		if music > 0 and not near(gnow, gbase * 0.4) then return fail('music at ' .. gnow .. ', want 40 % of ' .. gbase) end
		musicBase = music > 0 and gbase or -1
		go('up')
	elseif phase == 'up' then
		if PSTF_VoiceCount(0) > 0 then
			if ms > 20000 then return fail('the examine line never ended') end
			t = now()  -- count from the line's end
			return
		end
		if ms < 2300 then return end  -- hold 600 ms + 1200 ms back up, and some
		local level, _, _, _, gnow = line('after')
		if level ~= 1 then return fail('still lowered ' .. ms .. ' ms after the line: ' .. level) end
		if musicBase >= 0 and gnow >= 0 and not near(gnow, musicBase) then
			return fail('music at ' .. gnow .. ' after the line, the engine gave it ' .. musicBase)
		end
		PSTF_Duck(0)
		PSTF_Examine(856)
		go('off')
	elseif phase == 'off' then
		if ms < 600 then return end
		local level, voices = line('off'), PSTF_VoiceCount(0)  -- with duck=0 the module counts no voices
		if voices < 1 then return fail('examine 856 did not play') end
		if level ~= 1 then return fail('duck=0 still lowered: ' .. level) end
		PSTF_Duck(60)
		local speaker = -1
		for s = 1, 7 do
			local id = PSTF_PartyId(s)
			if id ~= -1 then speaker = id end
		end
		if speaker == -1 then return fail('need a party member besides the Nameless One') end
		PSTF_EvalAs(speaker, 'StartDialogOverride("DMORTE",Protagonist)', 1)
		go('talk')
	elseif phase == 'talk' then
		if PSTF_DlgNode() == 0 then
			if ms > 6000 then return fail('the dialogue did not open') end
			frames = 0
			return
		end
		if frames == 1 then t = now() return end
		if ms < 600 then return end
		local level = line('dialogue')
		if PSTF_VoiceCount(0) > 0 then return fail('an examine line still plays: proves nothing') end
		if PSTF_VoiceCount(7) < 1 then return fail('no dialogue voice on channel 7') end
		if not near(level, 0.4) then return fail('level ' .. level .. ' under a dialogue line, want 0.4') end
		note('sound_duck: ok')
		done()
	end
end
