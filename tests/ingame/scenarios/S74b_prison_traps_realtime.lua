-- scenario: save=000700176 env=PSTF_TBC_NOFIGHT=1,PSTF_FEEDBACK_LOG=1 timeout=400
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S74b real time: each AR0702 trap (Missile Trap 1/2, Frisbee Trap 1, Spike Trap 1, Acid Trap 1) armed and walked
-- into by the protagonist (300 ticks each); which ones hurt him (vanilla reference for S74). Save 176: in 178 the
-- traps were sprung, and re-arming the trapped word alone gives a trap that fires but casts nothing.
local traps = {'Missile Trap 1', 'Frisbee Trap 1', 'Spike Trap 1', 'Acid Trap 1', 'Missile Trap 2'}
local k, t0, hp0 = 0, 0, nil
S.maxFrames = 1700
S.tick = function(frame)
	local tno = S.tno()
	if frame == 10 or (k > 0 and frame - t0 == 300) then
		if k > 0 then
			local _, _, h = PSTF_SpritePos(tno, 1)
			local r = S.region(traps[k])
			S.note(string.format('real time: %s: trapped %d after, protagonist lost %d HP', traps[k], r.trapped, hp0 - h))
		end
		k = k + 1
		if k > #traps then return S.finish('swept') end
		local r = S.region(traps[k])
		PSTF_SetTrap(r.id, 1, 0)
		PSTF_SetHp(tno, 200, 200)
		local _, _, h0 = PSTF_SpritePos(tno, 1)
		hp0 = h0
		PSTF_EvalAs(tno, string.format('JumpToPoint([%d.%d])', r.x - 200, r.y + 80), 1)
		t0 = frame
	end
	if k > 0 and frame - t0 == 30 then S.walkInto(tno, traps[k]) end
end
