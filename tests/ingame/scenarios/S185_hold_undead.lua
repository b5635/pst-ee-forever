-- scenario: save=000700013 env=PSTF_FEEDBACK_LOG=1 timeout=1200
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S185 (coverage plan G23): Hold Undead (SPWI307) in a Mortuary fight (AR0202, walkthrough save 700013). Three zombie
-- workers turn hostile round the Nameless One (made a mage by SetNamelessClass,
-- level 20); he casts it at the nearest in his first turn (op185
-- hold: 105-120 s at caster level 20 = 21-24 rounds, 1d3 undead; save vs spell for some). Party AI off, Morte's turns end at once. Per zombie and round:
-- its turn and whether it is held. Checks: a held zombie uses no action and its turn ends; the hold lasts its rounds
-- on the round clock (one round off per turn) and then the zombie acts again (by round cast+26).
local zombies = {0x30003, 0x40004, 0x50005}
S.maxFrames = 20000
local tno, cast, castRound, heldEver = nil, false, nil, {}
local startHeld = {}
-- held = the spell's status icon on it (its op185 hold is not in PSTF_HasEffect's list)
local function held(id) local _, list = PSTF_Status(id, 1) return (list or ''):find('SPWI307', 1, true) ~= nil end
S.steps[3] = function()
	tno = S.tno()
	PSTF_EvalAs(tno, 'SetNamelessClass(MAGE)', 1)  -- a fighter in the Mortuary: his mage level counts only as a mage
	for _, st in ipairs({'LEVEL', 'LEVEL2', 'LEVEL3'}) do PSTF_EvalAs(tno, 'ChangeStat(Myself,' .. st .. ',20,SET)', 0) end
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
end
S.steps[8] = function() for i, z in ipairs(zombies) do PSTF_SetHp(z, 300, 300) S.near(z, 50 + 30 * i, -30 + 30 * i) end end
S.steps[12] = function() for _, z in ipairs(zombies) do PSTF_MakeEnemy(z) end end
S.tick = function(frame, cur)
	if frame < 14 or not tno then return end
	local changed = S.trackTurns(cur, frame)
	local _, round = PSTF_TbcCurrent()
	if changed then
		for _, z in ipairs(zombies) do
			local last = S.lastTurn(z)
			if cast and last and not last.logged then
				last.logged = true
				local h = startHeld[z] or false
				S.note(string.format('zombie %s turn: %s, held at its start %s', S.hx(z), S.turnText(last), tostring(h)))
				if h and (last.used or last.swings > 0) then S.issue(string.format('held zombie %s acted (%s)', S.hx(z), S.turnText(last))) end
				if heldEver[z] and not h and (last.used or last.swings > 0) and not heldEver[z].free then
					heldEver[z].free = last.round
					S.note(string.format('zombie %s acts again in round %s (held from round %s)', S.hx(z), tostring(last.round), tostring(heldEver[z].from)))
				end
			end
			if z == cur then
				startHeld[z] = held(z)
				if startHeld[z] and not heldEver[z] then heldEver[z] = {from = round} end
			end
		end
	end
	if S.castAt and frame - S.castAt == 60 then for _, z in ipairs(zombies) do S.note(string.format('zombie %s effects 60 ticks after the cast: %s', S.hx(z), tostring(PSTF_StatusFxEffects(z)))) end end
	if cur == -1 then return end
	if changed and cur == tno and not cast then
		cast, castRound = true, round
		PSTF_EvalAs(tno, 'SpellNoDec(NearestEnemyOf(Myself),2307)', 1)
		S.note('Hold Undead cast in round ' .. tostring(round))
		S.castAt = frame
	elseif S.isParty(cur) and not (cur == tno and castRound == round) then PSTF_EndTurn()
	elseif cur == tno and S.frame % 60 == 0 then PSTF_EndTurn() end
	for i = 0, 7 do local p = PSTF_PartyId(i) local _, _, h = PSTF_SpritePos(p, 1) if h and h > 0 and h < 100 then PSTF_SetHp(p, 400, 400) end end
	if cast and round and round >= castRound + 26 then
		local n, back = 0, 0
		for _, z in ipairs(zombies) do if heldEver[z] then n = n + 1 if heldEver[z].free then back = back + 1 end end end
		S.note(string.format('%d zombie(s) held, %d acted again after the hold', n, back))
		for _, z in ipairs(zombies) do
			if heldEver[z] and not heldEver[z].free then S.issue(string.format('zombie %s held from round %s still not acting at round %d', S.hx(z), tostring(heldEver[z].from), round)) end
		end
		return S.finish('26 rounds after Hold Undead')
	end
end
