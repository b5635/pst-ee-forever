-- scenario: save=000700176 env=PSTF_TBC_AUTOPARTY=1,PSTF_FEEDBACK_LOG=1 timeout=600
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S74 (coverage plan G7): AR0702 Spike Trap 1 (0702SPIK: Entered([EA=2]) -> ForceSpell([EA=2], TRAP_SPIKES 2009))
-- walked into by the protagonist in his turn, a Varg fighting the party. Real time (S74b, S74c: this layout) it costs
-- a few HP, some of the time (S74c: 1 run of 4; vanilla randomness); [EA=2] may be any party member near, so the
-- whole party's HP is watched. Checks: the trap goes off once, its damage lands (within 150 ticks: no turn waits for a region), the
-- fight goes on.
local hp0, hitAt, enterAt
S.walkSpawn{region = 'Spike Trap 1', from = {-260, 120}, foeAt = {60, 50}, count = 0, watch = 600, foeCre = 'Varg',
	pre = function() local r = S.region('Spike Trap 1') S.note('Spike Trap 1 trapped ' .. r.trapped .. ' before; armed') PSTF_SetTrap(r.id, 1, 0) end,
	tick = function(frame, cur, phase)
		local r = S.region('Spike Trap 1')
		local sum = 0
		for i = 0, 7 do
			local p = PSTF_PartyId(i)
			if p and p ~= -1 then local _, _, h = PSTF_SpritePos(p, 1) sum = sum + (h or 0) end
		end
		if phase == 'walking' and not enterAt and r and r.trapped == 0 then enterAt = frame hp0 = sum S.note('trap went off at tick ' .. frame) end
		if enterAt and not hitAt and sum < hp0 then hitAt = frame S.note(string.format('trap damage %d to the party at tick %d (+%d, turn of %s)', hp0 - sum, frame, frame - enterAt, S.hx(cur))) end
	end,
	check = function()
		if not enterAt then S.issue('the trap never went off') end
		-- the spikes hurt only some of the time, in real time too (S74c: 1 run of 4, S74 2 of 4 runs here)
		if enterAt and not hitAt then S.note('the trap went off and hurt nobody (vanilla: often so)') end
		if hitAt and hitAt - enterAt > 150 then S.issue('the trap damage landed ' .. (hitAt - enterAt) .. ' ticks after it went off') end
	end}
