-- SPDX-License-Identifier: GPL-2.0-or-later
-- Shared driver for the scenario tests (docs/SCENARIO_TEST_PLAN.md). tools\scenario.ps1 puts this file in front of
-- a scenario file; the scenario fills `S.steps` (frame -> function) and optional `S.tick(frame)` / `S.done()`.
-- Needs env PSTF_TEST_TICK=1 (pstfTestTick runs on world ticks). Every scenario ends with one log line:
--   scenario <ID>: ok | scenario <ID>: ISSUE <text> | TEST FAIL <text>
-- Invariants checked on every tick while a fight runs (each is an ISSUE, not a crash):
--   held      a combatant whose turn it is not moves more than 6 px (it should stand still; S.heldOffUntil = a
--             frame up to which it is not checked, for a load or an area change)
--   stuck     one turn lasts more than S.turnCap ticks (default 900 = 60 s)
--   endless   the fight passes S.roundCap rounds (default 40)
S = S or {}
S.id = S.id or 'S??'
S.steps = S.steps or {}
S.turnCap = S.turnCap or 900
S.roundCap = S.roundCap or 40
S.maxFrames = S.maxFrames or 15000
S.issues = {}
S.frame = 0
S.watch = {}      -- ids whose queue/timers are logged at each turn change
S.lastPos = {}
local finished = false

