-- scenario: save=000000126 env=PSTF_TBC_NOFIGHT=1 timeout=500
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S142b: the real-time run of S142 (the same file below, S.id S142b).
-- S142 (coverage plan G17): a hostile next to an invisible party. Every party member gets op 20 (invisibility, 120 s);
-- a Hive thug is made hostile 80 px from the protagonist. Turn-based (S142, party AI off: each party turn is ended at
-- once so nobody breaks invisibility) vs real time (S142b, env NOFIGHT). Counts the party HP lost to the thug in 1500
-- ticks and how far it walks. Likely ISSUE: our nudge orders Attack(PlayerN), which needs no sight, so the thug walks
-- up and hits a party it cannot see, where its real-time script stands. FIXED: [tbc] nudge_sees (swings and 12 HP
-- lost before, none in real time); nudge_sees=0 makes it swing again (the toggle check: an ISSUE).
local realtime = S.id == 'S142b'
local H = 0x180018
local hp0, lost, x0, y0, far = nil, 0, nil, nil, 0
local swings, turnSwung = 0, 0
S.maxFrames = 1700
S.steps[10] = function()
	for i = 0, 7 do
		local p = PSTF_PartyId(i)
		if p and p ~= -1 then PSTF_SetHp(p, 400, 400) PSTF_StatusFxApply(p, 20, 0, 0, 120) end
	end
end
S.steps[20] = function()
	S.near(H, 80, 40)
	PSTF_SetHp(H, 300, 300)
	PSTF_MakeEnemy(H)
end
S.tick = function(frame, cur)
	local sum = 0
	for i = 0, 7 do
		local p = PSTF_PartyId(i)
		if p and p ~= -1 then local _, _, h = PSTF_SpritePos(p, 1) sum = sum + (h or 0) end
	end
	if frame == 40 then hp0 = sum x0, y0 = S.pos(H) end
	if hp0 and sum < hp0 then lost = lost + (hp0 - sum) hp0 = sum end
	if x0 then local x, y = S.pos(H) local d = math.sqrt((x - x0) ^ 2 + (y - y0) ^ 2) if d > far then far = d end end
	if cur == H then local _, sw = PSTF_TbcAttacks() if sw and sw > turnSwung then turnSwung = sw end end
	if not realtime and cur ~= -1 and S.lastTurn ~= cur then
		if S.lastTurn == H then swings = swings + turnSwung turnSwung = 0 end
		S.lastTurn = cur
		for i = 0, 7 do if PSTF_PartyId(i) == cur then PSTF_EndTurn() end end
	end
	if frame == 1600 then
		S.note(string.format('%s: the thug swung %d times, the party lost %d HP, it walked up to %.0f px; invisible: %s',
			realtime and 'real time' or 'turn-based', swings, lost, far, tostring(PSTF_HasEffect(S.tno(), 20))))
		if not realtime and (swings > 0 or lost > 0) then S.issue(string.format('the thug attacked the invisible party: %d swings, %d HP (real time: none)', swings, lost)) end
		S.finish('measured')
	end
end
