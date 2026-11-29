-- scenario: save=000000126 env=PSTF_FEEDBACK_LOG=1,PSTF_DLG_TEST=1,PSTF_TBC_NOFIGHT=1 timeout=300
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S188 (coverage plan G23): Knock (SPWI215, op125 unlock in an area round the target) near a locked door in a fight.
-- The Hive door nearest the Nameless One is locked (difficulty 50, PSTF_SetLock), he stands next to it (mage level 20)
-- and a thug turns hostile; in his first turn he casts Knock at the door (its script name: a cast at himself reaches
-- creatures only). Party AI off. Checks: the cast is his turn's action and the turn ends; the door is unlocked after it (PSTF_Locks locked 0);
-- our lock-roll panel never opens for it (PSTF_LockState state none).
local foe = 0x220022
S.maxFrames = 5000
local tno, door, cast, castRound, castAt = nil, nil, false, nil, nil
local function doors()
	local t = {}
	for id, kind, locked, diff, x, y, name in PSTF_Locks(S.tno(), 4000):gmatch('(%-?%d+):(%a+):(%d):(%d+):(%-?%d+),(%-?%d+):([^;]*);') do
		t[#t + 1] = {id = tonumber(id), kind = kind, locked = tonumber(locked), diff = tonumber(diff), x = tonumber(x), y = tonumber(y), name = name}
	end
	return t
end
local function doorNow() for _, d in ipairs(doors()) do if d.id == door.id then return d end end end
S.steps[3] = function()
	tno = S.tno()
	PSTF_EvalAs(tno, 'SetNamelessClass(MAGE)', 1)
	for _, st in ipairs({'LEVEL', 'LEVEL2', 'LEVEL3'}) do PSTF_EvalAs(tno, 'ChangeStat(Myself,' .. st .. ',20,SET)', 0) end
	for _, d in ipairs(doors()) do if d.kind == 'door' then door = d break end end
	if not door then return S.fail('no door near the party') end
	if not PSTF_SetLock(door.id, 1, 50) then return S.fail('PSTF_SetLock failed') end
	PSTF_EvalAs(tno, string.format('JumpToPoint([%d.%d])', door.x - 60, door.y + 30), 1)
	S.note(string.format('door %s (%s) at %d,%d locked, difficulty 50', S.hx(door.id), door.name, door.x, door.y))
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
end
S.steps[10] = function() PSTF_SetHp(foe, 3000, 3000) S.near(foe, 50, 20) end
S.steps[14] = function() PSTF_MakeEnemy(foe) end
S.tick = function(frame, cur)
	if frame < 16 or not door then return end
	local changed = S.trackTurns(cur, frame)
	local _, round = PSTF_TbcCurrent()
	local st = PSTF_LockState():match('state=(%S+)')
	if st and st ~= 'none' then S.issue('the lock roll panel opened for Knock (' .. PSTF_LockState() .. ')') end
	if cast and changed and S.lastTurn(tno) and S.lastTurn(tno).round == castRound and not S.done1 then
		S.done1 = true
		local d = doorNow()
		S.note(string.format('his Knock turn: %s; door locked %s', S.turnText(S.lastTurn(tno)), tostring(d and d.locked)))
		if not S.lastTurn(tno).used then S.issue('the Knock cast did not take his action') end
		if d and d.locked ~= 0 then S.issue('the door is still locked after Knock') end
		return S.finish('Knock')
	end
	if S.id == 'S188b' then  -- the real-time A/B (env PSTF_TBC_NOFIGHT=1): cast at tick 40, look at 240
		if frame == 40 then S.c0 = PSTF_Casts(tno) or 0 PSTF_EvalAs(tno, 'SpellNoDec("' .. door.name .. '",2215)', 1) S.note('real time: Knock cast at the door') end
		if frame == 240 then local d = doorNow() S.note(string.format('real time: casts %d, door locked %s', (PSTF_Casts(tno) or 0) - S.c0, tostring(d and d.locked))) return S.finish('real-time Knock') end
		return
	end
	if cur == -1 then return end
	if changed and cur == tno and not cast then
		cast, castRound, castAt = true, round, frame
		S.c0 = PSTF_Casts(tno) or 0
		PSTF_EvalAs(tno, 'SpellNoDec("' .. door.name .. '",2215)', 1)  -- at the door by its script name
		S.note('Knock cast in round ' .. tostring(round))
	elseif S.isParty(cur) and cur ~= tno then PSTF_EndTurn()
	elseif cur == tno and cast and ((PSTF_Casts(tno) or 0) > S.c0 and frame - castAt > 120 or frame - castAt > 400) then PSTF_EndTurn() end
	local _, _, hf = PSTF_SpritePos(foe, 1)
	if hf and hf < 600 then PSTF_SetHp(foe, 3000, 3000) end
	for i = 0, 7 do local p = PSTF_PartyId(i) local _, _, h = PSTF_SpritePos(p, 1) if h and h > 0 and h < 100 then PSTF_SetHp(p, 400, 400) end end
end
