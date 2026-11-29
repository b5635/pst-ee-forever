-- scenario: save=000000126 env=PSTF_TBC_AUTOPARTY=1 timeout=1500
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S177 (coverage plan G22): saving and loading around fights.
--   A: a Hive thug (6 HP) fights the party; the moment the fight is over the game is quick-saved (worldScreen's own
--      quick save; 000000001-Quick-Save) and that save loaded: no fight, nobody held, a new fight runs.
--   B: ten times: the thug turns hostile, a fight runs, one round in the Hive save is loaded (loadScreen:LoadGame).
--      After each load: no fight runs (PSTF_TbcState idle) and the protagonist walks when ordered.
--   Memory (PSTF_Mem) after load 2 and after load 10: private bytes within +40 MB, handles within +60 (as S176).
local H = 0x180018
local HIVE, QUICK = '000000126-The Hive - Day 11, Hour 9', '000000001-Quick-Save'
S.maxFrames = 40000
local st = {phase = 'A fight', t = 0}
local loads, mem2 = 0, nil
local function stage()
	S.near(H, 80, 40)
	PSTF_SetHp(H, st.phase == 'A fight' and 6 or 800, st.phase == 'A fight' and 6 or 800)
	PSTF_MakeEnemy(H)
end
local function load(name, why)
	S.heldOffUntil = S.frame + 150  -- the load puts everyone back where the save has them
	local ok, err = pcall(loadScreen.LoadGame, loadScreen, name)
	S.note(string.format('loading %s (%s): %s %s', name, why, tostring(ok), tostring(err)))
	loads = loads + 1
end
local function worldBack() return worldScreen and e:GetActiveEngine() == worldScreen end
S.steps[10] = stage
S.tick = function(frame, cur)
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then local _, _, h = PSTF_SpritePos(p, 1) if h and h > 0 and h < 100 then PSTF_SetHp(p, 400, 400) end end end
	if st.phase == 'A fight' then
		if cur ~= -1 then st.fought = true end
		if st.fought and cur == -1 and PSTF_TbcState():sub(1, 4) == 'idle' then
			if PSTF_CanSave() == 1 then
				worldScreen:OnQuickSaveButtonClick(false)
				S.note('fight over: quick save at tick ' .. frame)
				st.phase, st.t = 'A saved', frame
			elseif frame - (st.t0 or frame) > 300 then return S.fail('cannot save after the fight')
			else st.t0 = st.t0 or frame end
		end
	elseif st.phase == 'A saved' and frame - st.t == 60 then
		load(QUICK, 'quick save taken right after the fight')
		st.phase, st.t, st.next = 'check', frame, 'B fight'
	elseif st.phase == 'check' then
		if frame - st.t > 90 and worldBack() then
			local s = PSTF_TbcState()
			if s:sub(1, 7) == 'running' then S.issue('a fight still runs after load ' .. loads .. ': ' .. s) end
			local x, y = S.pos(S.tno())
			st.x = x
			PSTF_EvalAs(S.tno(), string.format('MoveToPoint([%d.%d])', x + 120, y), 1)
			st.phase, st.t = 'walk', frame
		elseif frame - st.t > 1500 then return S.fail('the world never came back after load ' .. loads) end
	elseif st.phase == 'walk' and frame - st.t == 90 then
		local x = S.pos(S.tno())
		local walked = math.abs(x - st.x)
		if walked < 40 then S.issue(string.format('the protagonist is held after load %d (walked %d px)', loads, walked)) end
		if loads == 2 then mem2 = {PSTF_Mem()} end
		S.note(string.format('after load %d: %s, walked %d px, %.1f MB private, %d handles', loads, PSTF_TbcState(), walked, PSTF_Mem(), select(3, PSTF_Mem())))
		if loads >= 11 then
			local m = {PSTF_Mem()}
			S.note(string.format('load 2 -> load %d: %+.1f MB private, %+d handles, %+d GDI', loads, m[1] - mem2[1], m[3] - mem2[3], m[4] - mem2[4]))
			if m[1] - mem2[1] > 40 then S.issue(string.format('private bytes grew %.1f MB over %d loads', m[1] - mem2[1], loads - 2)) end
			if m[3] - mem2[3] > 60 then S.issue(string.format('handles grew %d over %d loads', m[3] - mem2[3], loads - 2)) end
			return S.finish(loads .. ' loads')
		end
		st.phase = st.next
		stage()
		st.t = frame
	elseif st.phase == 'B fight' then
		if cur ~= -1 and not st.inB then
			st.inB = true
			S.afterRounds(1, function()
				st.inB = false
				load(HIVE, 'mid-fight, turn of ' .. S.hx(PSTF_TbcCurrent()))
				st.phase, st.t, st.next = 'check', S.frame, 'B fight'
			end)
		elseif cur == -1 and not st.inB and frame - st.t > 900 then return S.fail('no fight in B after load ' .. loads) end
	end
end
