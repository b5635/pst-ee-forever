-- SPDX-License-Identifier: GPL-2.0-or-later
-- The sounds of statuses ([sound] wear_off, paralyze; StatusSounds in src/modules/tbc/conditions.h), out of a fight:
--   1. two party members held (op 109) in the same tick: one paralysis sound, and it cuts neither a failed save's sound nor is cut;
--   2. both holds run out: one wear-off sound, no second paralysis sound;
--   3. Blessing on and taken off again: silent on, one wear-off sound off;
--   4. [tbc] conditions off: a hold still sounds at its start and its end;
--   5. both switches off: the same hold is silent (the toggle check).
-- Run: tools\itest.ps1 -Save 000000126 -Lua tests\ingame\status_sounds.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'}
--        -Until 'status_sounds: ok|TEST FAIL' -Timeout 120
local n, at, step = 0, 0, 0
local a, b, wear0, par0 = -1, -1, 0, 0
local function switches(v) PSTF_OptSet('sound.wear_off', v) PSTF_OptSet('sound.paralyze', v) end  -- as the options panel does
local function done(m) switches(1) PSTF_OptSet('tbc.conditions', 1) PSTF_Note(m) pstfTestTick = nil end
local function fail(m) done('TEST FAIL: status_sounds: step ' .. step .. ': ' .. m) end
local function counts() local _, _, w, p = PSTF_StatusSounds() return w - wear0, p - par0 end
local function mark() local _, _, w, p = PSTF_StatusSounds() wear0, par0 = w, p end
local function to(s) step, at = s, n mark() end
local function hold(id) PSTF_StatusFxApply(id, 109, 0, 2, 5) end
local function held(id) return PSTF_Conditions(id):find('#Paralyzed') ~= nil end
local function blessed() local _, list = PSTF_Status(a, 1) return tostring(list):find('SPPR101') ~= nil end
-- false while it waits, true once `ticks` have passed and the counts are right
local function after(ticks, wear, par, what)
	if n - at < ticks then return false end
	local w, p = counts()
	if w ~= wear or p ~= par then
		fail(what .. ': wear-off sounds ' .. w .. ' (want ' .. wear .. '), paralysis sounds ' .. p .. ' (want ' .. par .. ')')
		return false
	end
	PSTF_Note('status_sounds: ' .. what .. ': right')
	return true
end

function pstfTestTick()
	n = n + 1
	if n < 60 then return end  -- a creature just met is quiet for a second
	if step == 0 then
		a, b = PSTF_PartyId(0), PSTF_PartyId(1)
		if a == -1 or b == -1 then return fail('need two party members') end
		if PSTF_UiSound('save_failed.wav') == 0 then return fail('the save sound did not play') end
		to(1)
		hold(a) hold(b)
	elseif step == 1 then
		if n - at == 14 then
			if not held(a) or not held(b) then return fail('nobody is held: the test proves nothing') end
			if PSTF_SoundCopies('PFPARLYZ') ~= 1 then return fail('PFPARLYZ playing: ' .. PSTF_SoundCopies('PFPARLYZ')) end
			if PSTF_SoundCopies('PFSAVNO') ~= 1 then return fail('the failed save\'s sound was cut') end
		end
		if after(20, 0, 1, 'two held at once') then to(2) end
	elseif step == 2 then
		if after(200, 1, 0, 'both holds over') then
			if held(a) or held(b) then return fail('still held') end
			to(3)
			PSTF_EvalAs(a, 'ApplySpellRES("SPPR101",Myself)')
		end
	elseif step == 3 then
		if n - at == 60 then
			if not blessed() then return fail('no Blessing on him: the test proves nothing') end
			local w, p = counts()
			if w ~= 0 or p ~= 0 then return fail('a buff that starts made a sound') end
			PSTF_Unapply(a, 'SPPR101')
		end
		if after(100, 1, 0, 'Blessing taken off') then
			PSTF_OptSet('tbc.conditions', 0)
			to(4)
		end
	elseif step == 4 then
		if n - at == 40 then hold(a) end
		if after(240, 1, 1, 'a hold with conditions off') then
			PSTF_OptSet('tbc.conditions', 1)
			switches(0)
			local w, p = PSTF_StatusSounds()
			if w ~= 0 or p ~= 0 then return fail('the options panel does not switch them live') end
			to(5)
		end
	elseif step == 5 then
		if n - at == 40 then hold(a) end
		if n - at == 60 and not held(a) then return fail('nobody is held: the toggle check proves nothing') end
		if after(240, 0, 0, 'both switches off') then done('status_sounds: ok') end
	end
end
