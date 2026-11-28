-- scenario: save=000700091 env=PSTF_TBC_AUTOPARTY=1 timeout=500
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S58 (coverage plan G2): a spawn given a script at once. AR0508: !BitCheck(0508_Status,AR0508,1) &
-- GlobalLT(Mantuok_Dead_KAPUTZ,1) -> BitSet, CreateCreature("Mantuok",[1047.3021]), ForceAIScript("Mantuok",
-- "0508mant",7). The party fights a Varg ~230 px from that point; mid-fight the bit is cleared and the variable set 0.
-- Mantuok appears once (neutral, EA 128: he does not join by himself). Then the protagonist is ordered to attack him
-- at his turn start (the party AI replaces the order at once): Mantuok, targeted, joins on the hostile side. His own
-- turns run 0508mant (See([EA=2]) -> FaceObject: the forced script) and, as a neutral whose script chose nothing,
-- he stands ([tbc] neutral_stands; before, he was ordered to attack the party every turn: real time he stands).
local function jump()
	for i = 0, 7 do
		local p = PSTF_PartyId(i)
		if p and p ~= -1 then PSTF_EvalAs(p, string.format('JumpToPoint([%d.%d])', 1260 + 40 * i, 3000 + 20 * i), 1) end
	end
end
S.steps[8] = jump
S.varSpawn{count = 1, foeCre = 'Varg', foeAt = {60, 50}, watch = 1500,
	set = function()
		S.clearBit{'0508_Status', 'AR0508', 1}
		PSTF_EvalAs(S.runner(), 'SetGlobal("Mantuok_Dead_KAPUTZ","GLOBAL",0)')
	end,
	check = function(sp)
		for id in pairs(sp) do
			local _, _, _, ea, sn = PSTF_Side(id)
			S.note(string.format('spawn %s script name %s EA %s, in fight %s', S.hx(id), tostring(sn), tostring(ea), tostring(S.inFight(id))))
			if not S.inFight(id) and ea == 255 then S.issue('Mantuok is hostile but not in the fight') end
		end
		for id in pairs(sp) do
			local x, y = S.pos(id)
			if math.abs(x - 1040) + math.abs(y - 3012) > 30 then S.issue(string.format('Mantuok walked to %d,%d (a neutral whose script chose nothing was ordered to attack)', x, y)) end
		end
		S.note('FaceObject (0508mant See block) seen in his queue: ' .. tostring(S.faced == true) .. ' (an instant: seen only when sampled in time)')
	end}
local inner = S.tick
local man, ordered, prev
S.tick = function(frame, cur, started)
	local start = cur ~= prev
	prev = cur
	if not man and frame > 450 then
		local id = S.find('Mantuok')
		if id ~= -1 then man = id S.watch[id] = true end
	end
	if man and not ordered and cur == S.tno() and start then  -- at his turn start, before the party AI picks
		ordered = frame
		PSTF_EvalAs(S.tno(), 'Attack("Mantuok")', 1)
		S.note('protagonist attacks Mantuok at tick ' .. frame)
	end
	if man and not S.faced and string.find(tostring(PSTF_Queue(man, 1)), 'FaceObject') then
		S.faced = true
		S.note('Mantuok queue [FaceObject] at tick ' .. frame .. ' (0508mant)')
	end
	return inner(frame, cur, started)
end
