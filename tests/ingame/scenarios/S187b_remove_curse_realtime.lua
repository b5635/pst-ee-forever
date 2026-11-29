-- scenario: save=000000990 env=PSTF_FEEDBACK_LOG=1,PSTF_TBC_NOFIGHT=1 timeout=300
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S187 (coverage plan G23): Remove Curse (SPPR307, op26) in a fight. Before it the Nameless One wears the cursed
-- Mempa's Biting Ring (JRING, item flag 0x10, ring slot 4) and an unequip (XEquipItem off) leaves it on. A thug turns
-- hostile; in her first turn Grace (priest level 14) casts Remove Curse on him (Player1); in his next turn he takes the
-- ring off. Party AI off. Records whether he wears it (his AC) before, after the cast and after the unequip; checks the cast
-- is made and is Grace's action (her turn ends normally); the ring's fate after it is the engine's (S187b: it stays on
-- in real time too).
local foe = 0x180018
S.maxFrames = 6000
local tno, grace, phase, castRound, offRound = nil, -1, 'wear', nil, nil
-- worn = his AC is the ring's 2 points off his base (the ring: op0 AC 2 while equipped; S131 measures items the same way)
local ac0 = nil
local function ac() return tonumber((PSTF_Stat(tno, 2) or ''):match('-?%d+')) end
local function wears() return ac0 ~= nil and ac() ~= ac0 end
local rt = S.id == 'S187b'
S.steps[3] = function()
	tno, grace = S.tno(), S.find('Fall-from-Grace')
	if grace == -1 then return S.fail('no Grace') end
	PSTF_EvalAs(grace, 'ChangeStat(Myself,LEVEL,14,SET)', 1)
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
	ac0 = ac()
	PSTF_EvalAs(tno, 'GiveItemCreate("JRING",Myself,0,0,0)', 1)
	PSTF_EvalAs(tno, 'XEquipItem("JRING",Myself,4,TRUE)', 0)
end
S.steps[20] = function()
	S.note(string.format('wears the ring: %s (AC %s -> %s)', tostring(wears()), tostring(ac0), tostring(ac())))
	PSTF_EvalAs(tno, 'XEquipItem("JRING",Myself,4,FALSE)', 1)
end
S.steps[40] = function()
	S.note('after an unequip before Remove Curse: wears the ring ' .. tostring(wears()) .. ' (cursed: it stays)')
	if not rt then PSTF_SetHp(foe, 3000, 3000) S.near(foe, 40, 10) end
end
S.steps[44] = function() if not rt then PSTF_MakeEnemy(foe) end end
S.steps[60] = function() if rt then phase = 'cast' PSTF_EvalAs(grace, 'SpellNoDec(Player1,1307)', 1) S.note('real time: Remove Curse cast') end end
S.steps[260] = function() if rt then S.note('real time, after the cast: wears the ring ' .. tostring(wears())) PSTF_EvalAs(tno, 'XEquipItem("JRING",Myself,4,FALSE)', 1) end end
S.steps[300] = function() if rt then S.note('real time, after the unequip: wears the ring ' .. tostring(wears())) return S.finish('real-time Remove Curse') end end
S.tick = function(frame, cur)
	if rt or frame < 46 or grace == -1 then return end
	local changed = S.trackTurns(cur, frame)
	if S.c0 then S.castsSeen = (PSTF_Casts(grace) or 0) - S.c0 end
	local _, round = PSTF_TbcCurrent()
	if changed and phase == 'cast' and S.lastTurn(grace) and S.lastTurn(grace).round == castRound and not S.gnote then
		S.gnote = true
		S.note('Grace\'s cast turn: ' .. S.turnText(S.lastTurn(grace)) .. '; wears the ring ' .. tostring(wears()))
	end
	if cur == -1 then return end
	if changed and cur == grace and phase == 'wear' then
		phase, castRound = 'cast', round
		PSTF_EvalAs(grace, 'SpellNoDec(Player1,1307)', 1)
		S.c0, S.t0 = PSTF_Casts(grace) or 0, frame
		S.note('Grace casts Remove Curse on the Nameless One in round ' .. tostring(round))
	elseif changed and cur == tno and phase == 'cast' and round > castRound then
		phase, offRound = 'off', round
		PSTF_EvalAs(tno, 'XEquipItem("JRING",Myself,4,FALSE)', 1)
		S.note('his turn in round ' .. round .. ': takes the ring off')
	elseif phase == 'off' and cur ~= tno then
		local off = not wears()
		S.note('after his unequip: wears the ring ' .. tostring(not off) .. ', his turn ' .. S.turnText(S.lastTurn(tno)))
		-- (vanilla: in real time, S187b, the scripted unequip leaves the cursed ring on after Remove Curse too)
		if S.castsSeen == 0 then S.issue('Grace never cast Remove Curse') end
		return S.finish('Remove Curse')
	elseif S.isParty(cur) and not (cur == grace and castRound == round) and not (cur == tno and phase == 'off') then PSTF_EndTurn()
	elseif cur == grace and ((PSTF_Casts(grace) or 0) > S.c0 and frame - S.t0 > 90 or frame - S.t0 > 400) then PSTF_EndTurn()  -- a touch spell: she walks first
	elseif cur == tno and S.frame % 60 == 0 then PSTF_EndTurn() end
	local _, _, hf = PSTF_SpritePos(foe, 1)
	if hf and hf < 600 then PSTF_SetHp(foe, 3000, 3000) end
	for i = 0, 7 do local p = PSTF_PartyId(i) local _, _, h = PSTF_SpritePos(p, 1) if h and h > 0 and h < 100 then PSTF_SetHp(p, 400, 400) end end
end
