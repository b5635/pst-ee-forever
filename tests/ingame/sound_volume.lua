-- SPDX-License-Identifier: GPL-2.0-or-later
-- Every sound follows the game's volume sliders (src/modules/sound/ui_sounds.cpp, src/engine/sound_space.cpp StartedUnplaced):
--   1. the mod's own sounds (roll results, saving throws, spell mantle, combat mode button) play through the game's mixer and get
--      the same volume as a sound of the game's own on the interface channel (up to 0.6.1 they went past it: full volume always);
--   2. a sound with no place (dialogue, a creature's answers, rolls, buttons) plays flat: relative at the ear, no distance fall-off,
--      no direction, no low-pass or echo left over from a placed sound on the same source; with PSTF_SoundDry(0) (the A/B) it keeps
--      them, so the test reached that case; a placed sound on a flattened source gets its distance and direction back;
--   3. zoomed out (screen_distance), placed sounds get a longer full-volume distance; once the zoom is back, new ones get the normal
--      one again. (The engine makes a new source per sound, alGenSources in win 1404943F0, so nothing of ours is left on it.)
-- tools\itest.ps1 -Save 000000126 -Lua tests\ingame\sound_volume.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'}
--   -Until 'sound_volume: ok|TEST FAIL' -Timeout 90
-- Toggle check: tools\with_ini.ps1 -Set 'sound.surround=0' fails part 2 (no filters, so nothing to inherit). Set the game's
-- effects slider to another value and run it again: part 1 must still pass, with another volume in the notes.
local REF, PLACED, GUI, MONSTER = 'PFDTHR1', 'PFDTHR2', 6, 14  -- dice sounds of the mod (0.4-0.6 s); MONSTER: a 3D channel
local NAMES = {'check_success.wav', 'check_failed.wav', 'check_success_skipped.wav', 'check_failed_skipped.wav',
	'save_success.wav', 'save_failed.wav', 'spell_resist.wav', 'turn_based_enter.wav', 'turn_based_exit.wav',
	'buff_wear_off.wav', 'paralyze.wav'}
local step, t, i = 'wait', Infinity_GetClockTicks(), 0
local id, x, y, ref, before, zoom0
local function note(m) PSTF_Note('sound_volume: ' .. m) end
local function done() if zoom0 then PSTF_Zoom(zoom0) end PSTF_SameSound(1) PSTF_SoundDry(1) pstfDlgTest = nil end
local function fail(m) PSTF_Note('TEST FAIL: sound_volume: ' .. m) done() end
local function to(s) step, t = s, Infinity_GetClockTicks() end
local function dry() return {PSTF_SoundDry()} end  -- on, unplaced, inherited, made dry, not relative, low gain, high gain, last gain, zoomed distance put back, flattened, unflattened, last placed one's full-volume distance, fall-off, relative
-- placed sounds round the party (each gets our echo send), then, once they are over, sounds with no place on the freed sources
local near0  -- the full-volume distance the engine gives them
-- nil, or what is wrong with one of them (want = its full-volume distance)
local function placed(want)
	local bad
	for k = 0, 11 do
		PSTF_PlaySound(PLACED, MONSTER, id, x + 30 * math.cos(k), y + 20 * math.sin(k))
		local d = dry()
		near0 = near0 or d[12]
		if d[13] <= 0 or d[14] ~= 0 then bad = 'plays flat: fall-off ' .. d[13] .. ', relative ' .. d[14]
		elseif want and math.abs(d[12] - want) > 0.01 then bad = 'has full-volume distance ' .. d[12] .. ', not ' .. want end
	end
	return bad
end
local function flat() for _ = 1, 24 do PSTF_PlaySound(REF, GUI) end end

function pstfDlgTest()
	local ms = Infinity_GetClockTicks() - t
	if step == 'wait' then
		if ms < 2500 then return end
		if not PSTF_UiSound or not PSTF_SoundDry then return fail('probes missing') end
		PSTF_SameSound(0)  -- copies of one sound on purpose
		local played
		played, ref = PSTF_ChannelGain(REF, GUI)
		if played == 0 or ref < 0 then return fail(REF .. ' did not play on the interface channel') end
		note('a game sound on the interface channel gets ' .. string.format('%.3f', ref))
		to('ui')
	elseif step == 'ui' and ms > 150 then
		i = i + 1
		local name = NAMES[i]
		if not name then
			id = PSTF_PartyId(0)
			x, y = PSTF_SpritePos(id, 1)
			before = dry()
			placed()
			return to('placed')
		end
		local played, gain = PSTF_UiSound(name)
		if played == 0 then return fail(name .. ' did not play (override file missing?)') end
		if math.abs(gain - ref) > 0.001 then
			return fail(name .. ' got volume ' .. gain .. ', the interface channel ' .. ref .. ': it does not follow the sliders')
		end
		note(name .. ': ' .. played .. ' ms at ' .. string.format('%.3f', gain))
		to('ui')
	elseif step == 'placed' and ms > 1200 then
		flat()
		to('flat')
	elseif step == 'flat' and ms > 300 then
		local d = dry()
		local got, made = d[3] - before[3], d[4] - before[4]
		note('with the fix: ' .. (d[2] - before[2]) .. ' with no place, ' .. got .. ' on a used source, ' .. made .. ' made dry; not relative '
			.. d[5] .. ', lowest gain set ' .. d[6] .. ', highest gain not 1 ' .. d[7])
		if got == 0 then return fail('no sound with no place got a source we had filtered: the test proves nothing (surround on?)') end
		if made ~= got then return fail(got .. ' on a used source, only ' .. made .. ' made dry') end
		local flat_n = d[10] - before[10]
		if flat_n < d[2] - before[2] then return fail((d[2] - before[2]) .. ' with no place, only ' .. flat_n .. ' made flat') end
		to('flat_over')
	elseif step == 'flat_over' and ms > 900 then  -- the flat ones (0.6 s) are over: their sources are free for the placed ones
		PSTF_SoundDry(0)
		before = dry()
		local bad = placed(near0)
		if bad then return fail('a placed sound after flat ones ' .. bad) end
		to('placed_ab')
	elseif step == 'placed_ab' and ms > 1200 then
		flat()
		to('flat_ab')
	elseif step == 'flat_ab' and ms > 300 then
		local d = dry()
		local got, made = d[3] - before[3], d[4] - before[4]
		note('A/B, fix off: ' .. got .. ' on a used source, ' .. made .. ' made dry; ' .. (d[11] - before[11]) .. ' placed ones got a flattened source back')
		if got == 0 then return fail('A/B: no sound reached a used source') end
		if made ~= 0 then return fail('A/B: made dry with the fix off') end
		if d[11] - before[11] == 0 then return fail('no placed sound got a flattened source back: distance and direction not given back') end
		PSTF_SoundDry(1)
		zoom0 = PSTF_Zoom()
		PSTF_Zoom(2.6)
		PSTF_CenterAt(x, y)
		to('zoomed')
	elseif step == 'zoomed' and ms > 500 then
		before = dry()
		placed()
		if dry()[12] <= near0 * 1.2 then return fail('zoomed out, the full-volume distance is ' .. dry()[12] .. ' (screen_distance on?)') end
		note('full-volume distance ' .. near0 .. ', zoomed out ' .. dry()[12])
		to('zoomed_placed')
	elseif step == 'zoomed_placed' and ms > 1200 then
		PSTF_Zoom(zoom0)
		PSTF_CenterAt(x, y)
		to('zoom_back')
	elseif step == 'zoom_back' and ms > 500 then
		flat()
		to('zoom_flat')
	elseif step == 'zoom_flat' and ms > 300 then
		to('zoom_over')
	elseif step == 'zoom_over' and ms > 900 then
		local bad = placed(near0)
		if bad then return fail('a placed sound after the zoom ' .. bad) end
		note('ok')
		done()
	end
end
