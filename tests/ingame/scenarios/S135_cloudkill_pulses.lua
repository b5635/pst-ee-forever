-- scenario: save=000000990 env=PSTF_FEEDBACK_LOG=1 timeout=900
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S135 (coverage plan G23/G3): lingering spells in a turn-based fight, hits on one creature per round. The Nameless
-- One (level 20) casts at a thug next to him (level 20, 3000 HP: Cloudkill's death part spares it); the party AI is
-- off and every other party turn ends at once, so each HP drop of the thug is the spell's. One line per hit: round
-- and whose turn; a summary per round. S.id picks the spell (copy this file to S135c_* / S135s_*):
--   S135  Cloudkill SPWI501: PST's CPsSpellCloudKill is one sweep (the PRO's 10 x 75-tick repeat is unused): 1 hit.
--   S135c Conflagration SPWI902: the flames burn in the burning creature's own turn (their source is the creature
--         they sit on): about one hit per round, two when a burning neighbour's turn also reaches it.
--   S135s Swarm Curse SPWI212: one pulse per round, in the caster's turn.
local foe = 0x180018
local spell = ({S135 = 2501, S135c = 2902, S135s = 2212})[S.id] or 2501
S.maxFrames = 9000
local tno, cast, lastHp, castRound = nil, false, nil, nil
local hits, inFoeTurn, inCaster, byRound = 0, 0, 0, {}
local function hp(id) local _, _, h = PSTF_SpritePos(id, 1) return h or -1 end
S.steps[3] = function()
	tno = S.tno()
	for _, st in ipairs({'LEVEL', 'LEVEL2', 'LEVEL3'}) do PSTF_EvalAs(tno, 'ChangeStat(Myself,' .. st .. ',20,SET)', 0) end
	PSTF_EvalAs(foe, 'ChangeStat(Myself,LEVEL,20,SET)', 1)
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
end
S.steps[8] = function() PSTF_SetHp(foe, 3000, 3000) S.near(foe, 40, 10) end
S.steps[12] = function() PSTF_MakeEnemy(foe) end
S.tick = function(frame, cur)
	if frame < 14 or not tno then return end
	local _, round = PSTF_TbcCurrent()
	local h = hp(foe)
	if h <= 0 then return S.fail('the thug died (hp ' .. h .. ')') end
	if cast and lastHp and h < lastHp then
		hits = hits + 1
		byRound[round] = (byRound[round] or 0) + 1
		local who = cur == foe and 'thug' or (cur == tno and 'caster' or S.hx(cur))
		if cur == foe then inFoeTurn = inFoeTurn + 1 elseif cur == tno then inCaster = inCaster + 1 end
		S.note(string.format('hit %d: thug hp %d -> %d in round %d, %s turn', hits, lastHp, h, round or -1, who))
		if byRound[round] > 2 then S.issue(string.format('%d hits on the thug in round %d', byRound[round], round)) end
	end
	lastHp = h
	if cur == -1 then return end
	if cur == tno and not cast then
		cast, castRound = true, round
		PSTF_EvalAs(tno, 'SpellNoDec(NearestEnemyOf(Myself),' .. spell .. ')', 1)
		S.note('spell ' .. spell .. ' cast in round ' .. tostring(round) .. ', thug hp ' .. h)
	elseif S.isParty(cur) and (cur ~= tno or (cast and S.frame % 40 == 0)) then
		PSTF_EndTurn()  -- every other party turn ends at once; the caster's turn ends when its spell lets it
	end
	if h < 600 then PSTF_SetHp(foe, 3000, 3000) lastHp = 3000 end
	if cast and round and round >= castRound + 13 then
		local t = {}
		for r = castRound, castRound + 12 do t[#t + 1] = tostring(byRound[r] or 0) end
		S.note(string.format('%d hits on the thug in 13 rounds: %d in its own turns, %d in the caster\'s, per round %s',
			hits, inFoeTurn, inCaster, table.concat(t, ',')))
		if spell == 2501 and hits ~= 1 then S.issue(hits .. ' Cloudkill hits (PST CPsSpellCloudKill sweeps once)') end
		if spell == 2212 and inFoeTurn > 0 then S.issue('a Swarm Curse pulse outside its caster\'s turn') end
		return S.finish('13 rounds after the cast')
	end
end
