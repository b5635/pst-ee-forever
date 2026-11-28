-- scenario: save=000700104 env=PSTF_TBC_AUTOPARTY=1 timeout=600
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S118 (coverage plan G2): a creature's own script creating an impassable creature mid-fight. Coaxmetal (script
-- IGARM): Global(localsarm,0) -> ForceSpellRESNoFeedback(Myself,"igarm"), CreateCreatureImpassable("bdemc10"
-- [850.800]), SetGlobal(localsarm,1); GlobalGT(globaligspark,0) -> ForceSpellRESNoFeedback("bdemc10","igspark"),
-- globaligspark = 0. Coaxmetal is made hostile; after a round its localsarm is set back to 0 (queued on it: runs at
-- its turn, as its own script would) and globaligspark = 1. Real time (S118b): no new bdemc10 (the save's arm is
-- there; localsarm 0 creates none), the spark block runs 29 ticks later. Turn-based: no creature either, and the
-- spark block runs in Coaxmetal's own turn (a held creature's script runs at its turn); no stuck turn or walker.
local coax
S.varSpawn{count = 0, foe = function() coax = S.find('Coaxmetal') return coax end, foeAt = {150, 40}, watch = 2400,
	set = function(foe)
		S.watch[foe] = true
		PSTF_EvalAs(foe, 'SetGlobal("localsarm","LOCALS",0)')
	end,
	check = function(sp)
		for id in pairs(sp) do
			local _, _, _, ea, sn = PSTF_Side(id)
			S.note(string.format('created %s (%s) EA %s, in fight %s', S.hx(id), tostring(sn), tostring(ea), tostring(S.inFight(id))))
		end
		if S.sparkSet and not S.sparkDone then S.issue('globaligspark never went back to 0 (the spark block did not run)') end
		PSTF_WalkStuck()
	end}
local inner = S.tick
S.tick = function(frame, cur, started)
	if not S.sparkSet and coax and frame > 300 and next(S.ids()) and S.find('bdemc10') ~= -1 then
		S.sparkSet = frame
		PSTF_EvalAs(S.runner(), 'SetGlobal("igspark","GLOBAL",1)')
		S.note('globaligspark = 1 at tick ' .. frame .. ' (turn of ' .. S.hx(cur) .. ')')
	end
	if S.sparkSet and not S.sparkDone and frame > S.sparkSet + 5 and S.global('igspark', 'GLOBAL', 0) then
		S.sparkDone = frame
		S.note(string.format('globaligspark back to 0 at tick %d, %d ticks later (turn of %s)', frame, frame - S.sparkSet, S.hx(cur)))
		if coax and cur ~= coax then S.issue('the spark block ran outside the turn of Coaxmetal (turn of ' .. S.hx(cur) .. ')') end
	end
	return inner(frame, cur, started)
end
