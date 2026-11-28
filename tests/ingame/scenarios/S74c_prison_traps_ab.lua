-- scenario: save=000700176 env=PSTF_TBC_NOFIGHT=1,PSTF_FEEDBACK_LOG=1 timeout=600
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S74c: S74's exact layout (party beside the trap, a hostile Varg next to them) in real time (walkSpawn realtime).
local hp0, hitAt, enterAt
S.walkSpawn{region = 'Spike Trap 1', from = {-260, 120}, foeAt = {60, 50}, count = 0, watch = 600, foeCre = 'Varg', realtime = true,
	pre = function() local r = S.region('Spike Trap 1') PSTF_SetTrap(r.id, 1, 0) end,
	tick = function(frame, cur, phase)
		local _, _, h = PSTF_SpritePos(S.tno(), 1)
		local r = S.region('Spike Trap 1')
		if phase == 'walking' and not enterAt and r and r.trapped == 0 then enterAt = frame hp0 = h S.note('trap went off at tick ' .. frame .. ', hp ' .. h) end
		if enterAt and not hitAt and h < hp0 then hitAt = frame S.note(string.format('trap damage %d at tick %d (+%d)', hp0 - h, frame, frame - enterAt)) end
	end}
