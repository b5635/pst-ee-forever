-- SPDX-License-Identifier: GPL-2.0-or-later
-- A spell whose effects carry no name (Shroud of Shadows) shows as itself, never as an earlier one (Guardian Mantle), out of a fight:
--   1  Shroud, then Guardian Mantle, then Shroud again 10 s later (Mantle's timed sounds are still queued for 50 s)
--   2  the save is loaded (the clock goes back) and Shroud is cast: a player's report of 2026-12-29
--   tools\launch.ps1 -Save 000000990 -Lua tests\ingame\load_status.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'load_status: ok|TEST FAIL' -Close -Timeout 200
-- All steps are reported before it fails.
local SAVE = '000000990-PSTF-AllSpells'
local f, step, at, me, bad = 0, 1, 0, nil, {}
local function icons()
	local _, list = PSTF_Status(me, 1)
	return list or ''
end
local function level() for _, st in ipairs({'LEVEL', 'LEVEL2', 'LEVEL3'}) do C:Eval('ChangeStat(Myself,' .. st .. ',20,SET)', 0) end end
local function cast(n) PSTF_EvalAs(me, 'SpellNoDec(Myself,' .. n .. ')', 1) end
local function check(what, shroud, mantle)
	local l = icons()
	local s, m = l:find('SPWI408') ~= nil, l:find('SPWI704') ~= nil
	local ok = s == shroud and m == mantle
	PSTF_Note(string.format('load_status: %s: %s, icons [%s]', what, ok and 'right' or 'WRONG', l))
	if not ok then bad[#bad + 1] = what end
end
-- {frames to wait after the step before, what to do}; about 30 frames a second
local steps = {
	{10, level},
	{60, function() cast(2408) end},
	{180, function() check('Shroud', true, false) end},
	{600, function() cast(2704) end},  -- the first Shroud is over (20 s at most)
	{240, function() check('Guardian Mantle after it', false, true) end},
	{60, function() cast(2408) end},
	{180, function() check('Shroud while the Mantle is up', true, true) end},
	{30, function() loadScreen:LoadGame(SAVE) end},
	{120, level},
	{60, function() cast(2408) end},
	{180, function() check('Shroud after a load', true, false) end},
}
function pstfTestTick()
	f = f + 1
	me = PSTF_PartyId(0)
	if not me or me == -1 then return end
	if f - at < steps[step][1] then return end
	at = f
	steps[step][2]()
	step = step + 1
	if step > #steps then
		pstfTestTick = nil
		if #bad > 0 then return PSTF_Note('TEST FAIL: load_status: ' .. table.concat(bad, '; ')) end
		PSTF_Note('load_status: ok')
	end
end
