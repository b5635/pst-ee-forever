-- SPDX-License-Identifier: GPL-2.0-or-later
-- A creature's own effects are drawn over it, whatever its place in the frame's draw order (they were hidden by the creature itself
-- at some places: the shader compared the place read from the 8 bit map without a margin). Everybody in view gets a cold hit; each
-- one's own pixels must not hide it.
-- To compare by eye: gate and nogate must show the same people covered by ice; the numbers are in tests/tools/test_own_effects.py.
--   tools\itest.ps1 -Save 000000126 -Lua tests\ingame\own_effects.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'own_effects: ok|TEST FAIL'
-- (no fight: everybody stands still). Shots: logs\own_effects_{gate,nogate}.bmp, the same frame but for the gate.
local f, who = 0, {}
function pstfTestTick()
	f = f + 1
	if f == 10 then
		for s in PSTF_ActorRefs():gmatch('(%-?%d+),%-?%d+;') do
			local id = tonumber(s)
			if PSTF_SpritePos(id, 1) then who[#who + 1] = id PSTF_StatusFxHit(id, 2, 12) end
		end
	elseif f == 18 then PSTF_LightShot('pst_forever/logs/own_effects_gate.bmp', 1)
	elseif f == 19 then PSTF_Occlusion(0)
	elseif f == 20 then PSTF_LightShot('pst_forever/logs/own_effects_nogate.bmp', 1)
	elseif f == 21 then PSTF_Occlusion(1)
	elseif f == 26 then
		pstfTestTick = nil
		for _, id in ipairs(who) do
			local slot = PSTF_OcclusionSlot(id)
			local x, y = PSTF_SpritePos(id, 1)
			if slot >= 0 then PSTF_Note(string.format('own_effects: %X slot %d at %d,%d', id, slot, x, y)) end
		end
		PSTF_Note('own_effects: ok')
	end
end
