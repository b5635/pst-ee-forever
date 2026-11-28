-- SPDX-License-Identifier: GPL-2.0-or-later
-- Director for the "What if Planescape: Torment's combat was like Baldur's Gate 3?" Short (tools\showcase\record_bg3.ps1
-- puts this file in front of each clip). The engine's Lua has no coroutines, so a clip is a queue of steps run on world
-- ticks (env PSTF_TEST_TICK=1): every helper below SCHEDULES its work (H.step), waits block the queue (H.waitMs,
-- H.waitUntil). Steps scheduled while a step runs go right after it, in order, so helpers nest like plain code.
-- Values found later are read inside H.step(function() ... end) (e.g. H.picked, H.cx).
-- The party is played with the REAL mouse: 'showcase_mouse:' log lines that tools\record.ps1 -Clicks turns into
-- human-looking glides (tools\human_mouse.cs: arcs, overshoot, tremor) and clicks. The cursor is aimed in screen px
-- from PSTF_CursorWorld (world = engine mouse px + k, k measured once and moved with the view; the engine's mouse
-- space is smaller than the desktop: record.ps1 scales it), checked after each glide (for
-- creatures: the engine's own pick) and corrected like a hand would. A clip ends with '<H.id>: done' (or TEST FAIL).
H = H or {}
H.id = H.id or 'bg3'
H.ticks = {}        -- functions run every world tick (HP keepers ...)
H.frame = 0
H.q = {}
H.cx, H.cy = nil, nil  -- where the cursor was last sent (screen px)
local pending = nil
local started, finished = false, false
local function now() return Infinity_GetClockTicks() end
H.now = now
local function rnd(a, b) return a + (b - a) * math.random() end
H.rnd = rnd
function H.note(s) PSTF_Note(H.id .. ': ' .. s) end
function H.fail(s)
	PSTF_Note('TEST FAIL: ' .. H.id .. ': ' .. tostring(s))
	H.q, pending, H.failed, finished = {}, {}, true, true
end

-- ---- the step queue ----------------------------------------------------------------------------------------------
function H.step(fn) table.insert(pending or H.q, fn) end
local function block(test) table.insert(pending or H.q, {test = test}) end
function H.waitMs(ms) H.step(function() local t = now() + ms block(function() return now() >= t end) end) end
function H.waitUntil(fn, ms)
	H.step(function()
		local t = now() + (ms or 60000)
		block(function() return fn() or now() >= t end)
	end)
end
function H.yield() H.step(function() local f = H.frame block(function() return H.frame > f end) end) end
function H.run(fn) started = true H.step(fn) end

function pstfTestTick()
	H.frame = H.frame + 1
	for _, f in ipairs(H.ticks) do
		local ok, err = pcall(f)
		if not ok then return H.fail('tick: ' .. tostring(err)) end
	end
	for _ = 1, 400 do
		local s = H.q[1]
		if not s then break end
		if type(s) == 'table' then
			local ok, r = pcall(s.test)
			if not ok then return H.fail(r) end
			if not r then break end
			table.remove(H.q, 1)
		else
			table.remove(H.q, 1)
			pending = {}
			local ok, err = pcall(s)
			local p = pending
			pending = nil
			if not ok then return H.fail(err) end
			for i = #p, 1, -1 do table.insert(H.q, 1, p[i]) end
		end
	end
	if started and not finished and #H.q == 0 then finished = true H.note('done') end
end

-- ---- creatures ---------------------------------------------------------------------------------------------------
function H.pos(id) local x, y = PSTF_SpritePos(id, 1) return x, y end
function H.hp(id) local _, _, h = PSTF_SpritePos(id, 1) return h or -1 end
function H.alive(id) local x = PSTF_SpritePos(id, 1) return x and x >= 0 and H.hp(id) > 0 end
function H.slot(id) for i = 0, 7 do if PSTF_PartyId(i) == id then return i end end return -1 end
function H.isParty(id) return H.slot(id) >= 0 end
function H.nameOf(id)
	local i = 0
	for v in PSTF_PartyNames():gmatch('[^,]+') do
		if PSTF_PartyId(i) == id then return v:lower() end
		i = i + 1
	end
	return string.format('%X', id)
end
function H.dist(a, b)
	local ax, ay = H.pos(a)
	local bx, by = H.pos(b)
	if not ax or ax < 0 or not bx or bx < 0 then return 1e9 end
	return math.sqrt((ax - bx) ^ 2 + ((ay - by) * 4 / 3) ^ 2)
end
H.foes = {}
function H.nearestFoe(id)
	local best, bd = nil, 1e9
	for _, f in ipairs(H.foes) do
		if H.alive(f) then
			local d = H.dist(id, f)
			if d < bd then best, bd = f, d end
		end
	end
	return best
end
function H.foesLeft() local n = 0 for _, f in ipairs(H.foes) do if H.alive(f) then n = n + 1 end end return n end
-- keep foes at >= foeFloor HP (nil = let them die) and the party at >= partyFloor
H.foeFloor, H.foeRefill, H.partyFloor, H.partyRefill = nil, 80, 30, 70
table.insert(H.ticks, function()
	if H.foeFloor then
		for _, f in ipairs(H.foes) do local h = H.hp(f) if h > 0 and h < H.foeFloor then PSTF_SetHp(f, H.foeRefill) end end
	end
	if H.partyFloor then
		for i = 0, 7 do
			local p = PSTF_PartyId(i)
			if p and p ~= -1 then local h = H.hp(p) if h > 0 and h < H.partyFloor then PSTF_SetHp(p, H.partyRefill) end end
		end
	end
end)
-- make the creatures hostile (a fight starts); hp = their HP
function H.makeFoes(ids, hp)
	for _, k in ipairs(ids) do
		local x = PSTF_SpritePos(k, 1)
		local known = false
		for _, f in ipairs(H.foes) do if f == k then known = true end end
		if x and x >= 0 and not H.isParty(k) and not known then
			PSTF_MakeEnemy(k)
			if hp then PSTF_SetHp(k, hp, hp) end
			H.foes[#H.foes + 1] = k
		end
	end
	H.note(#H.foes .. ' foes')
end

-- ---- the turn ----------------------------------------------------------------------------------------------------
-- id, round, party, used, acting, ft
function H.cur() return PSTF_TbcCurrent() end
function H.panning() local _, pan = PSTF_CameraSteps() return pan == 1 end
function H.myTurn(id) local c = H.cur() return c == id end
function H.acted(id)
	local c, _, _, used, acting = H.cur()
	if c ~= id then return true end
	local _, busy, path = PSTF_Action(id, 1)
	return used and not acting and busy ~= 1 and path ~= 1
end
function H.still(id) local _, busy, path = PSTF_Action(id, 1) return busy ~= 1 and path ~= 1 end

-- ---- the mouse ---------------------------------------------------------------------------------------------------
local function glideMs(d) return math.floor(260 + 120 * math.log(1 + d / 30) / math.log(2) + rnd(-40, 60)) end
local function send(verb, mode, x, y, ms, extra)
	PSTF_Note(string.format('showcase_mouse: %s %s %d,%d %d%s', verb, mode, math.floor(x + 0.5), math.floor(y + 0.5), ms, extra or ''))
end
local function settle(verb, ms) return ms + ((verb and verb ~= 'move') and 420 or 0) + 180 end
H.k = nil
local function viewNow() local vx, vy = PSTF_ViewCenter() return vx, vy end
function H.calibrate()
	H.step(function()
		H.uw, H.uh = Infinity_GetScreenSize()
		send('move', 'c', 0, 0, 500)
	end)
	H.waitMs(1100)
	H.step(function()
		local wx, wy, sx, sy = PSTF_CursorWorld()
		if not wx or wx < 0 then return H.fail('calibrate: the cursor is not on the world view') end
		H.sw, H.sh = sx * 2, sy * 2
		H.cx, H.cy = sx, sy
		local vx, vy = viewNow()
		H.k = {wx - sx, wy - sy, vx, vy}
		H.scale = H.sw / H.uw
		H.note(string.format('calibrated: screen %dx%d, ui %dx%d, world = screen + %d,%d (view %d,%d)', H.sw, H.sh, H.uw, H.uh,
			H.k[1], H.k[2], vx, vy))
	end)
end
function H.toScreen(x, y)
	local vx, vy = viewNow()
	return x - (H.k[1] + vx - H.k[3]), y - (H.k[2] + vy - H.k[4])
end
-- glide to screen px; verb move | click | rclick; ms nil = a human time for the distance
function H.glide(sx, sy, verb, ms)
	H.step(function()
		local d = math.sqrt((sx - (H.cx or sx)) ^ 2 + (sy - (H.cy or sy)) ^ 2)
		local m = ms or glideMs(d * 1.5)
		-- the engine's mouse space (H.sw x H.sh, from the calibration) is scaled to the desktop by record.ps1
		send(verb or 'move', 'u', sx, sy, m, string.format(' %d,%d', H.sw, H.sh))
		H.cx, H.cy = sx, sy
		H.waitMs(settle(verb, m))
	end)
end
-- click (or rclick) where the cursor is
function H.clickHere(verb) H.step(function() H.glide(H.cx, H.cy, verb or 'click', 40) end) end
function H.hoverWorld(x, y, ms)
	H.step(function()
		local sx, sy = H.toScreen(x, y)
		H.glide(sx, sy, 'move', ms)
		H.step(function()
			-- a hand corrects when it missed (the view scrolled under it)
			local wx, wy = PSTF_CursorWorld()
			if wx and wx >= 0 and (math.abs(wx - x) > 3 or math.abs(wy - y) > 3) then
				local cx, cy = H.toScreen(x, y)
				H.glide(cx, cy, 'move', 160)
			end
		end)
	end)
end
-- hover a creature until the engine picks it (its selection circle at the feet): H.picked
local tries = {{0, -6}, {0, 0}, {-8, -4}, {8, -4}, {0, -12}, {0, 6}}
function H.hoverCreature(id, ms)
	H.picked = false
	local function attempt(i)
		H.step(function()
			local x, y = H.pos(id)
			if not x or x < 0 then return end
			H.hoverWorld(x + tries[i][1] + rnd(-2, 2), y + tries[i][2] + rnd(-2, 2), i == 1 and ms or 180)
			H.waitMs(120)
			H.step(function()
				local _, _, _, _, pick = PSTF_CursorWorld()
				if pick == id then H.picked = true return end
				if i < #tries then attempt(i + 1) else H.note(string.format('hover: %X never picked (pick %s)', id, tostring(pick))) end
			end)
		end)
	end
	attempt(1)
end
-- UI units (Infinity_GetScreenSize space)
function H.glideUi(x, y, verb, ms)
	H.step(function()
		local sx, sy = x * H.scale, y * H.scale
		local d = math.sqrt((sx - (H.cx or sx)) ^ 2 + (sy - (H.cy or sy)) ^ 2)
		local m = ms or glideMs(d * 1.5)
		send(verb or 'move', 'u', x, y, m, string.format(' %d,%d', H.uw, H.uh))
		H.cx, H.cy = sx, sy
		H.waitMs(settle(verb, m))
	end)
end
-- the mouse drifts near the action while the enemy acts (off the creatures)
function H.lookAt(id, dx, dy)
	H.step(function()
		local x, y = H.pos(id)
		if not x or x < 0 then return end
		H.hoverWorld(x + (dx or rnd(-140, 140)), y + (dy or rnd(60, 110)), math.floor(rnd(600, 900)))
	end)
end

-- ---- the hotbar (BG3 layout: hud.cpp pstfBarLayout) ---------------------------------------------------------------
local function barOrigin() return math.floor((H.uw - 1024) / 2), H.uh - 85 end
function H.barFind(pred)
	pstfBarCollect()
	for g, e in ipairs(pstfBar) do if pred(e) then return g, e end end
end
function H.barTip(pat) return H.barFind(function(e) return e.tip and tostring(e.tip):lower():find(pat:lower(), 1, true) end) end
function H.barMove(id) return H.barFind(function(e) return e.move and e.id == id end) end
function H.barList()
	pstfBarCollect()
	local t = {}
	for g, e in ipairs(pstfBar) do t[#t + 1] = g .. ':' .. tostring(e.icon) .. ':' .. tostring(e.tip) end
	return table.concat(t, ' | ')
end
-- clicks the hotbar entry find() returns (its index; paged there with the arrows first), after a `look` ms hover
-- (its tooltip). H.barOk = an entry was found and clicked.
function H.barClick(find, look)
	H.step(function()
		local g = find()
		H.barOk = g ~= nil
		if not g then return end
		local x0, y0 = barOrigin()
		local per = pstfBarPerPage()
		local page = math.floor((g - 1) / per) + 1
		local guard = 0
		local function paging()
			H.step(function()
				if pstfBarPage ~= page and guard < 6 then
					guard = guard + 1
					local px = x0 + 342 + PSTF_BAR_COLS * 42 + 11
					H.glideUi(px, (pstfBarPage < page) and (y0 + 62) or (y0 + 23), 'click')
					H.waitMs(250)
					paging()
					return
				end
				local k = g - (page - 1) * per
				local col, row = (k - 1) % PSTF_BAR_COLS, math.floor((k - 1) / PSTF_BAR_COLS)
				local x, y = x0 + 342 + col * 42 + 19 + rnd(-5, 5), y0 + 3 + row * 41 + 19 + rnd(-5, 5)
				H.glideUi(x, y, 'move')
				H.waitMs(look or 500)
				H.glideUi(x, y, 'click', 40)
			end)
		end
		paging()
	end)
end
function H.endTurn()
	H.step(function()
		local x0, y0 = barOrigin()
		H.glideUi(x0 + 788 + 30 + rnd(-8, 8), y0 + 13 + 30 + rnd(-8, 8), 'click')
	end)
end
-- ends the turn of `id` with the End Turn button once it acted (if the fight did not move on by itself)
function H.finishTurn(id, ms)
	H.waitUntil(function() return H.acted(id) end, ms or 20000)
	H.waitMs(math.floor(rnd(300, 700)))
	H.step(function() if H.myTurn(id) then H.endTurn() end end)
	H.waitUntil(function() return not H.myTurn(id) end, 4000)
	H.step(function() if H.myTurn(id) then PSTF_EndTurn() end end)
end
-- after a walk: stand still, then End Turn
function H.finishWalk(id)
	H.waitUntil(function() return H.still(id) or not H.myTurn(id) end, 12000)
	H.waitMs(math.floor(rnd(400, 800)))
	H.step(function() if H.myTurn(id) then H.endTurn() end end)
	H.waitUntil(function() return not H.myTurn(id) end, 4000)
	H.step(function() if H.myTurn(id) then PSTF_EndTurn() end end)
end

-- ---- common turns ------------------------------------------------------------------------------------------------
-- a quick, plain party turn: a look at the foe, a click on it, End Turn when done
function H.attackTurn(id, foe)
	H.step(function()
		foe = foe or H.nearestFoe(id)
		if not foe then PSTF_EndTurn() return end
		H.hoverCreature(foe)
		H.waitMs(math.floor(rnd(350, 700)))
		H.clickHere()
		H.finishTurn(id)
	end)
end
-- the BG3 look: a couple of ground spots on the way (the path line and its feet), then the foe (hit chance), click
function H.scoutAttackTurn(id, foe)
	H.step(function()
		foe = foe or H.nearestFoe(id)
		if not foe then PSTF_EndTurn() return end
		local ax, ay = H.pos(id)
		local fx, fy = H.pos(foe)
		for _, f in ipairs({0.45, 0.8}) do
			H.hoverWorld(ax + (fx - ax) * f + rnd(-60, 60), ay + (fy - ay) * f + rnd(10, 40))
			H.waitMs(math.floor(rnd(700, 1000)))
		end
		H.hoverCreature(foe)
		H.waitMs(math.floor(rnd(900, 1300)))
		H.clickHere()
		H.finishTurn(id)
	end)
end

-- Runs the fight: o.turn(id, n, round) schedules a party turn (it must end it: H.finishTurn), o.enemy(id, round) is
-- called once at each other turn (the mouse may watch), o.stop() ends it early, o.after() runs when it is over.
function H.fight(o)
	local last, seen = nil, 0
	local t0 = nil
	local function loop()
		H.step(function()
			t0 = t0 or now()
			local id, round, party = H.cur()
			local key = id .. ':' .. round
			if (o.stop and o.stop()) or (id == -1 and seen > 0) or now() - t0 > (o.ms or 300000) then
				if now() - t0 > (o.ms or 300000) then H.note('fight loop timed out') end
				if o.after then o.after() end
				return
			end
			if id ~= -1 and key ~= last then
				last = key
				H.waitUntil(function() return not H.panning() end, 3000)
				if party then
					seen = seen + 1
					local n = seen
					H.waitMs(350)
					H.step(function() if H.myTurn(id) then o.turn(id, n, round) end end)
				elseif o.enemy then o.enemy(id, round) end
			else
				H.yield()
			end
			loop()
		end)
	end
	loop()
end
