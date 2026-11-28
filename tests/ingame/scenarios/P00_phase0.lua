-- scenario: save=000000126 env=PSTF_TBC_AUTOPARTY=1 timeout=600
-- SPDX-License-Identifier: GPL-2.0-or-later
-- P00: self-test of the coverage plan's phase 0 tooling (docs/TBC_COVERAGE_PLAN.md), Hive save 126 (AR0400):
--   PSTF_Regions / S.regions (regions with an inside point, doors), PSTF_AreaRes, S.globalValue/S.globalTimer,
--   PSTF_RegionEnter (the protagonist walks into a region, out of a fight), a fight: S.afterRounds + S.spawnAt (a
--   thug spawned hostile joins: log "joins the fight (spawned at tick N)"), a held combatant's queue grows from outside
--   (log "held, queue grew"), a combatant jumps into a region (combat.log TRAP/REGION), PSTF_RoundTicks, cutscene mode
--   hands the fight back and a new fight starts after it, the spawned thug destroyed mid-fight (log "vanished").
--   tools\scenario.ps1 -Id P00
local H = 0x180018
local st = {phase = 'pre', t = 0}
local region, sp
local function into(r, id)
	local x, y = PSTF_SpritePos(id, 1)
	return x and math.abs(x - r.x) <= 24 and math.abs(y - r.y) <= 24