function S.hx(v) return (v and v >= 0) and string.format('%X', v) or tostring(v) end
function S.note(t) PSTF_Note('scenario ' .. S.id .. ': ' .. t) end
function S.issue(t)
	if S.issues[t] then return end
	S.issues[t] = true
	S.issues[#S.issues + 1] = t
	S.note('ISSUE ' .. t)
end
function S.finish(why)
	if finished then return end
	finished = true S.finished = true
	pstfTestTick = nil
	S.note('finished (' .. why .. ') after ' .. S.frame .. ' ticks, ' .. #S.issues .. ' issue(s)')
	if #S.issues > 0 then S.note('ISSUE summary: ' .. table.concat(S.issues, ' | ')) else S.note('ok') end
end
function S.fail(t)
	if finished then return end
	finished = true S.finished = true
	pstfTestTick = nil
	PSTF_Note('TEST FAIL: scenario ' .. S.id .. ': ' .. t)
end
-- The sounds of the maneuvers and weapon actions so far: res -> {asked, heard} (PSTF_ActSounds). S.heard(before, 'A', 'B', ..): an ISSUE
-- for each that was not asked for, or not heard, since `before` (an earlier S.sounds()).
function S.sounds()
	local t = {}
	for res, asked, heard in string.gmatch(PSTF_ActSounds(), '([%w_]+):(%d+):(%d+);') do t[res] = {tonumber(asked), tonumber(heard)} end
	return t
end
function S.heard(what, before, ...)
	local now = S.sounds()
	for _, res in ipairs({...}) do
		local a, b = now[res] or {0, 0}, before[res] or {0, 0}
		if a[1] == b[1] then S.issue(what .. ': its sound ' .. res .. ' was not asked for')
		elseif a[2] == b[2] then S.issue(what .. ': its sound ' .. res .. ' did not play') end
	end
end
-- start, as it is thrown (hit or miss), on the hit: as kActs in weapon_actions.h (tests/tools/test_weapon_actions.py compares them)
S.actSounds = {
	cleave = {'PFSNDTRP', 'PFSNDCLV', ''}, lacerate = {'PFSNDTRP', '', 'PFSNDMAI'}, mighty = {'PFSNDTRP', '', 'PFSNDMTY'},
	concussive = {'PFSNDTRP', '', 'PFSNDCNC'}, sunder = {'PFSNDTRP', '', 'PFSNDSUN'}, flare = {'PFSNDTRP', 'PFSNDFBL', ''},
	fireblast = {'PFSNDTRP', 'PFSNDFBL', ''}, chomp = {'PFSNDTRP', '', 'PFSNDMTY'}, rend = {'PFSNDTRP', '', 'PFSNDMAI'},
	precise = {'PFSNDTRP', '', 'PFSNDMTY'}, flurry = {'PFSNDTRP', '', 'PFSNDMTY'}, steady = {'PFSNDPUL', 'PFSNDSHT', 'PFSNDMTY'},
	piercing = {'PFSNDPUL', 'PFSNDSHT', 'PFSNDCLV'},
}
function S.actHeard(act, before, hit)
	for k, res in ipairs(S.actSounds[act]) do if res ~= '' and (k < 3 or hit) then S.heard(act, before, res) end end
	-- the whoosh of the wind-up must not cover the blow
	if hit and S.actSounds[act][1] == 'PFSNDTRP' and PSTF_SoundCopies('PFSNDTRP') > 0 then S.issue(act .. ': the wind-up still sounds over the hit') end
end
function S.tno() return PSTF_PartyId(0) end
function S.isParty(id) for i = 0, 7 do if PSTF_PartyId(i) == id then return true end end return false end
function S.pos(id) local x, y = PSTF_SpritePos(id, 1) return x, y end
-- Moves `id` next to the protagonist (dx, dy px from it).
function S.near(id, dx, dy)
	local x, y = PSTF_SpritePos(S.tno(), 1)
	PSTF_EvalAs(id, 'JumpToPoint([' .. math.floor(x + dx) .. '.' .. math.floor(y + dy) .. '])', 1)
end
-- Spawns CRE `res` dx, dy px from the protagonist (CreateCreature through the protagonist's queue: it exists a tick
-- later; find it with S.find(its script name) in a later step).
function S.spawn(res, dx, dy)
	local x, y = PSTF_SpritePos(S.tno(), 1)
	PSTF_EvalAs(S.tno(), 'CreateCreature("' .. res .. '",[' .. math.floor(x + dx) .. '.' .. math.floor(y + dy) .. '],0)')
end
-- Ids of the living creatures in the party's area now (set); S.newIn(before) = an id that is not in `before`.
function S.ids()
	local t = {}
	for sid in string.gmatch(PSTF_ActorRefs(), '(%-?%d+),%-?%d+;') do t[tonumber(sid)] = true end
	return t
end
function S.newIn(before)
	for id in pairs(S.ids()) do if not before[id] then return id end end
	return -1
end
-- A creature in the party's area by script name, else by its shown (TLK) name; nth (1-based) among equals.
function S.find(name, nth)
	nth = nth or 1
	local id = PSTF_FindActor(name, nth)
	if id ~= -1 then return id end
	local k = 0
	for sid, ref in string.gmatch(PSTF_ActorRefs(), '(%-?%d+),(%-?%d+);') do
		local r = tonumber(ref)
		if r and r >= 0 and Infinity_FetchString(r) == name then
			k = k + 1
			if k == nth then return tonumber(sid) end
		end
	end
	return -1
end
-- Global("NAME","GLOBAL"|area, v) as the engine reads it (scope: 'GLOBAL', 'LOCALS' (of `who`) or an area resref).
function S.global(name, scope, v, who)
	return PSTF_Trigger(who or S.tno(), 0x400F, v, '', (scope or 'GLOBAL') .. name, 1) == 1
end
function S.inFight(id)
	for i = 1, 30 do
		local f = PSTF_FightId(i)
		if f == -1 then return false end
		if f == id then return true end
	end
	return false
end
function S.fighters()
	local n = 0
	for i = 1, 30 do if PSTF_FightId(i) == -1 then break end n = n + 1 end
	return n
end
function S.hostile(id) PSTF_MakeEnemy(id) end

-- Phase 0 helpers of the coverage plan (docs/TBC_COVERAGE_PLAN.md). Asynchronous ones (spawnAt, afterRounds,
-- dialogPath) register here and are stepped by pstfTestTick before the scenario's own steps.
S.pending = {}
-- The party's area resref (area-scoped variables) and Global("NAME", <this area>, v).
function S.area() return PSTF_AreaRes() end
function S.areaVar(name, v) return S.global(name, PSTF_AreaRes(), v) end
-- A variable's value (binary search with GlobalGT 0x4034); nil when it is below lo (default -1: unset = 0 is found).
function S.globalValue(name, scope, who)
	local key = (scope or 'GLOBAL') .. name
	local function gt(v) return PSTF_Trigger(who or S.tno(), 0x4034, v, '', key, 1) == 1 end
	local a, b = -1, 0x3FFFFFFF  -- value > a, value <= b
	if not gt(a) then return nil end
	if gt(b) then return b end
	while b - a > 1 do
		local m = math.floor((a + b) / 2)
		if gt(m) then a = m else b = m end
	end
	return b
end
-- Seconds left on a global timer; nil = unset. PST's SetGlobalTimer stores the REAL-time tick it ends at (CInfGame
-- +0xCE14, 15 a second; PSTF_Clocks 2nd value); `world` = a SetGlobalTimerRandom timer (world time).
function S.globalTimer(name, scope, world)
	local v = S.globalValue(name, scope)
	if not v or v == 0 then return nil end
	local w, r = PSTF_Clocks()
	return (v - (world and w or r)) / 15
end
-- Trigger regions, doors and containers near the party: {id, kind, trapped, detected, name, script, x, y} by name.
function S.regions()
	local t = {}
	for id, kind, tr, de, name, scr, x, y in string.gmatch(PSTF_Regions(), '(%-?%d+):(%a+):(%-?%d+):(%-?%d+):([^:]*):([^:]*):(%-?%d+),(%-?%d+);') do
		t[#t + 1] = {id = tonumber(id), kind = kind, trapped = tonumber(tr), detected = tonumber(de), name = name,
			script = scr, x = tonumber(x), y = tonumber(y)}
	end
	return t
end
function S.region(name)
	for _, r in ipairs(S.regions()) do if r.name:lower() == name:lower() then return r end end
	return nil
end
-- `id` walks into the region (a ground click on a point inside it); returns that point.
function S.walkInto(id, region)
	local r = type(region) == 'table' and region or S.region(region)
	if not r then S.issue('walkInto: no region ' .. tostring(region)) return -1, -1 end
	return PSTF_RegionEnter(id, r.id)
end
-- `id` opens a container: walks to it and uses it (UseContainer after MoveToObject by the box's script name).
-- (verified with S82; the box's own trap script fires on the opener as in a real click)
function S.openBox(id, box)
	local r = type(box) == 'table' and box or S.region(box)
	if not r then S.issue('openBox: no container ' .. tostring(box)) return false end
	PSTF_EvalAs(id, 'MoveToObject("' .. r.name .. '")', 1)
	PSTF_EvalAs(id, 'UseContainer()')
	return true
end
-- A creature whose queue runs now, for actions a test queues on someone's behalf (CreateCreature, ...): out of a
-- fight the protagonist; in one a living creature in the area that is not a combatant (held combatants run nothing,
-- and a party turn's end clears the queue of the one whose turn it was).
function S.runner()
	if PSTF_TbcCurrent() == -1 then return S.tno() end
	for id in pairs(S.ids()) do
		local _, _, hp = PSTF_SpritePos(id, 1)
		if hp and hp > 0 and not S.inFight(id) then return id end
	end
	return S.tno()
end
-- Spawns CRE `cre` at x, y (area px) and, once it exists, sets its EA (ChangeEnemyAlly) and script
-- (ChangeAIScript level 0), then cb(id). An ISSUE if it never appears (60 ticks).
function S.spawnAt(cre, x, y, ea, script, cb)
	local before = S.ids()
	PSTF_EvalAs(S.runner(), 'CreateCreature("' .. cre .. '",[' .. math.floor(x) .. '.' .. math.floor(y) .. '],0)')
	S.pending[#S.pending + 1] = {kind = 'spawn', cre = cre, before = before, ea = ea, script = script, cb = cb, at = S.frame}
end
-- fn() once n rounds of the running fight have passed (counted from the round when this was called, or the fight's
-- first round when none runs yet).
function S.afterRounds(n, fn)
	S.pending[#S.pending + 1] = {kind = 'rounds', n = n, fn = fn}
end
-- Opens dialogue `dlg` with `speaker` talking to the protagonist and clicks the given replies (1-based positions
-- among the replies shown at each node), then done(). Dialogue stepping is off while it runs.
function S.dialogPath(o)
	PSTF_EvalAs(o.speaker, 'SetDialog("' .. o.dlg .. '")', 1)
	PSTF_EvalAs(o.speaker, 'StartDialogueNoSet(Player1)')
	S.keepDialog = true
	S.pending[#S.pending + 1] = {kind = 'dialog', o = o, k = 1, at = S.frame, open = false}
end
-- Sets the hour (DayNight; the area's day/night tint follows on the engine's own schedule).
function S.setHour(h) PSTF_EvalAs(S.tno(), 'DayNight(' .. math.floor(h) .. ')') end
-- Real input (coverage plan G19, PSTF_Input: SDL events the engine reads as a hand's). S.clickWorld centres the view
-- on the world point, then moves the mouse there and clicks (button 1 left, 3 right); the click runs the engine's own
-- click path (containers, doors, travel regions, the ground). S.key(k) = one key press (input_queue.h names).
-- S.inputIdle() = every queued event pushed.
function S.clickWorld(x, y, button, center)
	if center ~= false then PSTF_CenterAt(x, y) end
	S.note(string.format('click %d at world %d,%d', button or 1, x, y))
	return PSTF_Input(string.format('wait 80; world %d %d; wait 80; click %d', x, y, button or 1))
end
function S.clickUi(x, y, button) return PSTF_Input(string.format('move %d %d; wait 60; click %d', x, y, button or 1)) end
-- Click an object (a S.region() row or an id): at the point its own IsOver accepts (PSTF_ObjectPoint).
-- The mouse goes there too (cursor, hover), then the object's own click handler runs (PSTF_ClickObject: the
-- engine does not pick containers for an injected cursor, so OnActionButtonUp's pick step is skipped).
function S.clickObject(r)
	local id = type(r) == 'table' and r.id or r
	local x, y = PSTF_ObjectPoint(id)
	if x == -1 then S.issue('no point over object ' .. S.hx(id)) return end
	PSTF_CenterAt(x, y)
	PSTF_Input(string.format('wait 60; world %d %d', x, y))
	S.note(string.format('click object %s at %d,%d', S.hx(id), x, y))
	return PSTF_ClickObject(id, x, y)
end
function S.key(k, mod) S.note('key ' .. k) return PSTF_Input('key ' .. k .. (mod and (' ' .. mod) or '')) end
function S.inputIdle() return (PSTF_InputState()) == 0 end

-- Per-turn record of every combatant: call S.trackTurns(cur, frame) from S.tick each tick. On a turn change the
-- turn that ended goes to S.turns[id] = {{round, ticks, used (action), swings}, ...}; returns true on a change.
S.turns = {}
local tk = {cur = -2}
function S.trackTurns(cur, frame)
	if cur == tk.cur then
		if cur ~= -1 then
			local _, _, _, u = PSTF_TbcCurrent()
			if u == 1 or u == true then tk.used = true end
			local _, sw = PSTF_TbcAttacks()
			if sw and sw > (tk.sw or 0) then tk.sw = sw end
		end
		return false
	end
	if tk.cur ~= -1 and tk.cur ~= -2 then
		local t = S.turns[tk.cur] or {}
		S.turns[tk.cur] = t
		t[#t + 1] = {round = tk.round, ticks = frame - tk.t0, used = tk.used or false, swings = tk.sw or 0}
	end
	local _, r = PSTF_TbcCurrent()
	tk = {cur = cur, t0 = frame, round = r}
	return true
end
function S.lastTurn(id) local t = S.turns[id] return t and t[#t] end
function S.turnText(t) return t and string.format('round %s, %d ticks, action %s, %d swings', tostring(t.round), t.ticks, t.used and 'used' or 'unused', t.swings) or 'none' end
function S.dead(id) local _, _, h = PSTF_SpritePos(id, 1) return not h or h <= 0 or (math.floor((PSTF_State(id, 1) or 0) / 0x800) % 2 == 1) end
function S.slotOf(id) for i = 0, 7 do if PSTF_PartyId(i) == id then return i end end return -1 end

function S.stepPending()
	local keep = {}
	for _, p in ipairs(S.pending) do
		local done = false
		if p.kind == 'spawn' and S.frame - p.at >= 2 then
			local id = S.newIn(p.before)
			if id ~= -1 then
				if p.ea then PSTF_EvalAs(id, 'ChangeEnemyAlly(Myself,' .. p.ea .. ')') end
				if p.script then PSTF_EvalAs(id, 'ChangeAIScript("' .. p.script .. '",0)') end
				S.note(string.format('spawned %s as %s at tick %d', p.cre, S.hx(id), S.frame))
				if p.cb then p.cb(id) end
				done = true
			elseif S.frame - p.at > 60 then
				S.issue('spawnAt: ' .. p.cre .. ' never appeared')
				done = true
			end
		elseif p.kind == 'rounds' then
			local cur, round = PSTF_TbcCurrent()
			if cur ~= -1 and round and round > 0 then
				p.base = p.base or round
				if round >= p.base + p.n then p.fn() done = true end
			end
		elseif p.kind == 'dialog' then
			if PSTF_InDialog() == 1 then p.open = true end
			if p.open and (S.frame - p.at) % 10 == 0 then
				local replies = {}
				if dialogTable then for _, v in ipairs(dialogTable) do if v.marker ~= nil and not v.pstfRoll then replies[#replies + 1] = v.marker end end end
				if #replies > 0 and p.k <= #p.o.replies then
					local want = replies[p.o.replies[p.k]]
					local ok, err = pcall(worldScreen.OnDialogReplyClick, worldScreen, want)
					S.note('dialogPath ' .. p.o.dlg .. ': reply ' .. p.o.replies[p.k] .. ' (marker ' .. tostring(want) .. ')' .. (ok and '' or (' failed: ' .. tostring(err))))
					p.k = p.k + 1
				elseif #replies == 0 and PSTF_InDialog() == 1 then
					pcall(worldScreen.StepDialog, worldScreen)
				end
			end
			if p.open and PSTF_InDialog() == 0 then
				S.keepDialog = false
				S.note('dialogPath ' .. p.o.dlg .. ': closed after ' .. (p.k - 1) .. ' replies')
				if p.o.done then p.o.done() end
				done = true
			elseif not p.open and S.frame - p.at > 300 then
				S.keepDialog = false
				S.issue('dialogPath: ' .. p.o.dlg .. ' never opened')
				done = true
			end
		end
		if not done then keep[#keep + 1] = p end
	end
	S.pending = keep
end

local lastCur, turnStart, started, lastRound = -2, 0, false, 0
function pstfTestTick()
	if finished then return end
	S.frame = S.frame + 1
	-- Walkthrough saves can open inside a party banter dialogue (the world waits for it): step it closed first.
	-- (any time: a banter can start mid-fight; scenarios that test a dialogue set S.keepDialog)
	if S.frame % 3 == 1 and not S.keepDialog and not (S.keepDialogAfter and S.frame >= S.keepDialogAfter) and worldScreen and worldScreen.StepDialog and
			(S.frame <= 24 or (PSTF_InDialog and PSTF_InDialog() == 1)) then
		-- a node with replies does not step: pick its last reply (usually the way out), as tests/ingame/dlgroll.lua does
		local last
		if dialogTable then for _, v in ipairs(dialogTable) do if v.marker ~= nil and not v.pstfRoll then last = v.marker end end end
		if last and S.clickReplies and S.frame % 6 == 1 then  -- opt-in: a reply can be a plot choice
			local ok, err = pcall(worldScreen.OnDialogReplyClick, worldScreen, last)
			S.note('dialogue: clicked reply ' .. tostring(last) .. (ok and '' or (' failed: ' .. tostring(err))))
		else pcall(worldScreen.StepDialog, worldScreen) end
		if S.frame > 24 and not S.stepped then S.stepped = true S.note('stepping a dialogue closed at tick ' .. S.frame) end
	end
	if #S.pending > 0 then
		local ok, err = pcall(S.stepPending)
		if not ok then return S.fail('helpers: ' .. tostring(err)) end
	end
	local f = S.steps[S.frame]
	if f then
		local ok, err = pcall(f)
		if not ok then return S.fail('step ' .. S.frame .. ': ' .. tostring(err)) end
		if finished then return end
	end
	local cur, round = PSTF_TbcCurrent()
	if cur ~= -1 then started = true end
	if cur ~= lastCur then
		if lastCur ~= -2 then
			for id in pairs(S.watch) do
				local q = PSTF_Queue(id, 1)
				local t = PSTF_Timers(id, 1)
				S.note(string.format('turn %s -> %s (round %d): watched %s queue [%s] timers [%s]', S.hx(lastCur), S.hx(cur), round or 0, S.hx(id), q, t))
			end
		end
		lastCur, turnStart = cur, S.frame
		S.lastPos = {}
	end
	if cur ~= -1 then
		if S.frame - turnStart > S.turnCap then S.issue(string.format('stuck: turn of %s runs > %d ticks%s', S.hx(cur), S.turnCap,
			(PSTF_InDialog and PSTF_InDialog() == 1) and ' (a dialogue with replies is open: the world waits for a reply)' or '')) end
		if round and round > S.roundCap then S.issue('endless: fight passed round ' .. S.roundCap) end
		local acts = ',' .. (PSTF_Swarm and PSTF_Swarm() or tostring(cur)) .. ','  -- a swarm: several act at once
		for i = 1, 30 do
			local id = PSTF_FightId(i)
			if id == -1 then break end
			if string.find(acts, ',' .. tostring(id) .. ',', 1, true) then
				S.lastPos[id] = nil
			elseif id ~= cur then
				local x, y = PSTF_SpritePos(id, 1)
				local p = S.lastPos[id]
				if S.heldOffUntil and S.frame <= S.heldOffUntil then
					S.lastPos[id] = nil  -- a load / area change is under way (S109): positions jump, nothing walks
				elseif p and x and math.abs(x - p[1]) + math.abs(y - p[2]) > 6 then
					S.issue(string.format('held: %s moved outside its turn (%d,%d -> %d,%d)', S.hx(id), p[1], p[2], x, y))
				end
				if x and not p then S.lastPos[id] = {x, y} end
			end
		end
	end
	if S.tick then
		local ok, err = pcall(S.tick, S.frame, cur, started)
		if not ok then return S.fail('tick: ' .. tostring(err)) end
	end
	if finished then return end
	if S.frame >= S.maxFrames then
		if S.done then pcall(S.done, 'timeout') end
		return S.finish('timeout')
	end
end

-- Step-counter casters (section A): a creature whose script walks a counter (LOCALS Scd_int_0 1..N or a global),
-- one Spell per step. o = {name = script/shown name, cre = CRE to spawn when absent, script = BCS to give it,
-- var = 'cd_int_0', scope = 'LOCALS' | area | 'GLOBAL', start = 1, last = N (finish when reached), hp = 400,
-- setup = fn(id) extra forcing, maxFrames}. Checks: the counter climbs to `last`; at most one cast per own turn
-- (PSTF_Casts); every own turn noted with the counter value.
function S.stepCaster(o)
	o.var = o.var or 'cd_int_0'  -- BCS "LOCALScd_int_0" = scope LOCALS + name cd_int_0
	o.scope = o.scope or 'LOCALS'
	o.start = o.start or 1
	if o.near == nil then o.near = {200, 40} end
	S.maxFrames = o.maxFrames or 6000
	local id, top, turns, casts0 = -1, nil, 0, 0
	local function val()
		for v = (top or o.start), o.last + 2 do
			if S.global(o.var, o.scope, v, o.scope == 'LOCALS' and id or nil) then return v end
		end
		return top
	end
	S.steps[26] = function()
		id = o.cre and o.spawn and -1 or S.find(o.name)
		if id == -1 and o.cre then S.before = S.ids() S.spawn(o.cre, 200, 40) end
	end
	S.steps[29] = function()
		if id == -1 then id = S.find(o.name) end
		if id == -1 and S.before then id = S.newIn(S.before) end
		if id == -1 and o.cre then id = S.find(o.cre) end
		if id == -1 then return S.fail(o.name .. ' not found') end
		S.caster = id
		S.note(string.format('%s is %X', o.name, id))
		S.watch[id] = true
		-- one action per C:Eval (it runs only the first of several); the first clears its queue
		local acts = {}
		if o.script then acts[#acts + 1] = 'ChangeAIScript("' .. o.script .. '",0)' end
		if o.scope == 'LOCALS' then acts[#acts + 1] = 'SetGlobal("' .. o.var .. '","LOCALS",' .. o.start .. ')' end
		if o.near then
			local x, y = PSTF_SpritePos(S.tno(), 1)
			acts[#acts + 1] = 'JumpToPoint([' .. math.floor(x + o.near[1]) .. '.' .. math.floor(y + o.near[2]) .. '])'
		end
		for i, a in ipairs(acts) do PSTF_EvalAs(id, a, i == 1 and 1 or 0) end
		if o.go then  -- the party goes to it (a creature whose AI is idle off-screen does not jump)
			local x, y = S.pos(id)
			for i = 0, 7 do
				local p = PSTF_PartyId(i)
				if p and p ~= -1 then PSTF_EvalAs(p, 'JumpToPoint([' .. math.floor(x + o.go[1] + 30 * i) .. '.' .. math.floor(y + o.go[2]) .. '])', 1) end
			end
		end
		if o.scope ~= 'LOCALS' then PSTF_EvalAs(S.tno(), 'SetGlobal("' .. o.var .. '","' .. o.scope .. '",' .. o.start .. ')') end
	end
	S.steps[60] = function()
		local x, y = S.pos(id)
		local tx, ty = S.pos(S.tno())
		S.note(string.format('%X at %d,%d, protagonist at %d,%d, queue [%s]', id, x or -1, y or -1, tx, ty, PSTF_Queue(id, 1)))
		PSTF_SetHp(id, o.hp or 3000, o.hp or 3000)
		for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
		if not S.global(o.var, o.scope, o.start, o.scope == 'LOCALS' and id or nil) then return S.fail('could not set ' .. o.var) end
		top = o.start
		if o.setup then o.setup(id) end
		PSTF_MakeEnemy(id)
	end
	S.steps[90] = function()
		PSTF_Side(id)
		if not S.inFight(id) then S.note(string.format('%X is not in the fight yet', id)) PSTF_Actors(400) end
	end
	local lastCur2 = -2
	S.tick = function(frame, cur)
		if not top then return end
		local v = val()
		if v and v ~= top then
			S.note(string.format('%s = %d at tick %d (its turn %d)', o.var, v, frame, turns))
			top = v
		end
		if cur ~= lastCur2 then
			if lastCur2 == id then
				local c = PSTF_Casts(id)
				if c - casts0 > 1 then S.issue(string.format('%d casts in one turn (turn %d)', c - casts0, turns)) end
			end
			if cur == id then turns = turns + 1 casts0 = PSTF_Casts(id) end
			lastCur2 = cur
		end
		if top >= o.last then return S.finish(string.format('%s reached %d in %d of its turns', o.var, top, turns)) end
		if frame == S.maxFrames - 50 then S.issue(string.format('%s stuck at %d after %d of its turns (expected %d)', o.var, top, turns, o.last)) end
	end
end

-- Chain casters (section A: Spell; Wait; Spell; ... in one response, no counter). o = {name, cre, script, hp, near,
-- go, pre = {BCS actions on it first}, set = {{name, scope, v}, ...} (globals set through the protagonist),
-- casts = K (expected spells), turns = T (own turns to watch), done = {name, scope, v} (finish when it holds)}.
-- Checks: at most one cast per own turn; at least K casts in T own turns (or `done` holds).
function S.chainCaster(o)
	if o.near == nil and not o.go then o.near = {200, 40} end
	S.maxFrames = o.maxFrames or 9000
	local id, turns, casts0, total, started = -1, 0, 0, 0, false
	S.steps[26] = function()
		id = o.cre and o.spawn and -1 or S.find(o.name)
		if id == -1 and o.cre then S.before = S.ids() S.spawn(o.cre, o.near and o.near[1] or 200, o.near and o.near[2] or 40) end
	end
	S.steps[29] = function()
		if id == -1 then id = S.find(o.name) end
		if id == -1 and S.before then id = S.newIn(S.before) end
		if id == -1 and o.cre then id = S.find(o.cre) end
		if id == -1 then return S.fail(o.name .. ' not found') end
		S.caster = id
		S.note(string.format('%s is %X', o.name, id))
		S.watch[id] = true
		local acts = {}
		if o.script then acts[#acts + 1] = 'ChangeAIScript("' .. o.script .. '",0)' end
		for _, a in ipairs(o.pre or {}) do acts[#acts + 1] = a end
		if o.near and not o.cre then
			local x, y = PSTF_SpritePos(S.tno(), 1)
			acts[#acts + 1] = 'JumpToPoint([' .. math.floor(x + o.near[1]) .. '.' .. math.floor(y + o.near[2]) .. '])'
		end
		for i, a in ipairs(acts) do PSTF_EvalAs(id, a, i == 1 and 1 or 0) end
		for _, g in ipairs(o.set or {}) do PSTF_EvalAs(S.tno(), 'SetGlobal("' .. g[1] .. '","' .. g[2] .. '",' .. g[3] .. ')') end
		if o.go then
			local x, y = S.pos(id)
			for i = 0, 7 do
				local p = PSTF_PartyId(i)
				if p and p ~= -1 then PSTF_EvalAs(p, 'JumpToPoint([' .. math.floor(x + o.go[1] + 30 * i) .. '.' .. math.floor(y + o.go[2]) .. '])', 1) end
			end
		end
	end
	S.steps[60] = function()
		if o.hp ~= -1 then PSTF_SetHp(id, o.hp or 3000, o.hp or 3000) end
		if o.partyHp ~= false then
			for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
		end
		if o.setup then o.setup(id) end
		if o.hostile ~= false then PSTF_MakeEnemy(id) end
		started = true
	end
	S.steps[90] = function()  -- why it would not join: side, target, action, EA (log line)
		PSTF_Side(id)
		if not S.inFight(id) then S.note(string.format('%X is not in the fight yet', id)) PSTF_Actors(400) end
	end
	local last = -2
	S.tick = function(frame, cur)
		if not started then return end
		if o.done and S.global(o.done[1], o.done[2], o.done[3]) then
			return S.finish(string.format('%s = %d after %d of its turns, %d casts', o.done[1], o.done[3], turns, total))
		end
		if cur ~= last then
			if last == id then
				local c = PSTF_Casts(id) - casts0
				total = total + c
				S.note(string.format('its turn %d: %d cast(s), %d so far', turns, c, total))
				if c > 1 then S.issue(string.format('%d casts in one turn (turn %d)', c, turns)) end
			end
			if cur == id then turns = turns + 1 casts0 = PSTF_Casts(id) end
			last = cur
		end
		if o.trace and cur == id and frame % 25 == 0 then PSTF_Action(id) PSTF_Queue(id) end
		if turns > (o.turns or 8) and cur ~= id then
			if total < (o.casts or 1) then S.issue(string.format('%d casts in %d of its turns (expected %d)', total, turns - 1, o.casts)) end
			return S.finish(string.format('%d casts in %d of its turns', total, turns - 1))
		end
		if frame == S.maxFrames - 50 and not o.anyTurns then S.issue(string.format('only %d of its turns, %d casts', turns, total)) end
	end
end

-- Plot scenarios (section B): the party attacks a creature in a fight and its script's state must change as in real
-- time. o = {name, cre, spawn, script, hp, near, go, pre, set, hostile (default true: PSTF_MakeEnemy so the party AI
-- attacks it), expect = {{var, scope, v[, 'self']}, ...}, check = fn(id) -> done, text (extra condition),
-- turns = own turns before giving up, maxFrames}. Finishes ok when every expect holds (and check, if any).
function S.plot(o)
	o.casts, o.turns = 0, 1000
	if o.provoke then
		-- as the player would: the protagonist attacks it while it is still neutral (a hostile creature's See block
		-- outranks its AttackedBy response); its own script makes it an enemy
		o.hostile = false
		local setup = o.setup
		o.setup = function(i)
			local _, _, _, _, sn = PSTF_Side(i)
			if sn == nil or sn == '' or sn == 'None' then
				-- no script name to name it by (Curst citizens, spawned CREs; Attack(Nearest([NEUTRAL])) found no target
				-- either): play the usual AttackedBy response, Enemy() then Help()
				PSTF_MakeEnemy(i)
				PSTF_EvalAs(i, 'Help()')
				S.note('provoke: it has no script name: its AttackedBy response played (Enemy, Help)')
			else
				S.note('provoke: protagonist attacks ' .. tostring(sn))
				PSTF_EvalAs(S.tno(), 'Attack("' .. tostring(sn) .. '")', 1)
			end
			if setup then setup(i) end
		end
	end
	local want = o.expect or {}
	local id
	local setup0 = o.setup
	o.setup = function(i) id = i if setup0 then setup0(i) end end
	S.chainCaster(o)
	local inner = S.tick
	local seen = {}
	S.tick = function(frame, cur, started)
		if id then
			local all = true
			for k, e in ipairs(want) do
				local ok = S.global(e[1], e[2], e[3], e[4] == 'self' and id or nil)
				if ok and not seen[k] then seen[k] = true S.note(string.format('%s %s = %d at tick %d', e[2], e[1], e[3], frame)) end
				all = all and (seen[k] or false)
			end
			local extra, text = true, ''
			if o.check then extra, text = o.check(id) end
			if all and extra then return S.finish('plot state reached' .. (text ~= '' and (': ' .. text) or '')) end
			if frame == S.maxFrames - 50 then
				local miss = {}
				for k, e in ipairs(want) do if not seen[k] then miss[#miss + 1] = e[2] .. ' ' .. e[1] .. '=' .. e[3] end end
				if not extra then miss[#miss + 1] = text end
				S.issue('not reached: ' .. table.concat(miss, ', '))
			end
		end
		return inner(frame, cur, started)
	end
end

-- Dialogue inside a fight (section D): the party attacks it, its AttackedBy response sets a variable and starts a
-- dialogue (Dialogue(Player1) walks up first). ok = the variable and a running dialogue (PSTF_InDialog), then the
-- dialogue is stepped closed and the fight must go on (or end) without a stuck turn.
function S.talker(o)
	S.keepDialogAfter = 61
	S.clickReplies = true
	local talked, after = false, 0
	o.check = function(id)
		if not talked and PSTF_InDialog() == 1 then
			talked = true
			S.note('dialogue started at tick ' .. S.frame .. ' (turn of ' .. S.hx(PSTF_TbcCurrent()) .. ')')
			S.keepDialogAfter = nil  -- step it closed from now on
		end
		if talked and PSTF_InDialog() == 0 then after = after + 1 end
		return talked and after > 60, talked and ('closed for ' .. after .. ' ticks') or 'no dialogue yet'
	end
	o.maxFrames = o.maxFrames or 4000
	S.plot(o)
end


-- Crowd fights (section C): the protagonist attacks one creature (provoke) or it is made hostile; the fight that
-- grows from it must end (a side gone, fled or no longer hostile) without a stuck turn or endless rounds.
-- o = {name, cre, spawn, provoke (default true), hostile, hp, expect = {{var, scope, v}}, maxFrames, rounds, notes}.
-- ok = the fight ran and has been over for 90 ticks, or (rounds = N, crowds too big to finish in a run) round N
-- began with no stuck turn (and every expect held at some point). The provoked creature may die or flee: its own
-- turn count is not checked.
function S.brawl(o)
	if o.provoke == nil then o.provoke = true end
	local ran, over, most, rounds = false, 0, 0, 0
	o.hp = o.hp or -1          -- its own HP: the fight must be able to end
	if o.partyHp == nil then o.partyHp = false end
	o.maxFrames = o.maxFrames or 9000
	o.anyTurns = true
	o.check = function(id)
		local cur, round = PSTF_TbcCurrent()
		if cur ~= -1 then
			ran = true over = 0
			local n = S.fighters()
			if n > most then most = n end
			if round and round > rounds then rounds = round end
		elseif ran then over = over + 1 end
		if o.rounds and rounds >= o.rounds and cur ~= -1 then
			return true, string.format('round %d of a %d-combatant fight began', rounds, most)
		end
		return ran and over > 90, string.format('fight over (%d rounds, up to %d combatants)', rounds, most)
	end
	S.plot(o)
end

-- {name, area, bit}: SetGlobal with the bit taken out (as BitClear, which a test cannot rely on through C:Eval).
function S.clearBit(b)
	local n, a, bit = b[1], b[2], b[3]
	local v = S.globalValue(n, a) or 0
	S.note(string.format('%s %s = %d before the test', a, n, v))
	if math.floor(v / bit) % 2 == 1 then PSTF_EvalAs(S.runner(), string.format('SetGlobal("%s","%s",%d)', n, a, v - bit), 1) end
end
function S.bitSet(name, area, bit) local v = S.globalValue(name, area) or 0 return math.floor(v / bit) % 2 == 1 end

-- Spawn by a walker in its own turn (coverage plan G2, S54/S55): the party stands at (x, y) + from, a foe (o.foe() or
-- a spawned o.foeCre) at foeAt from the protagonist is made hostile; on the protagonist's turn he walks onto (x, y),
-- the area script's NearLocation block spawns `count` creatures. o.clearBit = {name, area, bit} cleared first,
-- o.bitSet() reads it. Checks: count spawns, the bit set, no spawn joins during its own turn (held invariant: none
-- moves outside its turn), the walker's turn notes where it ended. o.region = a trigger region name instead of x, y;
-- o.pre() runs first; o.done = {name, scope, v} that must hold at the end; o.tick(frame, cur, phase) each tick,
-- o.check(spawned) at the end; o.walker(foe) -> the id that walks (default the protagonist; the foe for S81).
function S.walkSpawn(o)
	if o.manual == nil then o.manual = o.click and not o.realtime end
	local st = {phase = 'setup', t = 0}
	local before, spawned, joined = nil, {}, {}
	local foe, tno
	S.maxFrames = o.maxFrames or 4000
	S.steps[15] = function()
		tno = S.tno()
		if o.region then  -- a trigger region instead of a point: walk to the point inside it
			local r = S.region(o.region)
			if not r then return S.fail('no region ' .. o.region) end
			o.x, o.y = r.x, r.y
			S.note(string.format('region %s (script %s) inside point %d,%d', r.name, r.script, r.x, r.y))
			if o.through then o.tx, o.ty = r.x + o.through[1], r.y + o.through[2] end  -- walk across it to the far side
		end
		if o.pre then o.pre() end
		if o.clearBit then S.clearBit(o.clearBit) end
		for i = 0, 7 do
			local p = PSTF_PartyId(i)
			if p and p ~= -1 then
				if p ~= o.noHeal then PSTF_SetHp(p, 400, 400) end
				PSTF_EvalAs(p, string.format('JumpToPoint([%d.%d])', o.x + o.from[1] + 40 * i, o.y + o.from[2] + 20 * i), i == 0 and 0 or 1)
			end
		end
	end
	local before0
	S.steps[22] = function()
		if o.foeCre then before0 = S.ids() S.spawn(o.foeCre, o.foeAt[1], o.foeAt[2]) end
	end
	S.steps[30] = function()
		if o.foeCre then o.foe = function() return S.newIn(before0) end end
		if o.bitSet and o.bitSet() then return S.fail('the spawn bit is already set (clear did not work)') end
		foe = o.foe()
		if foe == -1 then return S.fail('no foe') end
		local x, y = S.pos(tno)
		PSTF_EvalAs(foe, string.format('JumpToPoint([%d.%d])', x + o.foeAt[1], y + o.foeAt[2]), 1)
		PSTF_SetHp(foe, 300, 300)
		PSTF_MakeEnemy(foe)
		before = S.ids()
		st.phase, st.t = 'fight?', S.frame
	end
	S.tick = function(frame, cur)
		if not before then return end
		if o.manual and cur ~= -1 and S.isParty(cur) then  -- no party AI (click runs): the player's End Turn for the others
			if st.ptCur ~= cur then st.ptCur, st.pt = cur, frame end
			local mine = cur == (o.walker and o.walker(foe) or tno) and (st.phase == 'fight?' or st.phase == 'walking')
			if not mine and frame - st.pt == 4 then PSTF_EndTurn() end
			if mine and st.phase == 'walking' and frame - st.pt == (o.turnWait or 450) then
				S.note(string.format('the walker turn is still open %d ticks after the click: End Turn', frame - st.pt))
				PSTF_EndTurn()
			end
		end
		if o.tick then o.tick(frame, cur, st.phase) end
		for id in pairs(S.ids()) do
			if not before[id] and not spawned[id] then
				spawned[id] = frame
				local x, y = S.pos(id)
				local side, _, _, ea = PSTF_Side(id)
				S.note(string.format('new creature %s at %d,%d (tick %d, turn of %s) side %s EA %s', S.hx(id), x or -1, y or -1, frame, S.hx(cur), tostring(side), tostring(ea)))
				if st.phase ~= 'walking' then S.note('  (it appeared outside the walk turn: phase ' .. st.phase .. ')') end
			end
		end
		for id, at in pairs(spawned) do
			if not joined[id] and S.inFight(id) then
				joined[id] = frame
				S.note(string.format('%s joined the fight %d ticks after it appeared (turn of %s)', S.hx(id), frame - at, S.hx(cur)))
				if cur == id then S.issue(S.hx(id) .. ' joined during its own turn') end
			end
		end
		if st.phase == 'fight?' then
			local w = o.walker and o.walker(foe) or tno
			if cur == w or (o.realtime and frame - st.t >= 120) then  -- realtime: the A/B run, no fight (env NOFIGHT)
				if o.act then o.act(w) elseif o.click then S.clickWorld(o.tx or o.x, o.ty or o.y) else PSTF_EvalAs(w, string.format('MoveToPoint([%d.%d])', o.tx or o.x, o.ty or o.y), 1) end
				S.walkerId = w
				local x, y = S.pos(w)
				S.note(string.format('protagonist\'s turn (round %d): walks from %d,%d to %d,%d', select(2, PSTF_TbcCurrent()), x, y, o.tx or o.x, o.ty or o.y))
				st.phase, st.t = 'walking', frame
			elseif frame - st.t > 1500 then return S.fail('no protagonist turn') end
		elseif st.phase == 'walking' then
			local x, y = S.pos(S.walkerId)
			if cur ~= S.walkerId and not (o.realtime and frame - st.t < 150) then
				local d = (o.act and not o.click) and 0 or math.sqrt((x - (o.tx or o.x)) ^ 2 + (y - (o.ty or o.y)) ^ 2)
				S.note(string.format('protagonist\'s turn over after %d ticks at %d,%d (%.0f px from the point)', frame - st.t, x, y, d))
				st.walks = (st.walks or 0) + 1
				if d > (o.reach or 40) and st.walks < (o.walks or 4) and next(spawned) == nil and not S.boxOff then st.phase, st.t = 'fight?', frame  -- walks on next turn
				else st.phase, st.t = 'after', frame end
			end
		elseif st.phase == 'after' then
			local n = 0 for _ in pairs(spawned) do n = n + 1 end
			if frame - st.t > (o.watch or 1200) then
				if o.check then o.check(spawned) end
				if o.bitSet and not o.bitSet() then S.issue('the spawn bit was never set') end
				if o.done and not S.global(o.done[1], o.done[2], o.done[3]) then S.issue(string.format('%s %s is not %d', o.done[2], o.done[1], o.done[3])) end
				if n ~= o.count then S.issue(string.format('%d creatures appeared (expected %d)', n, o.count)) end
				local nj = 0 for _ in pairs(joined) do nj = nj + 1 end
				for id in pairs(spawned) do
					local side, tgt, act, ea = PSTF_Side(id)
					local _, _, hp = PSTF_SpritePos(id, 1)
					S.note(string.format('spawn %s: side %s EA %s hp %s target %s', S.hx(id), tostring(side), tostring(ea), tostring(hp), S.hx(tgt)))
				end
				local last, rounds, mean = PSTF_RoundTicks()
				S.note(string.format('S114: %d combatants, %d rounds, mean %.1f world ticks per round (last %d)', S.fighters(), rounds, mean, last))
				return S.finish(string.format('%d spawned, %d joined', n, nj))
			end
		end
		for i = 0, 7 do
			local p = PSTF_PartyId(i)
			if p and p ~= -1 and p ~= o.noHeal then local _, _, h = PSTF_SpritePos(p, 1) if h and h > 0 and h < 100 then PSTF_SetHp(p, 400, 400) end end
		end
	end
end

-- Spawn by a variable set mid-fight (coverage plan G2, S56-S61): a foe (o.foe() or a spawned o.foeCre at o.foeAt
-- from the protagonist) is made hostile; after o.rounds (1) rounds o.set() runs (SetGlobal through S.runner());
-- every new creature is logged with its tick, side and EA. ok when `count` appeared (exactly) and o.done (a
-- {name, scope, v} the script sets at the end, if any) holds within o.watch (1500) ticks; the spread between the
-- first and last spawn is noted (Waits inside the area script run on world time).
function S.varSpawn(o)
	local st = {phase = 'setup', t = 0}
	local before, before0, spawned, joined, first, last = nil, nil, {}, {}, nil, nil
	local foe
	S.maxFrames = o.maxFrames or 4000
	S.steps[15] = function()
		for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
		if o.pre then o.pre() end
		if o.clearBit then S.clearBit(o.clearBit) end
		if o.foeCre then before0 = S.ids() S.spawn(o.foeCre, (o.foeAt or {80, 60})[1], (o.foeAt or {80, 60})[2]) end
	end
	S.steps[25] = function()
		foe = o.foeCre and S.newIn(before0) or o.foe()
		if foe == -1 then return S.fail('no foe') end
		if not o.foeCre then S.near(foe, (o.foeAt or {80, 60})[1], (o.foeAt or {80, 60})[2]) end
		PSTF_SetHp(foe, 300, 300)
		PSTF_MakeEnemy(foe)
		st.phase, st.t = 'fight?', S.frame
	end
	S.tick = function(frame, cur)
		if st.phase == 'fight?' and o.realtime then  -- A/B (env PSTF_TBC_NOFIGHT=1): set at the same tick, no fight
			if frame >= (o.realtime == true and 445 or o.realtime) then
				before = S.ids()
				if o.done and S.global(o.done[1], o.done[2], o.done[3]) then st.doneBefore = true end
				o.set(foe)
				S.note(string.format('variable set at tick %d (real time)', S.frame))
				st.phase, st.t = 'watch', S.frame
			end
		elseif st.phase == 'fight?' then
			if cur ~= -1 then
				st.phase = 'wait'
				S.afterRounds(o.rounds or 1, function()
					if o.done and S.global(o.done[1], o.done[2], o.done[3]) then st.doneBefore = true end
					before = S.ids()
					o.set(foe)
					S.note(string.format('variable set at tick %d (turn of %s)', S.frame, S.hx(PSTF_TbcCurrent())))
					st.phase, st.t = 'watch', S.frame
				end)
			elseif frame - st.t > 600 then return S.fail('no fight') end
		elseif st.phase == 'watch' then
			for id in pairs(S.ids()) do
				if not before[id] and not spawned[id] then
					spawned[id] = frame
					first, last = first or frame, frame
					local x, y = S.pos(id)
					local side, _, _, ea = PSTF_Side(id)
					S.note(string.format('new creature %s at %d,%d (tick %d, +%d, turn of %s) side %s EA %s', S.hx(id), x or -1, y or -1, frame, frame - st.t, S.hx(cur), tostring(side), tostring(ea)))
				end
			end
			for id, at in pairs(spawned) do
				if not joined[id] and S.inFight(id) then
					joined[id] = frame
					S.note(string.format('%s joined %d ticks after it appeared (turn of %s)', S.hx(id), frame - at, S.hx(cur)))
					if cur == id then S.issue(S.hx(id) .. ' joined during its own turn') end
				end
			end
			if o.done and st.doneBefore and first and not S.global(o.done[1], o.done[2], o.done[3]) then st.doneBefore = false end
			if o.done and not st.doneAt and not st.doneBefore and S.global(o.done[1], o.done[2], o.done[3]) then
				st.doneAt = frame
				S.note(string.format('%s %s = %d after %d ticks', o.done[2], o.done[1], o.done[3], frame - st.t))
			end
			if frame - st.t > (o.watch or 1500) then
				local n, nj = 0, 0
				for _ in pairs(spawned) do n = n + 1 end
				for _ in pairs(joined) do nj = nj + 1 end
				if n ~= o.count then S.issue(string.format('%d creatures appeared (expected %d)', n, o.count)) end
				if o.done and not st.doneAt then S.issue(string.format('%s %s never reached %d', o.done[2], o.done[1], o.done[3])) end
				if first then S.note(string.format('spawns spread over %d ticks (first +%d)', last - first, first - st.t)) end
				for id in pairs(spawned) do
					local side, tgt, act, ea = PSTF_Side(id)
					local _, _, hp = PSTF_SpritePos(id, 1)
					local x, y = S.pos(id)
					S.note(string.format('spawn %s: side %s EA %s hp %s target %s at %d,%d', S.hx(id), tostring(side), tostring(ea), tostring(hp), S.hx(tgt), x or -1, y or -1))
				end
				local tx, ty = S.pos(S.tno())
				S.note(string.format('protagonist at %d,%d', tx, ty))
				local lt, rounds, mean = PSTF_RoundTicks()
				S.note(string.format('S114: %d combatants, %d rounds, mean %.1f world ticks per round (last %d)', S.fighters(), rounds, mean, lt))
				if o.check then o.check(spawned) end
				return S.finish(string.format('%d spawned, %d joined', n, nj))
			end
		end
		for i = 0, 7 do
			local p = PSTF_PartyId(i)
			if p and p ~= -1 then local _, _, h = PSTF_SpritePos(p, 1) if h and h > 0 and h < 100 then PSTF_SetHp(p, 400, 400) end end
		end
	end
end

-- A trap region walked into by the protagonist on his turn (coverage plan G7, S73-S75): o = walkSpawn's options plus
-- region (required), maxDelay (ticks from going off to the party's first HP loss that is still fine), realtime (the
-- A/B run). The trap is armed first (PSTF_SetTrap). Notes when it went off and when (if at all) the party lost HP.
function S.trapTurn(o)
	local hp0, hitAt, enterAt
	o.count = o.count or 0
	o.watch = o.watch or 600
	o.from = o.from or {-260, 120}
	o.foeAt = o.foeAt or {60, 50}
	local pre = o.pre
	o.pre = function() local r = S.region(o.region) PSTF_SetTrap(r.id, 1, 0) if pre then pre() end end
	o.tick = function(frame, cur, phase)
		local r = S.region(o.region)
		local sum = 0
		for i = 0, 7 do
			local p = PSTF_PartyId(i)
			if p and p ~= -1 then local _, _, h = PSTF_SpritePos(p, 1) sum = sum + (h or 0) end
		end
		if phase == 'walking' and not enterAt and r and r.trapped == 0 then enterAt = frame hp0 = sum S.note('trap went off at tick ' .. frame) end
		if enterAt and not hitAt and sum < hp0 then
			hitAt = frame
			S.note(string.format('%s: trap damage %d to the party +%d ticks after (turn of %s)', o.realtime and 'real time' or 'turn-based', hp0 - sum, frame - enterAt, S.hx(cur)))
		end
	end
	local check = o.check
	o.check = function(sp)
		if not enterAt then S.issue('the trap never went off') end
		if enterAt and not hitAt then S.note('the trap went off and hurt nobody') end
		if hitAt and o.maxDelay and hitAt - enterAt > o.maxDelay then S.issue(string.format('the trap spell landed %d ticks after it went off (at most %d)', hitAt - enterAt, o.maxDelay)) end
		if check then check(sp) end
	end
	S.walkSpawn(o)
end

-- A trapped container opened by the protagonist on his turn (coverage plan G8, S82-S84): o = {box (script name),
-- foe|foeCre, from, maxDelay, realtime}. The box is armed (PSTF_SetTrap), the party stands at the box + from, a foe is
-- made hostile; on his turn he walks to it and opens it (S.openBox). Notes: the trap going off (trapped -> 0), the
-- party's first HP loss, the turn's end (combat.log END: action used or not), and the container screen if one opens.
function S.boxTurn(o)
	local hp0, hitAt, offAt
	o.region = o.box
	o.count = 0
	o.watch = o.watch or 600
	o.from = o.from or {-120, 60}
	o.foeAt = o.foeAt or {60, 50}
	local pre = o.pre
	o.pre = function()
		local r = S.region(o.box)
		S.note(string.format('%s trapped %d detected %d before; armed (flags %X)', o.box, r.trapped, r.detected, PSTF_SetTrap(r.id, 1, 0)))
		if pre then pre() end
	end
	o.act = function(w)
		if o.click then S.clickObject(S.region(o.box)) else S.openBox(w, o.box) end
	end
	o.tick = function(frame, cur, phase)
		local r = S.region(o.box)
		-- the opener's HP only: a foe's swing at another party member is no trap damage
		local _, _, sum = PSTF_SpritePos(S.walkerId or S.tno(), 1)
		sum = sum or 0
		if phase == 'walking' and not offAt and r and r.trapped == 0 then offAt = frame hp0 = sum S.boxOff = true S.note('the box trap went off at tick ' .. frame .. ' (turn of ' .. S.hx(cur) .. ')') end
		if o.click and offAt and not o.closed and frame - offAt >= 45 then  -- the player closes the container panel
			o.closed = frame
			S.note(string.format('closing the container panel (Escape) at tick %d, world clock %d', frame, PSTF_Clocks()))
			S.key('escape')
		end
		if o.closed and frame - o.closed == 30 then S.note('30 ticks after Escape: world clock ' .. PSTF_Clocks() .. ', ' .. PSTF_TbcState()) end
		if offAt and not hitAt and sum < hp0 then
			hitAt = frame
			S.note(string.format('%s: box trap damage %d to the opener +%d ticks after (turn of %s)', o.realtime and 'real time' or 'turn-based', hp0 - sum, frame - offAt, S.hx(cur)))
		end
	end
	local check = o.check
	o.check = function(sp)
		if not offAt then S.issue('the box trap never went off') end
		if offAt and not hitAt then S.note('the box trap went off and hurt nobody') end
		if hitAt and o.maxDelay and hitAt - offAt > o.maxDelay then S.issue(string.format('the trap spell landed %d ticks after it went off (at most %d)', hitAt - offAt, o.maxDelay)) end
		if check then check(sp) end
	end
	S.walkSpawn(o)
end

-- A door opened (or tried) by the protagonist on his turn (coverage plan G8, S85-S89): o = {door (script name),
-- foe|foeCre, from, lock = true|false|nil (set the door locked/unlocked first: PSTF_SetLock), check}. The party
-- stands at the door's work point + from; on his turn he is ordered OpenDoor(door) (the engine walks him there; a
-- locked door raises FailedToOpen, an open one Opened/HarmlessOpened). A dialogue that opens is noted with its turn
-- and stepped closed (the last reply). S.doorDlg = {opened = tick, closed = tick, turnsAfter = n} for o.check.
function S.doorTurn(o)
	S.clickReplies = true
	S.doorDlg = {turnsAfter = 0}
	local last
	o.region = o.door
	o.count = o.count or 0
	o.watch = o.watch or 700
	o.from = o.from or {-160, 80}
	o.foeAt = o.foeAt or {60, 50}
	local pre = o.pre
	o.pre = function()
		local r = S.region(o.door)
		if o.lock ~= nil then PSTF_SetLock(r.id, o.lock and 1 or 0, o.lock and 100 or 0) end
		S.note(string.format('door %s (id %s) at %d,%d%s', o.door, S.hx(r.id), r.x, r.y, o.lock == nil and '' or (o.lock and ', locked' or ', unlocked')))
		if pre then pre() end
	end
	o.act = function(w)
		if o.click then S.clickObject(S.region(o.door)) else PSTF_EvalAs(w, 'OpenDoor("' .. o.door .. '")', 1) end
	end
	local tick = o.tick
	o.tick = function(frame, cur, phase)
		local d = S.doorDlg
		if not d.opened and PSTF_InDialog() == 1 then d.opened = frame S.note(string.format('dialogue open at tick %d (turn of %s, phase %s)', frame, S.hx(cur), phase)) end
		if d.opened and not d.closed and PSTF_InDialog() == 0 then d.closed = frame S.note('dialogue closed at tick ' .. frame) end
		if d.closed and cur ~= last and cur ~= -1 then d.turnsAfter = d.turnsAfter + 1 end
		last = cur
		if tick then tick(frame, cur, phase) end
	end
	S.walkSpawn(o)
end
