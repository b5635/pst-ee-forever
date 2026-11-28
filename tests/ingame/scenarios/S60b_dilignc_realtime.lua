-- scenario: save=000700130 env=PSTF_TBC_NOFIGHT=1 timeout=300
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S60b real-time A/B for S60: the same timer and bits with no fight; when do Dilignc + HBDYGrd appear?
local setAt, seen
S.maxFrames = 1200
S.steps[8] = function()
	local id = S.find('Dilignc')
	if id ~= -1 then PSTF_EvalAs(id, 'DestroySelf()', 1) end
end
S.steps[400] = function() PSTF_EvalAs(S.tno(), 'SetGlobalTimer("0600_Dilg","AR0600",10)') end
S.steps[404] = function()
	local v = S.globalValue('0600_Status', 'AR0600') or 0
	S.note(string.format('timer %s s left; 0600_Status %d', tostring(S.globalTimer('0600_Dilg', 'AR0600')), v))
	PSTF_EvalAs(S.tno(), string.format('SetGlobal("0600_Status","AR0600",%d)', v + 12))
	local w, r = PSTF_Clocks()
	setAt = {w, r}
end
S.tick = function(frame)
	if setAt and not seen and S.find('Dilignc') ~= -1 then
		seen = true
		local w, r = PSTF_Clocks()
		S.note(string.format('real time: Dilignc appeared %d world / %d real ticks after the bits (frame %d)', w - setAt[1], r - setAt[2], frame))
	end
end
