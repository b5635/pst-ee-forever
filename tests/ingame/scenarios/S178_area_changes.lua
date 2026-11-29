-- scenario: save=000000126 env=PSTF_DLG_TEST=1 timeout=2400
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S178 (coverage plan G22): area changes in the middle of fights, there and back. Each cycle: a hostile thug (spawned
-- THUGB1A next to the party, 300 HP) starts a fight; the other party turns end at once; in his first turn the Nameless
-- One clicks the travel region nearest him (its own OnActionButton, as a hand would: S106) and the party travels.
-- After each area change: the old fight is over (a new fight number; on a return the thug left there is still hostile
-- and starts one, as in real time: it is killed), nobody is held once it ends (he walks 120 px when ordered), and the
-- next fight in the new area starts and runs (3 creatures had turns). Six area changes; memory and
-- handles (PSTF_Mem) after the 2nd and the last within +40 MB / +60.
S.maxFrames = 60000
S.turnCap = 1500
local want = 6
local st = {phase = 'spawn', t = 0}
local changes, area0, mem2, foe = 0, nil, nil, -1
local function travelRegion()
	local x, y = S.pos(S.tno())
	local best, bd = nil, nil
	for _, r in ipairs(S.regions()) do
		if r.kind == 'travel' then
			local d = (r.x - x) ^ 2 + (r.y - y) ^ 2
			if not bd or d < bd then best, bd = r, d end
		end
	end
	return best
end
local function spawnFoe()
	local x, y = S.pos(S.tno())
	S.spawnAt('THUGB1A', x + 90, y + 20, 255, nil, function(id) foe = id PSTF_SetHp(id, 300, 300) end)
end
S.tick = function(frame, cur)
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then local _, _, h = PSTF_SpritePos(p, 1) if h and h > 0 and h < 100 then PSTF_SetHp(p, 400, 400) end end end
	local a = PSTF_AreaRes()
	area0 = area0 or a
	if st.phase == 'spawn' and frame > 20 then
		-- next to the exit first: a party turn starts with no queued orders, so a long walk would need many clicks
		local r = travelRegion()
		if not r then return S.fail('no travel region in ' .. a) end
		PSTF_EvalAs(S.tno(), string.format('JumpToPoint([%d.%d])', r.x - 150, r.y + 60), 1)
		st.phase, st.t = 'jumped', frame
	elseif st.phase == 'jumped' and frame - st.t == 10 then
		spawnFoe()
		st.phase, st.t, st.seen = 'fight?', frame, {}
	elseif st.phase == 'fight?' then
		if cur ~= -1 then
			st.seen[cur] = true
			local n = 0 for _ in pairs(st.seen) do n = n + 1 end
			if n >= 3 and not st.ran then st.ran = true S.note(string.format('fight in %s runs (%d creatures had turns)', a, n)) end
			if cur ~= st.lastCur then st.lastCur, st.turnAt = cur, frame end
			-- each of his turns (a party turn starts with nothing queued): click the exit, end the turn 300 ticks on
			if cur == S.tno() and st.ran and st.clickedAt ~= st.turnAt then
				local r = travelRegion()
				if not r then return S.fail('no travel region in ' .. a) end
				st.clicked, st.from, st.clickedAt = r.name, a, st.turnAt
				st.fightNo = tonumber(PSTF_TbcState():match('fight=(%d+)') or '')
				st.tt = st.tt or frame
				S.note(string.format('his turn: clicks travel region %s in %s (%s)', r.name, a, PSTF_TbcState():match('fight=%d+') or '?'))
				S.heldOffUntil = frame + 99999  -- everyone moves on the area change
				S.clickObject(r)
			elseif S.isParty(cur) and (cur ~= S.tno() or not st.ran) then PSTF_EndTurn()
			elseif cur == S.tno() and st.clicked and frame - st.turnAt > 300 then PSTF_EndTurn() end
		elseif frame - st.t > 900 and not st.clicked then return S.fail('no fight in ' .. a .. ' after the spawn') end
		if st.clicked and a ~= st.from and a ~= '' then
			changes = changes + 1
			S.note(string.format('area change %d: %s -> %s at tick %d (%d ticks after the click)', changes, st.from, a, frame, frame - st.tt))
			st.phase, st.t = 'arrived', frame
		elseif st.clicked and frame - st.tt > 2000 then
			S.issue('no area change 2000 ticks after clicking ' .. st.clicked .. ' in ' .. st.from)
			return S.finish('travel failed')
		end
	elseif st.phase == 'arrived' then
		-- the old fight must be over at once; a new one may start here: the thug spawned on the last visit is still
		-- hostile when the party comes back (as in real time). It is killed, and the walk check waits for idle.
		if cur ~= -1 and S.isParty(cur) then PSTF_EndTurn() end
		if not st.oldChecked then
			st.oldChecked = true
			local was = st.fightNo
			local now = tonumber(PSTF_TbcState():match('fight=(%d+)') or '')
			if now and was and now == was then S.issue(string.format('area change %d: the fight from %s still runs', changes, st.from)) end
			if cur ~= -1 then S.note(string.format('area change %d: a new fight on arrival (%s): a foe left here before', changes, PSTF_TbcState():match('fight=%d+') or '?')) end
		end
		if cur ~= -1 and frame % 30 == 0 then
			for i = 1, 30 do local id = PSTF_FightId(i) if id == -1 then break end if not S.isParty(id) then PSTF_StatusFxApply(id, 12, 2000, 0, 0) end end
		end
		if cur == -1 and frame - st.t >= 60 then st.phase, st.t = 'walk0', frame end
		if frame - st.t > 1500 then S.issue('area change ' .. changes .. ': the arrival fight never ended') return S.finish('stuck') end
	elseif st.phase == 'walk0' then
		local x, y = S.pos(S.tno())
		st.x = x
		PSTF_EvalAs(S.tno(), string.format('MoveToPoint([%d.%d])', x + 120, y), 1)
		st.phase, st.t = 'walk', frame
	elseif st.phase == 'walk' and frame - st.t == 90 then
		local walked = math.abs(S.pos(S.tno()) - st.x)
		S.heldOffUntil = nil
		if walked < 40 then S.issue(string.format('area change %d: the protagonist is held (walked %d px)', changes, walked)) end
		S.note(string.format('after area change %d in %s: %s, walked %d px, %.1f MB private, %d handles', changes, a, PSTF_TbcState(), walked, PSTF_Mem(), select(3, PSTF_Mem())))
		if changes == 2 then mem2 = {PSTF_Mem()} end
		if changes >= want then
			local m = {PSTF_Mem()}
			S.note(string.format('area change 2 -> %d: %+.1f MB private, %+d handles', changes, m[1] - mem2[1], m[3] - mem2[3]))
			if m[1] - mem2[1] > 40 then S.issue(string.format('private bytes grew %.1f MB', m[1] - mem2[1])) end
			if m[3] - mem2[3] > 60 then S.issue(string.format('handles grew %d', m[3] - mem2[3])) end
			return S.finish(changes .. ' area changes')
		end
		st = {phase = 'spawn', t = frame}
	end
end
