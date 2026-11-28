-- scenario: save=000700130 env=PSTF_TBC_AUTOPARTY=1 timeout=700
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S61 (coverage plan G2/G3): the Clerk's Ward rail rushers (AR0600: area StartTimer(3, 30..60) + TimeOfDay, then
-- CreateCreature("CWRush*") and a Rail_Break global timer) during a long fight. The same 4000 ticks run with a fight
-- (S61) and without (S61b, real time): the number of rushers created and how far each walks must match closely
-- (the area's own timers count world time, never held; a rusher is a neutral passer-by, never pulled in or held).
S.maxFrames = 4200
local realtime = S.id == 'S61b'
local before, seen, foe, born = nil, {}, -1, {}
S.steps[15] = function()
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 2000, 2000) end end
	before = S.ids()
	if not realtime then S.spawn('Varg', 60, 50) end
end
S.steps[25] = function()
	if realtime then return end
	foe = S.newIn(before)
	PSTF_SetHp(foe, 3000, 3000)
	PSTF_MakeEnemy(foe)
	before[foe] = true
end
S.tick = function(frame, cur)
	if not before then return end
	if frame % 10 == 0 then
		for id in pairs(S.ids()) do
			if not before[id] and not seen[id] then
				local x, y = S.pos(id)
				seen[id] = {x = x, y = y, at = frame, far = 0}
				local _, _, _, ea, sn = PSTF_Side(id)
				S.note(string.format('new creature %s (%s) at %d,%d tick %d EA %s', S.hx(id), tostring(sn), x, y, frame, tostring(ea)))
			end
		end
		for id, r in pairs(seen) do
			local x, y = S.pos(id)
			if x and x >= 0 then
				local d = math.sqrt((x - r.x) ^ 2 + (y - r.y) ^ 2)
				if d > r.far then r.far = d end
			end
			if S.inFight(id) and not r.joined then r.joined = true S.note(S.hx(id) .. ' was pulled into the fight') end
		end
	end
	for i = 0, 7 do
		local p = PSTF_PartyId(i)
		if p and p ~= -1 then local _, _, h = PSTF_SpritePos(p, 1) if h and h > 0 and h < 500 then PSTF_SetHp(p, 2000, 2000) end end
	end
	if foe ~= -1 then local _, _, h = PSTF_SpritePos(foe, 1) if h and h > 0 and h < 500 then PSTF_SetHp(foe, 3000, 3000) end end
	if frame == S.maxFrames - 10 then
		local n, moved = 0, 0
		for id, r in pairs(seen) do
			n = n + 1
			if r.far > 60 then moved = moved + 1 end
			S.note(string.format('creature %s born tick %d walked up to %.0f px', S.hx(id), r.at, r.far))
		end
		local lt, rounds, mean = PSTF_RoundTicks()
		S.note(string.format('%s: %d new creatures, %d walked > 60 px; fight rounds %d (mean %.1f ticks)', realtime and 'real time' or 'turn-based', n, moved, rounds, mean))
		S.finish(string.format('%d new creatures', n))
	end
end
