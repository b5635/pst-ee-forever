-- SPDX-License-Identifier: GPL-2.0-or-later
-- [sound] same_sound_once (src/modules/sound), all-spells save 000000990:
--   1. eight starts of one WAV leave three copies playing (same_sound_copies=3, the default); a different WAV is not touched;
--   2. same_sound_copies 1: the same eight starts leave one copy (ten cut: three play already), then back to 3;
--      switched off, the same eight starts play over each other (the old behaviour);
--   3. Grace casts Blessing on the party, off and then on: BLESS03 (its op 174, one per blessed creature) piles up
--      when off and never has a fourth copy when on, with copies cut on the way.
-- tools\itest.ps1 -Save 000000990 -Lua tests\ingame\same_sound.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'}
--   -Until 'same_sound: ok|TEST FAIL'
-- Toggle checks: tools\with_ini.ps1 -Set 'sound.same_sound_once=0' or 'sound.same_sound_copies=1' fails it at once.
local LONG, OTHER, CH = 'VV828', 'VV856', 14  -- PST Revoiced lines, several seconds; MONSTER: no "clear on play"
local BLESS = 'BLESS03'
local f, step, at, grace, most, cuts0, off_most = 0, 'setup', 0, nil, 0, 0, 0
local function note(m) PSTF_Note('same_sound: ' .. m) end
local function fail(m) PSTF_Note('TEST FAIL: same_sound: ' .. m) pstfTestTick = nil end
local function to(s) step, at = s, f end
local function cuts() local _, _, n = PSTF_SameSound() return n end
local function eight() for _ = 1, 8 do PSTF_PlaySound(LONG, CH) end return PSTF_SoundCopies(LONG) end
local function bless(on, nextStep)
	PSTF_SameSound(on)
	most, cuts0 = 0, cuts()
	PSTF_EvalAs(grace, 'SpellNoDec(Myself,1101)', 1)
	to(nextStep)
end

function pstfTestTick()
	f = f + 1
	if f < 30 then return end
	if step == 'setup' then
		local on, hooked, _, _, copies = PSTF_SameSound()
		if on ~= 1 or hooked ~= 1 then return fail('not on (on ' .. on .. ', hook ' .. hooked .. ')') end
		if copies ~= 3 then return fail('copies limit ' .. tostring(copies) .. ' at the start, expected 3') end
		grace = PSTF_FindActor('Grace')
		if not grace or grace == -1 then return fail('no Grace in this save') end
		if PSTF_PlaySound(OTHER, CH) == 0 then return fail(OTHER .. ' does not play') end
		local c0 = cuts()
		local n, other = eight(), PSTF_SoundCopies(OTHER)
		note('on: ' .. n .. ' copies of ' .. LONG .. ', ' .. (cuts() - c0) .. ' cut, ' .. other .. ' of ' .. OTHER)
		if n ~= 3 then return fail(n .. ' copies of ' .. LONG .. ', expected 3') end
		if cuts() - c0 ~= 5 then return fail((cuts() - c0) .. ' cut, expected 5') end
		if other ~= 1 then return fail('the other sound was cut too') end
		_, _, _, _, copies = PSTF_SameSound(1, 1)
		if copies ~= 1 then return fail('copies limit ' .. tostring(copies) .. ', expected 1') end
		c0 = cuts()
		n = eight()
		note('1 copy allowed: ' .. n .. ' copies of ' .. LONG .. ', ' .. (cuts() - c0) .. ' cut')
		if n ~= 1 then return fail(n .. ' copies of ' .. LONG .. ' with 1 allowed, expected 1') end
		if cuts() - c0 ~= 10 then return fail((cuts() - c0) .. ' cut with 1 allowed, expected 10') end
		PSTF_SameSound(1, 3)
		PSTF_SameSound(0)
		n = eight()
		note('off: ' .. n .. ' copies of ' .. LONG)
		if n < 8 then return fail('off: ' .. n .. ' copies, expected 8 or more') end
		to('quiet')
	elseif step == 'quiet' then
		if f - at > 20 then bless(0, 'off') end
	elseif step == 'off' or step == 'on' then
		most = math.max(most, PSTF_SoundCopies(BLESS))
		if f - at < 260 then return end
		local n = cuts() - cuts0
		note('Blessing, ' .. step .. ': at most ' .. most .. ' copies of ' .. BLESS .. ', ' .. n .. ' cut')
		if step == 'off' then
			if most < 4 then return fail('Blessing never played four copies with the switch off: nothing to cut') end
			off_most = most
			return bless(1, 'on')
		end
		if most ~= 3 then return fail(most .. ' copies of ' .. BLESS .. ' at once, expected 3') end
		if n < 1 then return fail('no copy was cut') end
		note('ok (' .. off_most .. ' -> ' .. most .. ')')
		pstfTestTick = nil
	end
end
