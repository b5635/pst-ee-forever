-- scenario: save=000000990 env=PSTF_FEEDBACK_LOG=1 timeout=900
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S184 (coverage plan G23): Pacify (SPWI108), a real cast in a crowd. Five Hive thugs turn hostile round the party;
-- Dak'kon (mage level 20) casts it at the nearest in his first turn (an area spell: the engine picks who it takes;
-- op109 hold 50 s, saves vs spell; SPWI108A wakes one that is hurt). Party AI off, party turns end at once. From the
-- cast: per thug and round, its turn (ticks, action, swings) and whether it is pacified (op109). In round cast+2 a
-- pacified thug takes 3 damage. Checks: a pacified thug uses no action in its turns and its turn ends (no stuck
-- turn); the hurt one wakes (op109 gone) and acts in a later turn.
local thugs = {0x180018, 0x1C001C, 0x1F001F, 0x220022, 0x230023}
S.maxFrames = 9000
local dak, cast, castRound, hurt, hurtRound, woke = -1, false, nil, -1, nil, false
local function pacified(id) return PSTF_HasEffect(id, 109) == 1 or PSTF_HasEffect(id, 109) == true end
S.steps[3] = function()
	dak = S.find("Dak'kon")
	if dak == -1 then return S.fail("no Dak'kon") end
	for _, st in ipairs({'LEVEL', 'LEVEL2'}) do PSTF_EvalAs(dak, 'ChangeStat(Myself,' .. st .. ',20,SET)', 0) end
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
end
S.steps[8] = function()
	for i, t in ipairs(thugs) do PSTF_SetHp(t, 300, 300) S.near(t, 60 + 30 * i, -40 + 20 * i) end
end
S.steps[12] = function() for _, t in ipairs(thugs) do PSTF_MakeEnemy(t) end end
S.tick = function(frame, cur)
	if frame < 14 or dak == -1 then return end
	local changed = S.trackTurns(cur, frame)
	local _, round = PSTF_TbcCurrent()
	if changed and cast then
		-- the turn that just ended
		for _, t in ipairs(thugs) do
			local last = S.lastTurn(t)
			if last and not last.logged then
				last.logged = true
				local p = pacified(t)
				S.note(string.format('thug %s turn: %s, pacified %s', S.hx(t), S.turnText(last), tostring(p)))
				if last.wasPac and (last.used or last.swings > 0) then S.issue(string.format('pacified thug %s acted (%s)', S.hx(t), S.turnText(last))) end
				if t == hurt and hurtRound and last.round and last.round > hurtRound and not p and (last.used or last.swings > 0) then woke = true end
			end
		end
	end
	if cur == -1 then return end
	if changed and cur == dak and not cast then
		cast, castRound = true, round
		PSTF_EvalAs(dak, 'SpellNoDec(NearestEnemyOf(Myself),2108)', 1)
		S.note('Pacify cast in round ' .. tostring(round))
	elseif S.isParty(cur) and not (cur == dak and castRound == round) then PSTF_EndTurn()
	elseif cur == dak and S.frame % 60 == 0 then PSTF_EndTurn() end
	if cast and round == castRound + 1 and S.frame % 50 == 0 and not S.listed then
		S.listed = true
		local t = {}
		for _, h in ipairs(thugs) do t[#t + 1] = S.hx(h) .. '=' .. tostring(pacified(h)) end
		S.note('pacified a round after the cast: ' .. table.concat(t, ' '))
	end
	if cast and hurt == -1 and round and round >= castRound + 2 then
		for _, t in ipairs(thugs) do if pacified(t) and cur ~= t then hurt = t break end end
		if hurt ~= -1 then
			hurtRound = round
			PSTF_StatusFxApply(hurt, 12, 3, 0, 0)
			S.note(string.format('thug %s (pacified) takes 3 damage in round %d', S.hx(hurt), round))
		elseif round >= castRound + 2 then hurt = -2 S.note('nobody pacified by round ' .. round) end
	end
	if hurt and hurt > 0 and not S.wokeNote and not pacified(hurt) then
		S.wokeNote = true
		S.note(string.format('thug %s no longer pacified (tick %d)', S.hx(hurt), frame))
	end
	for i = 0, 7 do local p = PSTF_PartyId(i) local _, _, h = PSTF_SpritePos(p, 1) if h and h > 0 and h < 100 then PSTF_SetHp(p, 400, 400) end end
	if cast and round and round >= castRound + 6 then
		if hurt > 0 and not woke then S.issue(string.format('the hurt thug %s did not act again after waking', S.hx(hurt))) end
		return S.finish('6 rounds after Pacify')
	end
end
-- mark at turn start whether the creature was pacified (S.trackTurns closes the record at the turn's end)
local trackOrig = S.trackTurns
S.trackTurns = function(cur, frame)
	local c = trackOrig(cur, frame)
	if c then
		for _, t in ipairs(thugs) do
			local last = S.lastTurn(t)
			if last and last.wasPac == nil then last.wasPac = S.pacAtStart and S.pacAtStart[t] or false end
		end
		S.pacAtStart = S.pacAtStart or {}
		for _, t in ipairs(thugs) do if t == cur then S.pacAtStart[t] = pacified(t) end end
	end
	return c
end
