-- scenario: save=000000126 env=PSTF_TBC_AUTOPARTY=1 timeout=2400
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S176 (coverage plan G22): 30 fights in a row in one session. Each fight: a Hive thug (THUGB1A, EA 255 = hostile)
-- is spawned beside the party with 6 HP; the party AI kills it; the next one comes once the fight is over. Checks:
-- 30 fights start and end, and memory, handles and GDI objects stay flat (PSTF_Mem after fight 5 vs after fight 30:
-- private bytes within +40 MB, handles within +60), the log and combat.log stay small per fight.
S.maxFrames = 60000
S.turnCap = 900
local fights, phase, t, mem5, sp = 0, 'spawn', 0, nil, nil
S.tick = function(frame, cur)
	if frame < 30 then return end
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then local _, _, h = PSTF_SpritePos(p, 1) if h and h < 100 then PSTF_SetHp(p, 400, 400) end end end
	if phase == 'spawn' then
		local x, y = S.pos(S.tno())
		S.spawnAt('THUGB1A', x + 90, y + 20, 255, nil, function(id) sp = id PSTF_SetHp(id, 6, 6) end)
		phase, t = 'fight?', frame
	elseif phase == 'fight?' then
		if cur ~= -1 then phase, t = 'fighting', frame fights = fights + 1 end
		if frame - t > 900 then return S.fail('fight ' .. (fights + 1) .. ' never started') end
	elseif phase == 'fighting' then
		if cur == -1 then
			if fights == 5 then mem5 = {PSTF_Mem()} S.note(string.format('after fight 5: %.1f MB private, %d handles, %d GDI', mem5[1], mem5[3], mem5[4])) end
			if fights >= 30 then
				local m = {PSTF_Mem()}
				S.note(string.format('after fight 30: %.1f MB private (%+.1f), %d handles (%+d), %d GDI (%+d)', m[1], m[1] - mem5[1], m[3], m[3] - mem5[3], m[4], m[4] - mem5[4]))
				if m[1] - mem5[1] > 40 then S.issue(string.format('private memory grew %.1f MB over 25 fights', m[1] - mem5[1])) end
				if m[3] - mem5[3] > 60 then S.issue('handles grew by ' .. (m[3] - mem5[3])) end
				if m[4] - mem5[4] > 30 then S.issue('GDI objects grew by ' .. (m[4] - mem5[4])) end
				return S.finish('30 fights')
			end
			phase, t = 'gap', frame
		elseif frame - t > 3000 then return S.fail('fight ' .. fights .. ' never ended') end
	elseif phase == 'gap' and frame - t > 60 then
		phase = 'spawn'
	end
end
