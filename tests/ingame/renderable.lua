-- SPDX-License-Identifier: GPL-2.0-or-later
-- A creature the engine does not draw (sprite +0x3910, action SetRenderable) gets nothing of ours either, and no fight.
--   1. Two Hive thugs: one burns (PSTF_StatusFxPlay) while shown, then is hidden: the skip counter grows, the log names
--      the feature; shown again it stops growing.
--   2. Hidden and hostile beside the party: no fight starts. Shown: the fight starts.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\renderable.lua -Env @{PSTF_TEST_TICK='1'} -Until 'renderable: ok|TEST FAIL' -Close
local f, foe, tno, s0 = 0, 0x140014, nil, 0
local function fail(m) PSTF_Note('TEST FAIL: renderable: ' .. m) pstfTestTick = nil end
function pstfTestTick()
	f = f + 1
	if f == 5 then
		tno = PSTF_PartyId(0)
		foe = 0x220022
		local x, y = PSTF_SpritePos(tno, 1)
		PSTF_EvalAs(foe, string.format('JumpToPoint([%d.%d])', x + 90, y + 10), 1)
	elseif f == 30 then
		local r = PSTF_Renderable(foe)
		if r ~= 1 then return fail('the thug is not renderable to begin with: ' .. tostring(r)) end
		PSTF_StatusFxPlay(foe, 'burn')
	elseif f == 40 then
		local _, s = PSTF_Renderable(foe)
		if s ~= 0 then return fail('skips while everyone is shown: ' .. s) end
		PSTF_EvalAs(foe, 'SetRenderable(Myself,FALSE)', 1)
	elseif f == 60 then
		local r, s = PSTF_Renderable(foe)
		if r ~= 0 then return fail('SetRenderable(FALSE) left the flag at ' .. tostring(r)) end
		if s <= 0 then return fail('its status effect was still drawn') end
		PSTF_MakeEnemy(foe)
	elseif f == 160 then
		-- its friends in the street turn hostile with it and may start a fight: the hidden one is in none
		local side = PSTF_Side(foe)
		PSTF_Note('renderable: side of the hidden thug ' .. tostring(side))
		if side ~= 0 then return fail('a hidden creature is in a fight (side ' .. tostring(side) .. ')') end
		PSTF_EvalAs(foe, 'SetRenderable(Myself,TRUE)', 1)
	elseif f == 180 then
		local r
		r, s0 = PSTF_Renderable(foe)
		if r ~= 1 then return fail('SetRenderable(TRUE) left the flag at ' .. tostring(r)) end
	elseif f == 300 then
		local cur = PSTF_TbcCurrent()
		local _, s = PSTF_Renderable(foe)
		PSTF_Note(string.format('renderable: skips %d -> %d after it is shown again, fight: turn of %X', s0, s, cur))
		if s ~= s0 then return fail('still skipped after it is shown again') end
		if PSTF_Side(foe) ~= 2 then return fail('the hostile is in no fight once it is shown') end
		PSTF_Note('renderable: ok')
		pstfTestTick = nil
	end
end
