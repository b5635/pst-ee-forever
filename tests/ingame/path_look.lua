-- SPDX-License-Identifier: GPL-2.0-or-later
-- Look of the movement line ([tbc] path_glow): the first party member's turn, the cursor held at a few spots round him, one
-- screenshot each with the HUD.
--   tools\launch.ps1 -Save 000000126 -Lua tests\ingame\path_look.lua -Env @{PSTF_TEST_TICK='1'; PSTF_SHOT_DIR='<dir>';
--     PSTF_SHOT_EVERY_MS='500'} -Until 'path_look: ok|TEST FAIL' -Close
-- (night: -Save 000000166)
local thug = 0x180018
local frames, me, at, k = 0, -1, 0, 0
local spots = {{220, 40}, {-260, 120}, {380, 180}, {-420, 60}, {600, 240}}
function pstfTestTick()
	frames = frames + 1
	if frames == 2 then
		local x, y = PSTF_SpritePos(PSTF_PartyId(0), 1)
		PSTF_EvalAs(thug, string.format('JumpToPoint([%d.%d])', math.floor(x + 170), math.floor(y - 60)), 1)
		return
	end
	if frames == 8 then PSTF_MakeEnemy(thug) PSTF_SetHp(thug, 1000, 1000) return end
	if frames < 12 then return end
	local cur = PSTF_TbcCurrent()
	if cur == -1 then
		if frames > 900 then PSTF_Note('TEST FAIL: path_look: no fight') pstfTestTick = nil end
		return
	end
	if me == -1 then
		for i = 0, 7 do if PSTF_PartyId(i) == cur then me, at = cur, frames end end
		if me ~= -1 then PSTF_CenterOn(me) end
		return
	end
	if cur ~= me then PSTF_Note('TEST FAIL: path_look: the turn ended') pstfTestTick = nil return end
	if (frames - at) % 30 == 5 then
		k = k + 1
		if k == #spots + 2 then PSTF_PreviewAt(-1, -1) PSTF_Note('path_look: ok') pstfTestTick = nil return end
		local x, y = PSTF_SpritePos(me, 1)
		if k <= #spots then
			PSTF_PreviewAt(math.floor(x + spots[k][1]), math.floor(y + spots[k][2]))
		else
			local tx, ty = PSTF_SpritePos(thug, 1)
			PSTF_PreviewAt(math.floor(tx), math.floor(ty))
		end
	elseif (frames - at) % 30 == 28 then
		PSTF_Note(string.format('path_look: spot %d: %d ft, "%s", pv "%s"', k, pstfTbc.pathFt or 0, pstfPathText(), pstfTbc.pv or '?'))
	end
end