end
S.steps[10] = function()
	local area = PSTF_AreaRes()
	S.note('area ' .. tostring(area))
	if area ~= 'AR0400' then return S.fail('PSTF_AreaRes = ' .. tostring(area) .. ', expected AR0400') end
	local rs = S.regions()
	local kinds = {}
	for _, r in ipairs(rs) do kinds[r.kind] = (kinds[r.kind] or 0) + 1 end
	local txt = ''
	for k, n in pairs(kinds) do txt = txt .. k .. '=' .. n .. ' ' end
	S.note('regions: ' .. #rs .. ' (' .. txt .. ')')
	if (kinds.door or 0) < 1 then return S.fail('no doors listed') end
	-- the nearest non-travel trigger region with an inside point
	local tx, ty = PSTF_SpritePos(S.tno(), 1)
	local best
	for _, r in ipairs(rs) do
		if (r.kind == 'info' or r.kind == 'trap') and r.x >= 0 then
			-- trap regions lie on the floor; info points usually sit on a wall (a point a walker cannot reach)
			local d = (r.x - tx) ^ 2 + (r.y - ty) ^ 2 + (r.kind == 'trap' and 0 or 1e9)
			if not best or d < best.d then best = {r = r, d = d} end
		end
	end
	if not best then return S.fail('no info/trap region with an inside point') end
	region = best.r
	S.note(string.format('walk into %s region %s (script %s, trapped %d) at %d,%d, %.0f px away', region.kind, region.name,
		region.script, region.trapped, region.x, region.y, math.sqrt(best.d)))
	S.walkInto(S.tno(), region)
	st.phase, st.t = 'walk', S.frame
end
S.steps[5] = function()  -- before walkInto clears its queue
	PSTF_EvalAs(S.tno(), 'SetGlobalTimer("PSTF_P00","GLOBAL",10)')
	PSTF_EvalAs(S.tno(), 'SetGlobalTimer("PSTF_P01","GLOBAL",100)')
end
S.steps[25] = function()
	local v = S.globalValue('PSTF_P00', 'GLOBAL')
	local left = S.globalTimer('PSTF_P00', 'GLOBAL')
	S.note(string.format('global timer value %s (100 s timer: %s), now %d, left %s s', tostring(v),
		tostring(S.globalValue('PSTF_P01', 'GLOBAL')), PSTF_WorldTicks(), tostring(left)))
	if not left or left < 8 or left > 10.5 then S.issue('S.globalTimer: ' .. tostring(left) .. ' s left of a 10 s timer after ~1 s') end
end

S.tick = function(frame, cur)
	if st.phase == 'walk' then
		if into(region, S.tno()) then
			S.note('the protagonist stands in ' .. region.name .. ' after ' .. (frame - st.t) .. ' ticks')
			st.phase, st.t = 'fight', frame
			PSTF_MakeEnemy(H)
		elseif frame - st.t > 600 then
			local x, y = PSTF_SpritePos(S.tno(), 1)
			return S.fail(string.format('PSTF_RegionEnter: the protagonist never reached %s (%d,%d), stands at %d,%d', region.name, region.x, region.y, x, y))
		end
	elseif st.phase == 'fight' and cur ~= -1 then
		st.phase = 'spawn'
		S.afterRounds(1, function()
			local x, y = PSTF_SpritePos(S.tno(), 1)
			S.spawnAt('THUGB1A', x + 90, y + 20, 255, nil, function(id) sp = id st.phase, st.t = 'joined?', S.frame end)
		end)
	elseif st.phase == 'joined?' then
		if S.inFight(sp) and cur ~= sp then
			local before = PSTF_Queue(sp, 1)
			PSTF_EvalAs(sp, 'SmallWait(1)')
			S.note('queued SmallWait on held ' .. S.hx(sp) .. ': [' .. tostring(before) .. '] -> [' .. tostring(PSTF_Queue(sp, 1)) .. ']')
			st.phase = 'jump'
		elseif frame - st.t > 600 then return S.fail('the spawned thug never joined') end
	elseif st.phase == 'jump' and cur == H then
		PSTF_EvalAs(H, 'JumpToPoint([' .. region.x .. '.' .. region.y .. '])', 1)
		S.note('jumped ' .. S.hx(H) .. ' into ' .. region.name)
		st.phase, st.t = 'landed?', frame
	elseif st.phase == 'landed?' then
		if into(region, H) then
			S.note(S.hx(H) .. ' stands in ' .. region.name .. ' after ' .. (frame - st.t) .. ' ticks (turn of ' .. S.hx(cur) .. ')')
			st.phase, st.t = 'rounds', frame
		elseif frame - st.t > 900 then
			local x, y = PSTF_SpritePos(H, 1)
			return S.fail(string.format('%s never landed in %s (%d,%d): at %d,%d, queue [%s]', S.hx(H), region.name, region.x, region.y, x, y, tostring(PSTF_Queue(H, 1))))
		end
	elseif st.phase == 'rounds' then
		local last, n, mean = PSTF_RoundTicks()
		if n >= 2 then
			S.note(string.format('round ticks: last %d, %d rounds, mean %.1f', last, n, mean))
			PSTF_EvalAs(S.runner(), 'StartCutSceneMode()')
			st.phase, st.t = 'cut', frame
		elseif frame - st.t > 3000 then return S.fail('PSTF_RoundTicks never measured 2 rounds') end
	elseif st.phase == 'cut' then
		if PSTF_Cutscene() == 1 and cur == -1 then
			S.note('cutscene mode: the fight handed back after ' .. (frame - st.t) .. ' ticks')
			st.phase, st.t = 'cutwait', frame
		elseif frame - st.t > 60 then return S.fail('cutscene mode did not end the fight (cutscene ' .. PSTF_Cutscene() .. ', current ' .. S.hx(cur) .. ')') end
	elseif st.phase == 'cutwait' then
		if cur ~= -1 then return S.fail('a fight started in cutscene mode') end
		if frame - st.t > 45 then
			-- party queues do not run in cutscene mode: a non-party creature ends it
			PSTF_EvalAs(S.runner(), 'EndCutSceneMode()')
			st.phase, st.t = 'refight', frame
		end
	elseif st.phase == 'refight' then
		if cur ~= -1 then
			S.note('a new fight after EndCutSceneMode, ' .. (frame - st.t) .. ' ticks')
			PSTF_EvalAs(sp, 'DestroySelf()')
			st.phase, st.t = 'destroy', frame
		elseif frame - st.t > 400 then return S.fail('no fight after the cutscene (cutscene mode ' .. PSTF_Cutscene() .. ', H queue [' .. tostring(PSTF_Queue(H, 1)) .. '])') end
	elseif st.phase == 'destroy' then
		if not S.inFight(sp) then
			S.note('the destroyed thug left the fight after ' .. (frame - st.t) .. ' ticks')
			return S.finish('phase 0 tooling ran')
		elseif frame - st.t > 2000 then return S.fail('the destroyed thug stayed in the fight') end
	end
	local _, _, h = PSTF_SpritePos(H, 1)
	if h and h > 0 and h < 60 then PSTF_SetHp(H, 200, 200) end
	if sp then local _, _, hs = PSTF_SpritePos(sp, 1) if hs and hs > 0 and hs < 60 then PSTF_SetHp(sp, 200, 200) end end
end
