-- scenario: save=000000990 env=PSTF_FEEDBACK_LOG=1 timeout=900
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S152 (coverage plan G18): thieving in a turn-based fight. A thug turns hostile; party AI off, the other party turns
-- end at once; Annah (the thief) does one thing per turn, as the thieving button would order it:
--   1 PickPockets on the nearest neutral with her skill at 0 (fails: the engine turns the victim hostile; it joins)
--   2 PickPockets on the hostile thug, skill 200
--   3 Hide (stealth 200)
--   4 Attack the thug from hiding (a backstab, as vanilla: damage recorded)
--   5 FindTraps
-- One line per turn: what she did, ticks, action used, the target's EA/side. Checks: each but FindTraps (a mode switch,
-- free) is her turn's action and the turn ends (no stuck turn); a neutral she failed to rob joins on the hostile side.
local foe = 0x180018
S.maxFrames = 9000
local annah, step, victim, stepAt, hp0 = -1, 0, -1, nil, nil
local plan = {
	{'pick a neutral (skill 0)', function()
		PSTF_EvalAs(annah, 'ChangeStat(Myself,PICKPOCKET,0,SET)', 0)
		PSTF_EvalAs(annah, 'PickPockets(Nearest([NEUTRAL]))', 0)
	end},
	{'pick the hostile thug (skill 200)', function()
		PSTF_EvalAs(annah, 'ChangeStat(Myself,PICKPOCKET,200,SET)', 1)
		PSTF_EvalAs(annah, 'PickPockets(NearestEnemyOf(Myself))', 0)
	end},
	{'hide (stealth 200)', function()
		PSTF_EvalAs(annah, 'ChangeStat(Myself,STEALTH,200,SET)', 1)
		PSTF_EvalAs(annah, 'Hide()', 0)
	end},
	{'attack from hiding', function() PSTF_EvalAs(annah, 'Attack(NearestEnemyOf(Myself))', 1) end},
	{'find traps', function() PSTF_EvalAs(annah, 'FindTraps()', 1) end},
}
local function hp(id) local _, _, h = PSTF_SpritePos(id, 1) return h or -1 end
S.steps[3] = function()
	annah = S.find('Annah')
	if annah == -1 then return S.fail('no Annah') end
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
end
S.steps[8] = function() PSTF_SetHp(foe, 3000, 3000) S.near(foe, 40, 10) end
S.steps[12] = function() PSTF_MakeEnemy(foe) end
S.tick = function(frame, cur)
	if frame < 14 or annah == -1 then return end
	local changed = S.trackTurns(cur, frame)
	if changed and step > 0 and S.lastTurn(annah) and not S.lastTurn(annah).logged then
		local t = S.lastTurn(annah)
		t.logged = true
		local extra = ''
		if step == 1 then
			local side, _, _, ea = PSTF_Side(victim, 1)
			extra = string.format(', victim %s: EA %s, side %s, in the fight %s', S.hx(victim), tostring(ea), tostring(side), tostring(S.inFight(victim)))
		elseif step == 3 then
			extra = string.format(', state %X', PSTF_State(annah, 1) or 0)
		elseif step == 4 then
			extra = string.format(', thug hp lost %d', hp0 - hp(foe))
		end
		S.note(string.format('Annah %d (%s): %s%s', step, plan[step][1], S.turnText(t), extra))
		-- FindTraps is a mode switch resolved at once (no current action: the economy never sees it), so it is free;
		-- Hide is an action for a tick and takes the turn's action (next to a hostile it fails, as in real time)
		if not t.used and step ~= 5 then S.issue(string.format('%s did not take her action', plan[step][1])) end
		if step == #plan then return S.finish('thieving') end
	end
	if step == 1 and victim ~= -1 and S.frame % 30 == 0 and not S.joined and S.inFight(victim) then
		S.joined = true
		S.note(string.format('the robbed neutral %s joins the fight (tick %d)', S.hx(victim), frame))
	end
	if cur == -1 then return end
	if changed and cur == annah and step < #plan then
		step, stepAt, hp0 = step + 1, frame, hp(foe)
		if step == 1 then
			local before = S.ids()
			victim = -1
			-- the nearest neutral as the engine's Nearest([NEUTRAL]) picks it: whoever's EA turns hostile after the try
			S.neutrals = {}
			for id in pairs(before) do local _, _, _, ea = PSTF_Side(id, 1) if ea and ea >= 31 and ea < 200 then S.neutrals[id] = true end end
		end
		plan[step][2]()
		S.note('Annah\'s turn: ' .. plan[step][1])
	elseif S.isParty(cur) and cur ~= annah then PSTF_EndTurn()
	elseif cur == annah and frame - stepAt > 300 then PSTF_EndTurn() end
	if step == 1 and victim == -1 and S.neutrals then
		for id in pairs(S.neutrals) do local _, _, _, ea = PSTF_Side(id, 1) if ea and ea >= 200 then victim = id S.note('robbed neutral: ' .. S.hx(id) .. ' now EA ' .. ea) break end end
	end
	if hp(foe) < 600 then PSTF_SetHp(foe, 3000, 3000) end
	for i = 0, 7 do local p = PSTF_PartyId(i) local h = hp(p) if h > 0 and h < 100 then PSTF_SetHp(p, 400, 400) end end
end
