-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test for [voice] speed (src/engine/voice_speed.cpp, src/modules/voice/voice_speed.cpp): voice lines spoken faster.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\voice_speed.lua
--      -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'} -Until 'voice_speed: ok|TEST FAIL' -Close -Timeout 200
-- Linux: python3 tests/linux/ingame.py GAME HOME --only voice_speed (same save and env).
-- 1. speed 100: examine 828 (Mortuary corpse, VV828) plays as recorded: no line made shorter, its time is measured.
-- 2. speed 150: the same line is gone from NARRATIO after two thirds of that time.
-- 3. a dialogue (DMORTE, voiced): its first line is made shorter too, and no voice line's samples were missed.
-- 4. toggle check: speed 100 again, the line takes its whole time.
-- Listen too: the voice must sound as before, only quicker (not higher), and start and end without a click.
local function note(s) PSTF_Note(s) end
local function now() return Infinity_GetClockTicks() end
local phase, t, keep, normal, speaker, before = 'start', now(), 100, 0, -1, 0
local function go(p) phase, t = p, now() end
local function done() PSTF_VoiceSpeed(keep) pstfDlgTest = nil end
local function fail(msg) note('TEST FAIL: ' .. msg) done() end
local function state(tag)
	local pct, hooks, sped, unseen, failed, from, to, work = PSTF_VoiceSpeed()
	note(string.format('voice_speed: %s: %d %%, hooks %d, made shorter %d, not seen %d, refused %d, last %d -> %d ms, %.1f ms of work',
		tag, pct, hooks, sped, unseen, failed, from, to, work))
	return sped, unseen, failed, from, to, hooks
end
-- ms the examine line takes, nil while it plays
local function took()
	if PSTF_VoiceCount(0) > 0 then return nil end
	return now() - t
end

function pstfDlgTest()
	local ms = now() - t
	if phase == 'start' then
		if ms < 1500 then return end
		for s = 1, 7 do
			local id = PSTF_PartyId(s)
			if id ~= -1 then speaker = id end
		end
		if speaker == -1 then return fail('need a party member besides the Nameless One') end
		if PSTF_VoiceCount(0) ~= 0 then return fail('a voice plays before the test') end
		keep = PSTF_VoiceSpeed()
		PSTF_VoiceSpeed(100)
		before = state('100')
		if not PSTF_Examine(828) then return fail('PSTF_Examine could not build a STR_RES') end
		if PSTF_VoiceCount(0) == 0 then return fail('examine 828 did not play') end
		go('normal')
	elseif phase == 'normal' then
		normal = took()
		if not normal then return end
		if normal < 1000 then return fail('the line took only ' .. normal .. ' ms: nothing to measure') end
		if state('as recorded, ' .. normal .. ' ms') ~= before then return fail('100 % made a line shorter') end
		PSTF_VoiceSpeed(150)
		PSTF_Examine(828)
		go('fast')
	elseif phase == 'fast' then
		local fast = took()
		if not fast then return end
		local sped, unseen, failed, from, to, hooks = state('150 %, ' .. fast .. ' ms')
		if hooks ~= 1 then return fail('the hooks did not go in (see the log)') end
		if sped ~= before + 1 or unseen ~= 0 or failed ~= 0 then return fail('the line was not made shorter') end
		if math.abs(to - from / 1.5) > 40 then return fail('from ' .. from .. ' to ' .. to .. ' ms is not two thirds') end
		if math.abs(fast - normal / 1.5) > 250 then return fail(fast .. ' ms at 150 %, want about ' .. math.floor(normal / 1.5)) end
		PSTF_EvalAs(speaker, 'StartDialogOverride("DMORTE",Protagonist)', 1)
		go('dialogue')
	elseif phase == 'dialogue' then
		if PSTF_DlgNode() == 0 or ms < 700 then
			if ms > 6000 then return fail('the dialogue did not open') end
			return
		end
		local sped, unseen = state('dialogue open, voices on its channel ' .. PSTF_VoiceCount(7))
		if PSTF_VoiceCount(7) < 1 then return fail('no dialogue voice on channel 7 (DMORTE line unvoiced?)') end
		if sped < before + 2 or unseen ~= 0 then return fail('the first line of the dialogue was not made shorter') end
		PSTF_VoiceSpeed(100)
		before = sped
		PSTF_Examine(828)
		go('off')
	elseif phase == 'off' then
		local again = took()
		if not again then return end
		if state('100 again, ' .. again .. ' ms') ~= before then return fail('100 % made a line shorter') end
		if math.abs(again - normal) > 250 then return fail(again .. ' ms at 100 %, want about ' .. normal) end
		note('voice_speed: ok')
		done()
	end
end
