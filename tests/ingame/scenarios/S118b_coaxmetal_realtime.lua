-- scenario: save=000700104 env=PSTF_TBC_NOFIGHT=1 timeout=300
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S118b real-time A/B for S118: Coaxmetal's localsarm set to 0 at tick 400 (no fight); when does its IGARM block
-- create a new bdemc10, and how long until globaligspark (set at 600) is back to 0?
local coax, before, seen, spark
S.maxFrames = 1500
S.steps[400] = function()
	coax = S.find('Coaxmetal')
	before = S.ids()
	S.note(string.format('Coaxmetal %s localsarm 1: %s; queue [%s]', S.hx(coax), tostring(S.global('localsarm', 'LOCALS', 1, coax)), PSTF_Queue(coax, 1)))
	PSTF_EvalAs(coax, 'SetGlobal("localsarm","LOCALS",0)')
end
S.steps[600] = function() spark = 600 PSTF_EvalAs(S.tno(), 'SetGlobal("igspark","GLOBAL",1)') end
S.tick = function(frame)
	if before and not seen then
		local id = S.newIn(before)
		if id ~= -1 then seen = true S.note(string.format('real time: new creature %s %d ticks after localsarm = 0; localsarm now 1: %s', S.hx(id), frame - 400, tostring(S.global('localsarm', 'LOCALS', 1, coax)))) end
	end
	if spark and frame > spark + 2 and S.global('igspark', 'GLOBAL', 0) then
		S.note(string.format('real time: globaligspark back to 0 after %d ticks', frame - spark))
		spark = nil
	end
	if frame == 1490 and not seen then S.note('real time: no new creature; localsarm 1: ' .. tostring(S.global('localsarm', 'LOCALS', 1, coax))) end
end
