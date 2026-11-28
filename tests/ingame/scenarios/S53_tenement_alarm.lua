-- scenario: save=000700083 env=PSTF_TBC_AUTOPARTY=1 timeout=700
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S53 (coverage plan G2): a fight with the Starved Dog thugs (AR0403), then AR0403Tenement_Alarm=1 mid-fight. The
-- area script AR0403#6 sets it to 2 and creates SDThug1/2/4/6 far off; they must appear once (4 new creatures), walk
-- in or join where they stand as the join radius says, never swing before their first turn (held invariant), and the
-- alarm must reach 2. Also S114: PSTF_RoundTicks for this fight.
local T1 = 0x30003
local st = {phase = 'start', t = 0}
local before, spawned, joined = nil, {}, {}
local turnOf, turnAt, longest, longWho = -2, 0, 0, -1
S.roundCap = 60
S.steps[20] = function()
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
	S.near(T1, 120, -40)
	st.phase, st.t = 'fight?', S.frame
end
S.tick = function(frame, cur)
	if cur ~= turnOf then
		if turnOf ~= -1 and turnOf ~= -2 and frame - turnAt > longest then longest, longWho = frame - turnAt, turnOf end
		turnOf, turnAt = cur, frame
	end
	if st.phase == 'fight?' then
		if cur ~= -1 then
			S.note(string.format('fight started at tick %d with %d combatants', frame, S.fighters()))
			st.phase = 'wait'
			S.afterRounds(1, function()
				before = S.ids()
				if not S.areaVar('Tenement_Alarm', 0) then S.note('alarm already set before the test') end
				PSTF_EvalAs(S.runner(), 'SetGlobal("Tenement_Alarm","AR0403",1)')
				S.note(string.format('alarm = 1 at tick %d (turn of %s, runner %s)', S.frame, S.hx(PSTF_TbcCurrent()), S.hx(S.runner())))
				st.phase, st.t = 'alarm', S.frame
			end)
		elseif frame - st.t > 600 then return S.fail('no fight with the thugs') end
	elseif st.phase == 'alarm' then
		if S.areaVar('Tenement_Alarm', 2) and not st.two then
			st.two = frame
			S.note('alarm = 2 after ' .. (frame - st.t) .. ' ticks')
		end
		for id in pairs(S.ids()) do
			if before and not before[id] and not spawned[id] then
				spawned[id] = frame
				local x, y = S.pos(id)
				S.note(string.format('new creature %s at %d,%d (tick %d) side %s', S.hx(id), x or -1, y or -1, frame, tostring(PSTF_Side(id))))
			end
		end
		for id, at in pairs(spawned) do
			if not joined[id] and S.inFight(id) then
				joined[id] = frame
				S.note(string.format('%s joined the fight %d ticks after it appeared', S.hx(id), frame - at))
			end
		end
		local n = 0 for _ in pairs(spawned) do n = n + 1 end
		if n > 4 then S.issue(n .. ' creatures appeared after the alarm (expected 4)') end
		if frame - st.t > 1800 then
			if not st.two then S.issue('alarm never reached 2') end
			if n < 4 then S.issue(n .. ' creatures appeared after the alarm (expected 4)') end
			local nj = 0 for _ in pairs(joined) do nj = nj + 1 end
			local last, rounds, mean = PSTF_RoundTicks()
			S.note(string.format('S114: %d combatants now, %d rounds measured, mean %.1f world ticks per round (last %d)', S.fighters(), rounds, mean, last))
			for id in pairs(spawned) do
				local _, _, _, ea = PSTF_Side(id)
				S.note(string.format('spawn %s EA %s (real time: hostile via Help, stands where it spawned)', S.hx(id), tostring(ea)))
			end
			S.note(string.format('longest turn %d ticks (%s)', longest, S.hx(longWho)))
			if longest >= 180 then S.issue(string.format('a turn of %s lasted %d ticks (the 188-tick cap: stranded)', S.hx(longWho), longest)) end
			local w, r = PSTF_Clocks()
			S.note(string.format('clocks: world %d, real %d', w, r))
			return S.finish(string.format('%d spawned, %d joined, alarm 2: %s', n, nj, tostring(st.two ~= nil)))
		end
	end
	for i = 0, 7 do
		local p = PSTF_PartyId(i)
		if p and p ~= -1 then local _, _, h = PSTF_SpritePos(p, 1) if h and h > 0 and h < 100 then PSTF_SetHp(p, 400, 400) end end
	end
end
