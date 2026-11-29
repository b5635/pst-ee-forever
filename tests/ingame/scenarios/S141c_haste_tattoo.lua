-- scenario: save=000000126 env=PSTF_TBC_NOFIGHT=1 timeout=300
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S141c: see S141b (the same file below; S.id picks the Anarchist Tattoo).
-- S141b: the real-time A/B of S141 (no fight). The Nameless One walks 700 px right, then left, each walk timed in
-- ticks: plain, then hasted (op 16), then slowed (op 40: cancels haste; then op 40 again: slowed). One line per
-- walk: px walked and ticks to arrive (or 400 ticks). Shows whether a hasted creature walks at all and how fast.
-- S141c: haste from the game's own source instead (the Anarchist Tattoo ANTAT, op 16 while worn, slot 39), no slow.
S.maxFrames = 4000
local tno, phase, t0, x0, walk, label = nil, 'wait', 0, nil, 0, 'plain'
local plan = {{'plain'}, {'plain'}, {'hasted', 16}, {'hasted'}, {'slow cancels haste', 40}, {'slowed', 40}, {'slowed'}}
S.steps[10] = function() tno = S.tno() S.home = {S.pos(tno)} phase = 'go' end
S.tick = function(frame, cur)
	if not tno or phase == 'wait' then return end
	if phase == 'go' then
		walk = walk + 1
		if walk > #plan then return S.finish('real-time walks') end
		local p = plan[walk]
		label = p[1]
		if p[2] == 16 and S.id == 'S141c' then
			PSTF_EvalAs(tno, 'GiveItemCreate("ANTAT",Myself,0,0,0)', 1)
			PSTF_EvalAs(tno, 'XEquipItem("ANTAT",Myself,39,TRUE)', 0)
		elseif p[2] and not (S.id == 'S141c' and p[2] == 40) then PSTF_StatusFxApply(tno, p[2], 0, 0, 120) end
		x0 = {S.pos(tno)}
		local tx = S.home[1] + ((walk % 2 == 1) and 700 or 0)
		PSTF_EvalAs(tno, string.format('MoveToPoint([%d.%d])', tx, S.home[2]), 1)
		phase, t0 = 'walking', frame
	elseif phase == 'walking' and frame - t0 > 3 then
		local x, y = S.pos(tno)
		local act, busy = PSTF_Action(tno, 1)
		if (frame - t0 > 10 and (act == 0 or act == nil)) or frame - t0 >= 400 then
			S.note(string.format('walk %d (%s): %.0f px in %d ticks, state %X', walk, label,
				math.sqrt((x - x0[1]) ^ 2 + (y - x0[2]) ^ 2), frame - t0, PSTF_State(tno, 1) or 0))
			phase = 'go'
		end
	end
end
