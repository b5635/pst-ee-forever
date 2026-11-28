-- scenario: save=000000126 env=PSTF_TBC_AUTOPARTY=1 timeout=600
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S109 (coverage plan G11/G22): load a save while a fight runs. A Hive thug fights the party; in round 2 the same
-- save is loaded (loadScreen:LoadGame, as the load screen's double-click). Checks: after the load no fight runs and
-- nobody is held (PSTF_TbcState idle; the protagonist walks when ordered), and a new fight starts normally (the thug
-- made hostile again joins and gets turns).
local H = 0x180018
local st = {phase = 'pre', t = 0}
S.maxFrames = 6000
local SAVE = '000000126-The Hive - Day 11, Hour 9'
S.steps[10] = function()
	S.near(H, 80, 40)
	PSTF_SetHp(H, 800, 800)
	PSTF_MakeEnemy(H)
	st.phase = 'fight?'
end
S.tick = function(frame, cur)
	if st.phase == 'fight?' and cur ~= -1 then
		st.phase = 'wait'
		S.afterRounds(1, function()
			S.note('loading ' .. SAVE .. ' mid-fight (turn of ' .. S.hx(PSTF_TbcCurrent()) .. ')')
			S.heldOffUntil = S.frame + 120  -- the load puts everyone back where the save has them
			local ok, err = pcall(loadScreen.LoadGame, loadScreen, SAVE)
			S.note('LoadGame: ' .. tostring(ok) .. ' ' .. tostring(err))
			st.phase, st.t = 'loading', S.frame
		end)
	elseif st.phase == 'loading' then
		if frame - st.t > 90 and PSTF_EngineMode and worldScreen and e:GetActiveEngine() == worldScreen then
			local s = PSTF_TbcState()
			S.note('after the load: ' .. s .. ', combatants ' .. S.fighters())
			if s:sub(1, 7) == 'running' then S.issue('a fight still runs after the load: ' .. s) end
			local x, y = S.pos(S.tno())
			st.x = x
			PSTF_EvalAs(S.tno(), string.format('MoveToPoint([%d.%d])', x + 120, y), 1)
			st.phase, st.t = 'walk', frame
		elseif frame - st.t > 1500 then return S.fail('the world never came back after the load') end
	elseif st.phase == 'walk' and frame - st.t == 90 then
		local x = S.pos(S.tno())
		S.note(string.format('the protagonist walked %d px after the load', math.abs(x - st.x)))
		if math.abs(x - st.x) < 40 then S.issue('the protagonist is held after the load') end
		S.near(H, 80, 40)
		PSTF_SetHp(H, 800, 800)
		PSTF_MakeEnemy(H)
		st.phase, st.t = 'refight', frame
	elseif st.phase == 'refight' then
		if cur ~= -1 then
			S.note(string.format('a new fight %d ticks later: %s', frame - st.t, PSTF_TbcState()))
			st.phase, st.t = 'turns', frame
			st.seen = {}
		elseif frame - st.t > 600 then return S.fail('no fight after the load') end
	elseif st.phase == 'turns' then
		st.seen[cur] = true
		local n = 0 for _ in pairs(st.seen) do n = n + 1 end
		if n >= 3 then return S.finish('fight after the load runs (' .. n .. ' combatants had turns)') end
		if frame - st.t > 1500 then S.issue('the new fight is stuck') return S.finish('stuck') end
	end
end
