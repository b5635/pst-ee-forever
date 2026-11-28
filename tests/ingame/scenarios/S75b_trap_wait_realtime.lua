-- scenario: save=000700196 env=PSTF_TBC_NOFIGHT=1 timeout=600
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S75b: the real-time run of S75 (the same file below, S.id S75b).
-- S75 (coverage plan G7): a trap whose script waits before it casts. AR1201 Trap1 (1201TRAP: Entered([EA=2]) ->
-- Wait(1); ReallyForceSpell([EA=2], 2401, 7)). The protagonist walks into it on his turn, a Varg fighting the
-- party; S75b is the same layout in real time (walkSpawn realtime). Checks: the trap goes off once, its spell lands
-- about as long after as in real time (the region's Wait runs on world time, never held for a turn).
local realtime = S.id == 'S75b'
local hp0, hitAt, enterAt
S.walkSpawn{region = 'Trap1', from = {-260, 120}, foeAt = {60, 50}, count = 0, watch = 600, foeCre = 'Varg', realtime = realtime,
	pre = function() local r = S.region('Trap1') PSTF_SetTrap(r.id, 1, 0) end,
	tick = function(frame, cur, phase)
		local r = S.region('Trap1')
		local sum = 0
		for i = 0, 7 do
			local p = PSTF_PartyId(i)
			if p and p ~= -1 then local _, _, h = PSTF_SpritePos(p, 1) sum = sum + (h or 0) end
		end
		if phase == 'walking' and not enterAt and r and r.trapped == 0 then enterAt = frame hp0 = sum S.note('trap went off at tick ' .. frame) end
		if enterAt and not hitAt and sum < hp0 then hitAt = frame S.note(string.format('%s: trap damage %d to the party +%d ticks after (turn of %s)', realtime and 'real time' or 'turn-based', hp0 - sum, frame - enterAt, S.hx(cur))) end
	end,
	check = function()
		if not enterAt then S.issue('the trap never went off') end
		if enterAt and not hitAt then S.note('the trap went off and hurt nobody') end
		-- Blacksphere's damage is delayed: real time (S75b) it lands +212 ticks after the trap goes off
		if hitAt and hitAt - enterAt > 260 then S.issue('the trap spell landed ' .. (hitAt - enterAt) .. ' ticks after it went off (real time +212)') end
	end}
