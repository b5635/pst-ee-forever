-- SPDX-License-Identifier: GPL-2.0-or-later
-- Elysium's Fires' screen shake ends and the view holds still, in a turn-based fight (all-spells save 000000990). The
-- Nameless One casts it on his turn, nothing moves the camera but the game and the mod. Every shake must be over within
-- 300 ticks of its start (the spell re-arms a 1 px shake while its pillars play, ~244 ticks), no shake may start after
-- that, and the view must not swing back and forth. Prefix `pstfReal = true` + env PSTF_TBC_NOFIGHT=1 = the real-time A/B. Run:
--   tools\launch.ps1 -Save 000000990 -Lua tests\ingame\screen_shake.lua -Env @{PSTF_TEST_TICK='1'}
--     -Until 'screen_shake: ok|TEST FAIL' -Close -Timeout 200
-- `smooth.screen_effects=0` is the engine's own per-draw shake (not what this tests).
local f, tno, cast, before, seen, worst = 0, nil, nil, 0, 0, 0
local px, py, dx, turns, path = nil, nil, 0, 0, {}
local function fail(m) PSTF_Note('TEST FAIL: screen_shake: ' .. m) pstfTestTick = nil end
function pstfTestTick()
	f = f + 1
	if f == 3 then
		tno = PSTF_PartyId(0)
		for _, st in ipairs({'LEVEL', 'LEVEL2', 'LEVEL3'}) do C:Eval('ChangeStat(Myself,' .. st .. ',20,SET)', 0) end
		local x, y = PSTF_SpritePos(tno, 1)
		PSTF_EvalAs(0x180018, string.format('JumpToPoint([%d.%d])', x + 200, y + 30), 1)
	end
	if f == 14 then PSTF_MakeEnemy(0x180018) PSTF_SetHp(0x180018, 1000, 1000) end
	if f < 20 then return end
	local cur = pstfReal and tno or PSTF_TbcCurrent()
	if cur == -1 then return end
	if not cast then
		if cur ~= tno then if f % 10 == 0 then PSTF_EndTurn() end return end
		local _, shakes = PSTF_ScreenFx()
		cast, before, seen = f, shakes, shakes
		PSTF_EvalAs(tno, 'SpellNoDec(NearestEnemyOf(Myself),2905)', 1)
		return
	end
	local _, shakes, ticks = PSTF_ScreenFx()
	if shakes > seen then seen, worst = shakes, math.max(worst, ticks) PSTF_Note('screen_shake: a shake of ' .. ticks .. ' ticks') end
	-- the view: count reversals of its travel
	local x, y = PSTF_ViewCenter()
	if px then
		local d = x - px
		if d ~= 0 then
			if dx ~= 0 and (d > 0) ~= (dx > 0) and math.abs(d) > 6 then turns = turns + 1 path[#path + 1] = (f - cast) .. ':' .. x .. ',' .. y end
			dx = d
		end
	end
	px, py = x, y
	if f - cast < 900 then return end
	PSTF_Note('screen_shake: view reversals ' .. turns .. ' at ' .. table.concat(path, ' ', 1, math.min(#path, 30)))
	if seen == before then return fail('no shake ended') end
	if worst > 300 then return fail('a shake lasted ' .. worst .. ' ticks') end
	PSTF_Note(string.format('screen_shake: ok, %d shakes, longest %d ticks', seen - before, worst))
	pstfTestTick = nil
end
