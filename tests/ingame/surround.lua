-- SPDX-License-Identifier: GPL-2.0-or-later
-- [sound] surround, speakers, surround_depth (src/modules/sound/surround.cpp), any save:
--   1. the game plays through OpenAL Soft and the listener faces the map;
--   2. headphones and stereo are taken live (the device says so), a layout the device can't do is reported, auto comes back;
--   3. the depth moves the listener at once;
--   4. a new mixer (world map travel) gets our listener again, and sounds still play.
-- tools\itest.ps1 -Save 000000126 -Lua tests\ingame\surround.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'}
--   -Until 'surround: ok|TEST FAIL' -Timeout 120
-- Toggle check: tools\with_ini.ps1 -Set 'sound.surround=0' fails it at once.
-- Prefix pstfMeasure = true: instead plays a sound at five places with the engine's listener and with ours and notes when;
-- tools\speakers_measure.ps1 records the output of that run to a file and prints the level of every speaker.
local RES, CH = 'VV828', 14  -- PST Revoiced's corpse line, several seconds; MONSTER: a 3D channel
local step, t, n, seen = 'wait', Infinity_GetClockTicks(), 0, 0
local function note(m) PSTF_Note('surround: ' .. m) end
local function fail(m) PSTF_Note('TEST FAIL: surround: ' .. m) pstfDlgTest = nil end
local function to(s) step, t = s, Infinity_GetClockTicks() end
local PLACES = {{'centre', 0, 0}, {'left', -400, 0}, {'right', 400, 0}, {'up', 0, -300}, {'down', 0, 300}}
local LISTENERS = {{'engine', -1}, {'ours', 30}}
-- what is asked for, and whether every device can do it
local ASK = {{1, true}, {2, true}, {4, false}, {6, false}, {0, true}}

local function measure(ms)
	if step == 'wait' then
		PSTF_SameSound(1, 1)
		n = 0
		to('next')
	elseif step == 'next' and ms > 100 then
		n = n + 1
		local l, p = LISTENERS[math.floor((n - 1) / #PLACES) + 1], PLACES[(n - 1) % #PLACES + 1]
		if not l then note('ok') pstfDlgTest = nil return end
		local id = PSTF_PartyId(0)
		local x, y = PSTF_SpritePos(id, 1)
		PSTF_CenterAt(x, y)
		PSTF_Speakers(4, l[2])
		if PSTF_PlaySound(RES, CH, id, x + p[2], y + p[3]) == 0 then return fail('no sound ' .. p[1]) end
		note('measure ' .. l[1] .. ' ' .. p[1])
		to('play')
	elseif step == 'play' and ms > 1800 then
		to('next')
	end
end

function pstfDlgTest()
	local ms = Infinity_GetClockTicks() - t
	if step == 'wait' and ms < 2500 then return end
	if pstfMeasure then return measure(ms) end
	local on, asked, plays, mode, hrtf, depth, ours, mixers, version = PSTF_Speakers()
	if step == 'wait' then
		note('on=' .. on .. ' device=' .. plays .. ' mode=' .. mode .. ' depth=' .. depth .. ' mixers=' .. mixers .. ' ' .. version)
		if on ~= 1 then return fail('surround is off') end
		if not version:find('ALSOFT') then return fail('not OpenAL Soft: ' .. version) end
		if ours ~= 1 or mixers < 1 then return fail('the listener is the engine\'s') end
		n = 1
		PSTF_Speakers(ASK[1][1])
		to('ask')
	elseif step == 'ask' and ms > 700 then
		local a = ASK[n]
		note('asked ' .. a[1] .. ': device=' .. plays .. ' mode=' .. mode .. ' hrtf=' .. hrtf)
		if asked ~= a[1] then return fail('asked is ' .. asked) end
		if a[2] and a[1] > 0 and plays ~= a[1] then return fail('asked for ' .. a[1] .. ', the device plays ' .. plays) end
		if (hrtf == 1) ~= (plays == 1) then return fail('headphone filters ' .. hrtf .. ' with ' .. plays) end
		if ours ~= 1 then return fail('listener lost') end
		if PSTF_PlaySound(RES, CH) == 0 then return fail('no sound after the change') end
		n = n + 1
		if ASK[n] then PSTF_Speakers(ASK[n][1]) return to('ask') end
		PSTF_Speakers(0, 80)
		to('depth')
	elseif step == 'depth' and ms > 300 then
		if depth ~= 80 or ours ~= 1 then return fail('depth ' .. depth .. ' ours ' .. ours) end
		PSTF_Speakers(2, 30)
		seen = mixers
		to('restart')
	elseif step == 'restart' and ms > 500 then
		PSTF_SoundRestart()
		to('restarted')
	elseif step == 'restarted' and ms > 700 then
		if mixers ~= seen + 1 then return fail('mixers ' .. seen .. ' -> ' .. mixers) end
		if ours ~= 1 or plays ~= 2 then return fail('after a new mixer: ours ' .. ours .. ' plays ' .. plays) end
		if PSTF_PlaySound(RES, CH) == 0 then return fail('no sound after a new mixer') end
		PSTF_Speakers(0, 30)
		note('ok')
		pstfDlgTest = nil
	end
end
