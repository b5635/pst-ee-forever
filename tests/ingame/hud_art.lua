-- SPDX-License-Identifier: GPL-2.0-or-later
-- Look test for the turn strip and hover-card art (tools/make_hud_bams.py): a fight with manual party turns; the hover
-- card stays on an enemy (PSTF_HoverAt at its feet); the first party member whose turn comes attacks it (hourglass while
-- the action runs, then the red gem "No actions left"). Asserts the strip's state functions flip as the art expects;
-- look at the PSTF_SHOT_DIR shots for the art itself.
--   tools\launch.ps1 -Save 000000126 -Lua tests\ingame\hud_art.lua -Env @{PSTF_TEST_TICK='1'; PSTF_SHOT_DIR='<dir>'; PSTF_SHOT_EVERY_MS='300'} -Until 'hud_art: ok|TEST FAIL' -Close -Timeout 240
local f, enemy, stage, t0 = 0, -1, 'start', 0
local ex, ey = 0, 0
local saw = {free = false, wait = false, no = false}
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) pstfTestTick = nil end
function pstfTestTick()
	f = f + 1
	if f == 3 then
		enemy = PSTF_MakeEnemyNearest()
		if enemy == -1 then return fail('no creature to make hostile') end
		PSTF_SetHp(enemy, 1000, 1000)
		ex, ey = PSTF_SpritePos(enemy)
		return
	end
	if enemy == -1 then return end
	PSTF_HoverAt(math.floor(ex), math.floor(ey))
	local id = PSTF_TbcCurrent()
	if not pstfTbc or not pstfTbc.on then
		if f > 600 then fail('no fight') end
		return
	end
	if pstfActionFree() then saw.free = true end
	if pstfActWaitOn() then saw.wait = true end
	if pstfActNoOn() then saw.no = true end
	if stage == 'start' and pstfParty() and pstfActionFree() and f > 120 then
		PSTF_EvalAs(id, 'Attack(NearestEnemyOf(Myself))', 1)
		stage, t0 = 'attack', f
		PSTF_Note(string.format('hud_art: party member %X attacks (hourglass frame %d, move frame %d, hp frame %d)', id,
			pstfHourglassFrame(), pstfMoveFrame(), pstfHovHpFrame()))
	elseif stage == 'attack' and pstfActNoOn() then
		stage, t0 = 'used', f
		PSTF_Note('hud_art: no actions left (red gem)')
	elseif stage == 'used' and f - t0 > 60 then
		if not (saw.free and saw.wait and saw.no) then
			return fail(string.format('strip states seen: free %s wait %s no %s', tostring(saw.free), tostring(saw.wait), tostring(saw.no)))
		end
		PSTF_Note('hud_art: ok')
		pstfTestTick = nil
	elseif stage ~= 'used' and f > 2400 then
		fail('stage ' .. stage .. ' timed out')
	end
end
