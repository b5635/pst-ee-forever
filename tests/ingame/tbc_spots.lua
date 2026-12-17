-- SPDX-License-Identifier: GPL-2.0-or-later
-- Attack spots for a ranged attacker ([tbc] attack_spots; src/modules/tbc/attack_spot.h): Nordom shoots at a foe the others
-- stand round (save 000000200). His engine path runs on to the foe through them; it must not count as blocked beyond the spot
-- he shoots from, and no detour may take him up to the foe. Each of his turns he starts from another place.
-- Per turn: how far he walked and how far from the foe he swung. On: he never ends a turn that he began more than 8 cells off
-- within 4 cells of the foe, and he attacks in each. Prefix `pstfSpotsOff = true`: the old way (for the comparison).
--   tools\itest.ps1 -Save 000000200 -Lua tests\ingame\tbc_spots.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'} -Until 'tbc_spots: ok|TEST FAIL' -Timeout 500
local f, foe, nord, was, turns, bad, near = 0, -1, -1, nil, 0, {}, 0
local AT = {{-560,0},{560,0},{0,420},{0,-420},{-420,300},{420,300},{420,-300},{-420,-300}}
local function note(t) PSTF_Note('tbc_spots: ' .. t) end
local function cells(a, b)
	local x, y = PSTF_SpritePos(a, 1)
	local u, v = PSTF_SpritePos(b, 1)
	if not x or not u then return 99 end
	return math.max(math.abs(x - u) / 16, math.abs(y - v) / 12)
end
function pstfTestTick()
	f = f + 1
	if f == 2 then
		nord = PSTF_FindActor('Nordom')
		foe = PSTF_MakeEnemyNearest()
		if not nord or nord == -1 or foe == -1 then pstfTestTick = nil return PSTF_Note('TEST FAIL: tbc_spots: no Nordom or no foe') end
		PSTF_AttackSpots(pstfSpotsOff and 0 or 1)
	end
	if f < 3 then return end
	if f % 10 == 3 then PSTF_SetHp(foe, 900, 900) PSTF_SetHp(nord, 300, 300) end
	if f > 20000 then pstfTestTick = nil return PSTF_Note('TEST FAIL: tbc_spots: timeout') end
	local cur = PSTF_TbcCurrent()
	if cur == -1 then return end
	if cur == nord then
		if not was then
			was = {jump = AT[turns % #AT + 1], t = 0, from = 0, swung = false, spots = select(2, PSTF_AttackSpots()), rr = select(2, PSTF_SmartPath())}
		end
		was.t = was.t + 1
		local _, swung = PSTF_TbcAttacks()
		if swung and swung > 0 then was.swung = true end
		if was.t == 1 then  -- a free action: it lands before he picks his attack
			local fx, fy = PSTF_SpritePos(foe, 1)
			PSTF_EvalAs(nord, string.format('JumpToPoint([%d.%d])', fx + was.jump[1], fy + was.jump[2]), 1)
		end
		if was.t <= 5 then was.from = cells(nord, foe) was.x, was.y = PSTF_SpritePos(nord, 1) end
	elseif was then
		turns = turns + 1
		local d = cells(nord, foe)
		local x, y = PSTF_SpritePos(nord, 1)
		note(string.format('turn %d: from %d,%d (%.0f cells) to %d,%d (%.0f cells), %s, %d re-routes, %d spots', turns, was.x, was.y, was.from, x, y, d,
			was.swung and 'shot' or 'no shot', select(2, PSTF_SmartPath()) - was.rr, select(2, PSTF_AttackSpots()) - was.spots))
		if was.from > 8 and d <= 4 then near = near + 1 bad[#bad + 1] = 'turn ' .. turns .. ': walked up to the foe' end
		if not was.swung then bad[#bad + 1] = 'turn ' .. turns .. ': no shot' end
		was = nil
		if turns >= 8 then
			pstfTestTick = nil
			note(string.format('%d turns, %d ended beside the foe', turns, near))
			if #bad > 0 then return PSTF_Note('TEST FAIL: tbc_spots: ' .. #bad .. ' bad: ' .. bad[1]) end
			return note('ok')
		end
	end
end
