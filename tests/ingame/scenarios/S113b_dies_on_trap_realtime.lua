-- scenario: save=000700178 env=PSTF_TBC_NOFIGHT=1,PSTF_FEEDBACK_LOG=1 timeout=300
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S113b real-time A/B for S113: Acid Trap 1 armed, Annah at 1 HP walks into it (no fight); HP and the trap logged.
local hp, r, annah = {}, nil, nil
S.maxFrames = 900
S.steps[10] = function()
	annah = S.find('Annah')
	r = S.region('Acid Trap 1')
	S.note(string.format('trap armed, flags %X', PSTF_SetTrap(r.id, 1, 0)))
	PSTF_EvalAs(annah, string.format('JumpToPoint([%d.%d])', r.x - 260, r.y + 120), 1)
end
S.steps[40] = function() PSTF_SetHp(annah, 1, 48) S.walkInto(annah, r) end
S.tick = function(frame)
	for i = 0, 7 do
		local p = PSTF_PartyId(i)
		if p and p ~= -1 then
			local _, _, h = PSTF_SpritePos(p, 1)
			if hp[p] and h and h < hp[p] then S.note(string.format('real time: %s loses %d HP at tick %d', S.hx(p), hp[p] - h, frame)) end
			hp[p] = h
		end
	end
	if frame == 880 then local q = S.region('Acid Trap 1') S.note('trap after: trapped ' .. q.trapped) end
end
