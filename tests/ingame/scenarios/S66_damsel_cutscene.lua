-- scenario: save=000000126 env=PSTF_TBC_AUTOPARTY=1 timeout=700
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S66 (coverage plan G5): a cutscene started by the area script while a fight runs. AR0400: Global(Damsel_Ambush,1)
-- -> SetGlobal 2, StartCutSceneMode, StartCutScene("0400cut2") (the Damsel and Player1 walk, Damthug1-3 are created,
-- then 0400ct2b: the Damsel turns Enemy and runs off). A Hive thug fights the party; after a round Damsel_Ambush = 1.
-- Checks: the fight hands back at once ([tbc] cutscene_handback), no fight in cutscene mode, the cutscene's walks are
-- not held (Player1 moves), the Damthugs appear, and once cutscene mode ends a fight runs again with an ambusher in it.
local H = 0x180018
local st = {phase = 'pre', t = 0}
local before, thugs = nil, {}
S.maxFrames = 5000
S.steps[15] = function()
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
	S.note('Damsel exists: ' .. tostring(S.find('Damsel') ~= -1) .. ', Damsel_Ambush = ' .. tostring(S.globalValue('Damsel_Ambush', 'GLOBAL')))
	S.near(H, 90, 40)
	PSTF_SetHp(H, 300, 300)
	PSTF_MakeEnemy(H)
	st.phase = 'fight?'
end
S.tick = function(frame, cur)
	if before then
		for id in pairs(S.ids()) do
			if not before[id] and not thugs[id] then thugs[id] = frame S.note(string.format('new creature %s at tick %d (cutscene %d)', S.hx(id), frame, PSTF_Cutscene())) end
		end
	end
	if st.phase == 'fight?' and cur ~= -1 then
		st.phase = 'wait'
		S.afterRounds(1, function()
			before = S.ids()
			PSTF_EvalAs(S.runner(), 'SetGlobal("Damsel_Ambush","GLOBAL",1)')
			S.note('Damsel_Ambush = 1 at tick ' .. S.frame)
			st.phase, st.t = 'cut?', S.frame
		end)
	elseif st.phase == 'cut?' then
		if PSTF_Cutscene() == 1 then
			S.note(string.format('cutscene mode on %d ticks later, fight running: %s', frame - st.t, tostring(cur ~= -1)))
			st.x, st.y = S.pos(S.tno())
			st.phase, st.t = 'cut', frame
		elseif frame - st.t > 600 then return S.fail('no cutscene after Damsel_Ambush = 1') end
	elseif st.phase == 'cut' then
		if cur ~= -1 and frame - st.t > 3 then S.issue('a fight runs in cutscene mode (turn of ' .. S.hx(cur) .. ')') end
		local x, y = S.pos(S.tno())
		if not st.moved and math.abs(x - st.x) + math.abs(y - st.y) > 30 then st.moved = true S.note('Player1 walks in the cutscene (not held)') end
		if PSTF_Cutscene() == 0 then
			S.note(string.format('cutscene mode off after %d ticks', frame - st.t))
			st.phase, st.t = 'after', frame
		elseif frame - st.t > 2500 then return S.fail('cutscene mode never ended') end
	elseif st.phase == 'after' then
		local amb = false
		for id in pairs(thugs) do if S.inFight(id) then amb = true end end
		if cur ~= -1 and amb then
			S.note(string.format('a new fight with an ambusher %d ticks after the cutscene (%d combatants)', frame - st.t, S.fighters()))
			if not st.moved then S.issue('Player1 never moved in the cutscene') end
			local n = 0 for _ in pairs(thugs) do n = n + 1 end
			S.note(n .. ' new creatures in all')
			return S.finish('cutscene handed back, ambush fought')
		elseif frame - st.t > 900 then
			local n = 0 for _ in pairs(thugs) do n = n + 1 end
			return S.fail(string.format('no fight with the ambushers after the cutscene (%d new creatures, fight %s)', n, S.hx(cur)))
		end
	end
	for i = 0, 7 do
		local p = PSTF_PartyId(i)
		if p and p ~= -1 then local _, _, h = PSTF_SpritePos(p, 1) if h and h > 0 and h < 100 then PSTF_SetHp(p, 400, 400) end end
	end
end
