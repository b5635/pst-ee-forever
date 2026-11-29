-- scenario: save=000000990 env=PSTF_FEEDBACK_LOG=1 timeout=700
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S183/S160 (coverage plan G23): Raise Dead (SPPR502) mid-fight. Annah dies of a damage effect in round 1 (she leaves
-- the order, S47); in her next turn Fall-from-Grace (priest level 14) casts Raise Dead on her (SpellNoDec(PlayerN,
-- 1502)); party AI off, the other party turns end at once. Checks: she is alive after it (the spell: 50 % HP), she is a
-- combatant again and gets a turn of her own in a later round (turn order card back), no stuck turn.
local foe = 0x180018
S.maxFrames = 7000
local annah, grace, slot, killed, deadSeen, raised, raisedRound, aliveNote = -1, -1, -1, false, false, false, nil, false
S.steps[3] = function()
	annah, grace = S.find('Annah'), S.find('Fall-from-Grace')
	if annah == -1 or grace == -1 then return S.fail('Annah or Grace missing') end
	slot = S.slotOf(annah)
	PSTF_EvalAs(grace, 'ChangeStat(Myself,LEVEL,14,SET)', 1)
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
end
S.steps[8] = function() PSTF_SetHp(foe, 3000, 3000) S.near(foe, 40, 10) end
S.steps[12] = function() PSTF_MakeEnemy(foe) end
S.tick = function(frame, cur)
	if frame < 14 or annah == -1 then return end
	local changed = S.trackTurns(cur, frame)
	local _, round = PSTF_TbcCurrent()
	if cur ~= -1 and not killed then
		killed = true
		PSTF_SetHp(annah, 1, 400)
		PSTF_StatusFxApply(annah, 12, 60, 0, 0)
		S.note('Annah takes 60 damage at 1 HP in round ' .. tostring(round))
	end
	if killed and not deadSeen and S.dead(annah) then
		deadSeen = true
		S.note(string.format('Annah dead (tick %d), in the fight: %s, fighters %d', frame, tostring(S.inFight(annah)), S.fighters()))
	end
	if raised and not aliveNote and not S.dead(annah) then
		aliveNote = true
		local _, _, h = PSTF_SpritePos(annah, 1)
		S.note(string.format('Annah alive again: hp %d, state %X, in the fight: %s', h or -1, PSTF_State(annah, 1) or 0, tostring(S.inFight(annah))))
	end
	if raised and changed and cur == annah then
		S.note('Annah\'s turn in round ' .. tostring(round) .. ' (raised in round ' .. tostring(raisedRound) .. ')')
		return S.finish('Annah raised and back in the order')
	end
	if raised and round and raisedRound and round > raisedRound + 3 then
		S.issue(string.format('Annah raised in round %d gets no turn by round %d (alive %s, in fight %s)', raisedRound, round,
			tostring(not S.dead(annah)), tostring(S.inFight(annah))))
		return S.finish('no turn for Annah')
	end
	if cur == -1 then
		if raised and aliveNote and S.frame % 300 == 0 then S.note('no fight running') end
		return
	end
	if changed and cur == grace and deadSeen and not raised then
		raised, raisedRound = true, round
		PSTF_EvalAs(grace, string.format('SpellNoDec(Player%d,1502)', slot + 1), 1)
		S.note(string.format('Grace casts Raise Dead on Player%d in round %s', slot + 1, tostring(round)))
	elseif S.isParty(cur) and cur ~= grace then PSTF_EndTurn()
	elseif cur == grace and not (raised and raisedRound == round) then PSTF_EndTurn()
	elseif cur == grace and S.frame % 60 == 0 then PSTF_EndTurn() end  -- her cast turn ends once the spell lets it
	local _, _, hf = PSTF_SpritePos(foe, 1)
	if hf and hf < 600 then PSTF_SetHp(foe, 3000, 3000) end
	for i = 0, 7 do local p = PSTF_PartyId(i) local _, _, h = PSTF_SpritePos(p, 1) if p ~= annah and h and h > 0 and h < 100 then PSTF_SetHp(p, 400, 400) end end
end
