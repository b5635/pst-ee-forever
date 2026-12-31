-- SPDX-License-Identifier: GPL-2.0-or-later
-- The sounds of statuses in a turn-based fight (status_sounds.lua has the rest): a foe held (op 109, 5 s) gives one paralysis sound,
-- silence while it is held, and the wear-off sound when its own round clock ends the hold.
-- Run: tools\itest.ps1 -Save 000000126 -Lua tests\ingame\status_sounds_tbc.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'}
--        -Until 'status_sounds_tbc: ok|TEST FAIL' -Timeout 120
local n, at, step, foe, wear, par, was = 0, 0, 0, -1, 0, 0, 0
local function done(m) PSTF_Note(m) pstfTestTick = nil end
local function fail(m) done('TEST FAIL: status_sounds_tbc: step ' .. step .. ': ' .. m) end
local function held() return PSTF_Conditions(foe):find('#Paralyzed') ~= nil end
function pstfTestTick()
	n = n + 1
	local _, _, w, p = PSTF_StatusSounds()
	if n == 30 then
		foe = PSTF_MakeEnemyNearest()
		if foe == -1 then return fail('no foe') end
		PSTF_SetHp(foe, 900, 900)
	end
	if n < 60 then return end
	if n > 1500 then return fail('took too long') end
	if step == 0 then
		local cur, round = PSTF_TbcCurrent()
		if cur == -1 or not round or round < 1 then return end
		if at == 0 then at = n end
		if n - at < 30 then return end
		wear, par, step, at = w, p, 1, n
		PSTF_StatusFxApply(foe, 109, 0, 2, 5)
	elseif step == 1 then
		if n - at < 20 then return end
		if not held() then return fail('the foe is not held') end
		if p - par ~= 1 then return fail('paralysis sounds: ' .. (p - par)) end
		PSTF_Note('status_sounds_tbc: held in the fight: one sound')
		step = 2
	elseif step == 2 then
		if held() then was = w return end
		step, at = 3, n
	elseif n - at > 30 then
		if p - par ~= 1 then return fail('the paralysis sound played again') end
		if w - was < 1 then return fail('no wear-off sound when the hold ended') end
		done('status_sounds_tbc: ok')
	end
end
