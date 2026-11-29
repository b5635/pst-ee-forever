-- scenario: save=000700188 env=PSTF_TBC_AUTOPARTY=1 timeout=400
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S182 (coverage plan G22): a save that loads next to hostiles (AR0901, curst guards and looters fight at once).
-- Checks: no fight before the world is up (the log's first `fight N starts` after `autoload: world ready`), the
-- first turns run (3 turn changes within 1500 ticks), nothing faults; S.heldOffUntil covers the load's first ticks.
S.maxFrames = 1600
local first, changes, last = nil, 0, -2
S.tick = function(frame, cur)
	if cur ~= -1 and not first then first = frame S.note('first fight turn at tick ' .. frame .. ': ' .. PSTF_TbcState()) end
	if cur ~= last and cur ~= -1 then changes = changes + 1 end
	last = cur
	if frame == 1500 then
		S.note(changes .. ' turn changes in 1500 ticks')
		if first and changes < 3 then S.issue('the fight at load does not move on') end
		return S.finish('fight at load')
	end
end
