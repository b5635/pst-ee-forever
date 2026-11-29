-- scenario: save=000000990 env=PSTF_FEEDBACK_LOG=1,PSTF_TBC_NOFIGHT=1 timeout=300
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S186 (coverage plan G23): Speak with Dead (SPPR304, an out-of-combat talk spell) cast at a corpse during a fight.
-- A thug turns hostile; Annah dies of a damage effect in round 1; in Grace's next turn (priest level 14) she casts it at
-- Annah's corpse (PlayerN: Hive thugs have no script name to target). Party AI off, other party turns end at once.
-- Records: the cast (feedback), whether a dialogue opens (the corpse's own dialogue, if any), the dialogue's close (stepped) and the fight going on after it.
-- Checks: no stuck turn, the fight runs on or ends as the engine decides, no turn waits on a dialogue that is gone.
local foe, corpse = 0x180018, -1  -- the corpse: Annah (a dead party member is targeted by slot; Hive thugs have no script name)
S.maxFrames = 6000
local grace, killed, cast, castRound, sawDialog, after = -1, false, false, nil, false, 0
S.steps[3] = function()
	grace = S.find('Fall-from-Grace')
	corpse = S.find('Annah')
	if grace == -1 then return S.fail('no Grace') end
	PSTF_EvalAs(grace, 'ChangeStat(Myself,LEVEL,14,SET)', 1)
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
end
S.steps[8] = function() PSTF_SetHp(foe, 3000, 3000) S.near(foe, 40, 10) end
S.steps[12] = function() PSTF_MakeEnemy(foe) end
S.tick = function(frame, cur)
	if frame < 14 or grace == -1 then return end
	local changed = S.trackTurns(cur, frame)
	local _, round = PSTF_TbcCurrent()
	local rt = S.id == 'S186b'  -- the real-time A/B (env PSTF_TBC_NOFIGHT=1): kill at tick 40, cast at 100
	if rt and frame == 100 and not cast then
		cast = true
		PSTF_EvalAs(grace, string.format('SpellNoDec(Player%d,1304)', S.slotOf(corpse) + 1), 1)
		S.note("real time: Grace casts Speak with Dead at Annah's corpse")
	end
	if (cur ~= -1 or (rt and frame == 40)) and not killed then
		killed = true
		PSTF_SetHp(corpse, 1, 400)
		PSTF_StatusFxApply(corpse, 12, 50, 0, 0)
		S.note('Annah takes 50 damage at 1 HP')
	end
	if PSTF_InDialog() == 1 and not sawDialog then
		sawDialog = true
		S.note(string.format('a dialogue opened at tick %d (turn of %s)', frame, S.hx(cur)))
	end
	if cast then after = after + 1 end
	if cast and after == 600 then
		S.note(string.format('600 ticks after the cast: dialogue seen %s, in dialogue now %d, current %s, fighters %d',
			tostring(sawDialog), PSTF_InDialog(), S.hx(cur), S.fighters()))
		return S.finish('Speak with Dead')
	end
	if cur == -1 then return end
	if changed and cur == grace and killed and S.dead(corpse) and not cast then
		cast, castRound = true, round
		PSTF_EvalAs(grace, string.format('SpellNoDec(Player%d,1304)', S.slotOf(corpse) + 1), 1)
		S.note(string.format("Grace casts Speak with Dead at Annah's corpse (Player%d) in round %s", S.slotOf(corpse) + 1, tostring(round)))
	elseif S.isParty(cur) and not (cur == grace and castRound == round) then PSTF_EndTurn()
	elseif cur == grace and S.frame % 60 == 0 then PSTF_EndTurn() end
	local _, _, hf = PSTF_SpritePos(foe, 1)
	if hf and hf < 600 then PSTF_SetHp(foe, 3000, 3000) end
	for i = 0, 7 do local p = PSTF_PartyId(i) local _, _, h = PSTF_SpritePos(p, 1) if p ~= corpse and h and h > 0 and h < 100 then PSTF_SetHp(p, 400, 400) end end
end
