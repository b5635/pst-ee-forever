-- scenario: save=000700188 env=PSTF_TBC_AUTOPARTY=1 timeout=400
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S182 (coverage plan G22): a save that loads near hostiles nobody of the party can see (AR0901: Gehreleth and the
-- Curst guards behind closed doors). [tbc] start_sees: no fight starts (log `is hostile and near but unseen`);
-- with start_sees=0 (`tools\with_ini.ps1 -Set 'tbc.start_sees=0'`) a fight starts by distance alone and this reports
-- an ISSUE: the toggle check. A fight that does start must move on (3 turn changes within 1500 ticks); nothing faults.
S.maxFrames = 1600
local first, changes, last = nil, 0, -2
S.tick = function(frame, cur)
	if cur ~= -1 and not first then first = frame S.note('first fight turn at tick ' .. frame .. ': ' .. PSTF_TbcState()) end
	if cur ~= last and cur ~= -1 then changes = changes + 1 end
	last = cur
	if frame == 1500 then
		S.note(changes .. ' turn changes in 1500 ticks')
		if first and changes < 3 then S.issue('the fight at load does not move on') end
		if first then S.issue('a fight started with hostiles the party cannot see') end
		return S.finish('fight at load')
	end
end
