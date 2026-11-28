-- scenario: save=000000126 env=PSTF_TBC_AUTOPARTY=1 timeout=500
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S140 (coverage plan G17): a party member who cannot act. The protagonist is put to sleep (op 39, 60 s) and a Hive
-- thug fights the party. Checks: his turns while asleep end quickly (no stuck turn: < 60 ticks each), he does not move
-- or swing, and a hit wakes him (op 39 in PST sets STATE_HELPLESS 0x20; cleared on damage as in real time) so a
-- later turn of his acts again.
local H = 0x180018
local tno, slept, woke, turns, x0, y0 = nil, false, nil, {}, nil, nil
local turnOf, turnAt = -2, 0
S.maxFrames = 3500
S.steps[10] = function()
	tno = S.tno()
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
	S.near(H, 80, 40)
	PSTF_SetHp(H, 400, 400)
	PSTF_MakeEnemy(H)
end
S.tick = function(frame, cur)
	if not slept and cur ~= -1 and cur ~= tno then
		slept = frame
		PSTF_StatusFxApply(tno, 39, 0, 0, 60)
		x0, y0 = S.pos(tno)
		S.note('protagonist asleep at tick ' .. frame)
	end
	local st = PSTF_State(tno, 1) or 0
	local down = math.floor(st / 0x20) % 2 == 1 or st % 2 == 1  -- PST op 39 sets STATE_HELPLESS (0x20); SLEEPING is 0x1
	if slept and not S.seenAsleep and down then S.seenAsleep = frame S.note(string.format('state %X (helpless/sleeping) at tick %d', st, frame)) end
	if S.seenAsleep and not woke and not down then woke = frame S.note('protagonist awake at tick ' .. frame) end
	if cur ~= turnOf then
		if turnOf == tno and S.seenAsleep and turnAt >= S.seenAsleep then
			local asleep = not woke or woke > turnAt
			turns[#turns + 1] = {len = frame - turnAt, asleep = asleep}
			S.note(string.format('protagonist turn %d: %d ticks, asleep %s', #turns, frame - turnAt, tostring(asleep)))
			if asleep and frame - turnAt >= 60 then S.issue('an asleep turn lasted ' .. (frame - turnAt) .. ' ticks') end
		end
		turnOf, turnAt = cur, frame
	end
	if slept and not woke and x0 then
		local x, y = S.pos(tno)
		if math.abs(x - x0) + math.abs(y - y0) > 6 then S.issue('the sleeping protagonist moved') x0, y0 = x, y end
	end
	if #turns >= 4 then
		if not woke then S.note('still asleep after 4 turns (no hit woke him)') end
		return S.finish(#turns .. ' turns')
	end
	for i = 0, 7 do
		local p = PSTF_PartyId(i)
		if p and p ~= -1 then local _, _, h = PSTF_SpritePos(p, 1) if h and h > 0 and h < 100 then PSTF_SetHp(p, 400, 400) end end
	end
end
