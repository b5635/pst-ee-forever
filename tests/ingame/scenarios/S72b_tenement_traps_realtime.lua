-- scenario: save=000700083 env=PSTF_TBC_NOFIGHT=1,PSTF_FEEDBACK_LOG=1 timeout=300
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S72b real-time A/B for S72: trap1 armed, the protagonist walks into it (no fight); party HP drops are logged.
local hp, r = {}, nil
S.maxFrames = 900
S.steps[10] = function()
	r = S.region('trap1')
	S.note(string.format('trap1 armed, flags %X', PSTF_SetTrap(r.id, 1, 0)))
	local x, y = r.x - 260, r.y + 120
	PSTF_EvalAs(S.tno(), string.format('JumpToPoint([%d.%d])', x, y), 1)
end
S.steps[40] = function() S.walkInto(S.tno(), r) end
S.tick = function(frame)
	for i = 0, 7 do
		local p = PSTF_PartyId(i)
		if p and p ~= -1 then
			local _, _, h = PSTF_SpritePos(p, 1)
			if hp[p] and h and h < hp[p] then S.note(string.format('real time: %s loses %d HP at tick %d', S.hx(p), hp[p] - h, frame)) end
			hp[p] = h
		end
	end
	if frame == 880 then local q = S.region('trap1') S.note('trap1 after: trapped ' .. q.trapped) end
end
