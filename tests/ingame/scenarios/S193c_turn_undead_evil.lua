-- scenario: save=000700013 env=PSTF_FEEDBACK_LOG=1 timeout=400
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S193c / S193d ([tbc] turn_undead; the same file twice): a priest from the character maker raised to level 8 turns undead against two
-- zombies of level 1 and one raised to level 12. The rolls are 0: the engine destroys (or controls) the two and leaves the third alone.
--   S193c, lawful evil (the necromancer's look): the two are controlled as the engine's own turning does it (opcode 241, 60 s): on the party's side at once, they
--          swing at the third, and are hostile again 12 rounds later.
--   S193d, lawful good (the paladin's look): the two are destroyed.
-- Run:  tools\with_ini.ps1 -Set 'mp.enabled=1' -Run { tools\scenario.ps1 -Id S193c }
local evil = S.id == 'S193c'
local weak, strong = {0x30003, 0x40004}, 0x50005
local all = {weak[1], weak[2], strong}
local priest, asked, turnedAt, turnedRound, before, sounds = -1, nil, nil, nil, nil, nil
local helped, back = {}, {}
local attacks = {[3] = true, [94] = true, [98] = true, [105] = true, [134] = true}  -- ACTION.IDS: Attack, GroupAttack, AttackNoSound, AttackOneRound, AttackReevaluate
S.maxFrames = 9000
local function counts()
	local may, near, n, last = PSTF_TurnUndead(priest)
	local t = {}
	for v in n:gmatch('%d+') do t[#t + 1] = tonumber(v) end
	return {may = may, near = near, tries = t[1], turned = t[2], destroyed = t[3], immune = t[4], controlled = t[5], last = last}
end
S.steps[3] = function()
	PSTF_SharedTurns(0)  -- one at a time, so PSTF_TbcCurrent is whose turn it is
	if game and game:GetPartyAI() then game:ToggleAI() end
	local why = PSTF_CgCreate(evil and 'necromancer' or 'paladin', 4, evil and 13 or 14, 'Vell', 3, 3, 3, 3, 9, 0, 0, evil and 7 or 1, 0, 0, 0, 1, 1, evil and 2 or 4)
	if why ~= '' then return S.fail('the character maker refused her: ' .. why) end
	asked = S.frame
end
local function meet()
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
	PSTF_EvalAs(priest, 'ChangeStat(Myself,LEVEL,8,SET)', 1)
	PSTF_EvalAs(strong, 'ChangeStat(Myself,LEVEL,12,SET)', 1)
	S.afterMeet = S.frame + 25
end
S.tick = function(frame, cur)
	if priest == -1 then
		if not asked then return end
		local last, id = PSTF_CgState()
		if last == 'joined' and S.isParty(id) then priest = id return meet() end
		if frame - asked > 300 then return S.fail('the priest did not join: ' .. tostring(last)) end
		return
	end
	if frame == S.afterMeet - 15 then
		S.near(priest, 30, 30)
		for i, z in ipairs(all) do PSTF_SetHp(z, 300, 300) S.near(z, 50 + 30 * i, -30 + 30 * i) end
	end
	if frame == S.afterMeet then for _, z in ipairs(all) do PSTF_MakeEnemy(z) end end
	if frame <= S.afterMeet then return end
	if S.trackTurns(cur, frame) then S.turnAt = frame end
	if cur == -1 then
		if turnedAt then return S.fail('the fight ended with a hostile zombie standing') end
		if frame - S.afterMeet > 300 then return S.fail('no fight') end
		return
	end
	local _, round, _, used = PSTF_TbcCurrent()
	if cur == priest and not turnedAt then
		if S.seen ~= true then S.seen, S.at = true, frame + 10 return end
		if frame < S.at then return end
		before = counts()
		if before.may ~= 1 or before.near ~= 3 then return S.fail('may ' .. before.may .. ', ' .. before.near .. ' undead in reach') end
		if used == 1 or used == true then return S.fail('her action was used before she did anything') end
		PSTF_TurnUndead(priest, 0)
		sounds = S.sounds()
		if not PSTF_Maneuver('turn') then return S.fail('Turn Undead was refused') end
		turnedAt, turnedRound = frame, round
		S.turns = {}
	elseif turnedAt and frame == turnedAt + 40 then
		S.heard('Turn Undead', sounds, 'ACT_06')
		local now = counts()
		S.note('attempt: ' .. now.last)
		local d = {}
		for _, k in ipairs({'turned', 'destroyed', 'controlled', 'immune'}) do d[k] = now[k] - before[k] end
		S.note(string.format('%d turned, %d destroyed, %d controlled, %d immune', d.turned, d.destroyed, d.controlled, d.immune))
		if d.turned ~= 0 or d.immune ~= 0 or d.destroyed ~= (evil and 0 or 2) or d.controlled ~= (evil and 2 or 0) then S.issue('not what TryToTurn does with these levels') end
		for _, z in ipairs(weak) do
			local side, _, _, ea = PSTF_Side(z)
			S.note(string.format('zombie %s: side %d, EA %d, dead %s, state %X', S.hx(z), side, ea, tostring(S.dead(z)), PSTF_State(z, 1)))
			if evil and side ~= 1 then S.issue('controlled zombie ' .. S.hx(z) .. ' is not on the party side') end
			if not evil and not S.dead(z) then S.issue('zombie ' .. S.hx(z) .. ' is not dead') end
		end
		if PSTF_Side(strong, 1) ~= 2 then S.issue('the strong zombie is not hostile any more') end
		if not evil then return S.finish('the good priest destroyed them') end
	elseif S.isParty(cur) and (not turnedAt or frame > turnedAt + 50) and frame % 15 == 0 then PSTF_EndTurn() end
	if not turnedAt or frame <= turnedAt + 40 then return end
	for _, z in ipairs(weak) do
		local side, target, act = PSTF_Side(z, 1)
		if side == 1 then
			if cur == z and attacks[act] and S.isParty(target) then  -- (idle or walking, the target is still the last one's)
				 S.issue('controlled zombie ' .. S.hx(z) .. ' goes for the party') end
			if cur == z and target == strong and not helped[z] then helped[z] = round S.note('zombie ' .. S.hx(z) .. ' attacks the hostile one in round ' .. round) end
		elseif side == 2 and not back[z] then
			back[z] = round
			S.note('zombie ' .. S.hx(z) .. ' is hostile again in round ' .. round)
			if round - turnedRound < 12 or round - turnedRound > 13 then S.issue('controlled for ' .. (round - turnedRound) .. ' rounds, not 12') end
		end
	end
	if (back[weak[1]] and back[weak[2]]) or round > turnedRound + 15 then
		for _, z in ipairs(weak) do
			if not back[z] then S.issue('zombie ' .. S.hx(z) .. ' never came back') end
			if not helped[z] then S.issue('zombie ' .. S.hx(z) .. ' never fought for the priest') end
		end
		return S.finish('the control is over')
	end
end
