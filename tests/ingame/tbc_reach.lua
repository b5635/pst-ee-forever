-- SPDX-License-Identifier: GPL-2.0-or-later
-- Orders out of reach in a turn-based fight (Hive save 000000126), given as a player gives them: Litany of Curses picked on
-- the hotbar, then a click on the foe (its own OnActionButton).
--   1. the walk into reach is previewed while aiming (pstfTbc.pathFt, not far), then Morte walks about that far and casts;
--   2. no feet left: "Too far!" while aiming and as the notice after the click, at once, the action still there (the bug:
--      "Action in progress" for 13 s, as the engine's path never came); then from close up the same cast works;
--   3. no feet left: a plain click on the foe (attack) says "Too far!" too, the action still there;
--   4. the mouse: goes through the health bar, not through the bottom bar; on the bottom bar there is no movement line.
--   tools\launch.ps1 -Save 000000126 -Lua tests\ingame\tbc_reach.lua -Env @{PSTF_TEST_TICK='1'}
--     -Until 'tbc_reach: ok|TEST FAIL' -Close -Timeout 400
-- tbc.too_far=0 fails it at step 1 (no preview while aiming): the toggle check; tbc.click_through=0 fails step 4.
local foe = 0x180018
local frames, at, step = 0, 0, 'start'
local morte, fx, fy = -1, 0, 0
local round0, want, spot = 0, 0, {}
local sx, sy, casts0, onway = 0, 0, 0, false
local function note(m) PSTF_Note('tbc_reach: ' .. m) end
local function fail(m) PSTF_Note('TEST FAIL: tbc_reach: ' .. step .. ': ' .. m) PSTF_PreviewAt(-1, -1) PSTF_HoverAt(-1, -1) pstfTestTick = nil end
local function go(s) step, at = s, frames end
local function isParty(id) for k = 0, 7 do if PSTF_PartyId(k) == id then return true end end return false end
local function name(id)
	local _, _, _, _, ref = PSTF_SpritePos(id, 1)
	return ref and Infinity_FetchString(ref) or ''
end
local function jump(p) PSTF_EvalAs(morte, string.format('JumpToPoint([%d.%d])', p[1], p[2]), 1) end
local function litany()
	for i, b in ipairs(pstfBar) do
		if type(b.tip) == 'string' and b.tip:find('Litany') then return i end
	end
end
-- a spot `lo`..`hi` px from the foe that can be walked to from the leader
local function findSpot(lo, hi)
	local first = fx > 2400 and 12 or 0  -- it walked east: a spot west of it, or the line's end and its label are off the view
	for d = lo, hi, 40 do
		for a = 0, 23 do
			local x = math.floor(fx + d * math.cos((a + first) * math.pi / 12))
			local y = math.floor(fy + d * 0.75 * math.sin((a + first) * math.pi / 12))
			if x > 60 and y > 60 then
				local ft = PSTF_PathFt(x, y)
				if ft and ft > 0 and ft < 90 then return {x, y} end
			end
		end
	end
end

local function spots()  -- it walks about in its own turns
	fx, fy = PSTF_SpritePos(foe, 1)
	spot.mid = findSpot(560, 800)
	spot.near = findSpot(170, 300)
	return spot.mid and spot.near
end

local othersTurn = false
function pstfTestTick()
	frames = frames + 1
	if frames == 2 then
		for s = 0, 7 do
			local id = PSTF_PartyId(s)
			if id ~= -1 and name(id):find('Morte') then morte = id end
		end
		PSTF_SharedTurns(0) -- one member at a time: the steps below go by whose turn it is
		if morte == -1 then return fail('no Morte in the party') end
		local x, y = PSTF_SpritePos(PSTF_PartyId(0), 1)
		PSTF_EvalAs(foe, string.format('JumpToPoint([%d.%d])', math.floor(x + 110), math.floor(y)), 1)
		return
	end
	if frames == 8 then PSTF_MakeEnemy(foe) PSTF_SetHp(foe, 1000, 1000) PSTF_SetHp(morte, 1000, 1000) return end
	if frames < 12 then return end
	local cur, round, party, used, acting, ft = PSTF_TbcCurrent()
	if cur == -1 then
		if frames > 900 then fail('no fight') end
		return
	end
	if cur ~= morte then
		othersTurn = step == 'next'  -- as the last one in a round the new round shows a tick before the turn moves on
		if isParty(cur) and frames % 10 == 0 then PSTF_EndTurn() end
		if step ~= 'start' and step ~= 'next' then return fail('the turn ended in the middle') end
		if frames > 6000 then fail('timeout') end
		return
	end
	if step == 'start' then
		if not spots() then return fail('no spot round the foe') end
		note(string.format('foe at %d,%d, mid %d,%d, near %d,%d', fx, fy, spot.mid[1], spot.mid[2], spot.near[1], spot.near[2]))
		jump(spot.mid)
		return go('aim1')
	end
	-- 1. the walk is previewed, then walked
	if step == 'aim1' and frames - at == 10 then
		local i = litany()
		if not i then return fail('no Litany of Curses on the hotbar') end
		pstfBarClick(i)
		PSTF_PreviewAt(fx, fy)
	elseif step == 'aim1' and frames - at == 24 then
		want = pstfTbc.pathFt or 0
		note(string.format('aiming from %d px: %d ft, "%s", far %s, pv "%s"', 560, want, pstfPathText(), tostring(pstfTbc.far), pstfTbc.pv or '?'))
		if want <= 0 or pstfTbc.far then return fail('no walk into reach while aiming') end
		sx, sy = PSTF_SpritePos(morte, 1)
		casts0 = PSTF_Casts(morte)
		PSTF_ClickObject(foe)
		PSTF_PreviewAt(-1, -1)
		return go('cast1')
	elseif step == 'cast1' then
		if ft < 30.5 and not used then onway = true end
		if frames - at == 12 then note(string.format('on the way: line %d ft, used %s', pstfTbc.pathFt or 0, tostring(used))) end
		if PSTF_Casts(morte) > casts0 then
			local x, y = PSTF_SpritePos(morte, 1)
			local walked = math.sqrt(((x - sx) / 16) ^ 2 + ((y - sy) / 12) ^ 2)
			note(string.format('cast after %.1f ft in a straight line (previewed %d), %.1f ft left', walked, want, ft))
			if not onway then return fail('the cast took the action before it got there') end
			if math.abs((31 - ft) - want) > 4 then return fail('it did not walk what the line showed') end
			round0 = round
			return go('end1')
		end
		if frames - at > 260 then return fail('the cast never came') end
	elseif step == 'end1' then
		if frames - at == 60 then PSTF_EndTurn() step = 'next' end
	elseif step == 'next' and othersTurn and round > round0 then
		-- 2. no feet left: walk them off, then stand in the middle distance
		if not spots() then return fail('no spot round the foe') end
		PSTF_EvalAs(morte, string.format('MoveToPoint([%d.%d])', spot.mid[1], spot.mid[2]), 1)
		return go('tire')
	elseif step == 'tire' then
		if ft < 0.06 then
			jump(spot.mid)
			return go('aim2')
		end
		if frames - at > 30 and not select(6, PSTF_SpritePos(morte, 1)) or (frames - at) % 70 == 69 then
			local s = (math.floor(frames / 70) % 2 == 0) and spot.mid or spot.near
			PSTF_EvalAs(morte, string.format('MoveToPoint([%d.%d])', s[1], s[2]), 1)
		end
		if frames - at > 900 then return fail('still has feet: ' .. ft) end
	elseif step == 'aim2' and frames - at == 50 then  -- the notice of the walk is gone
		if used then return fail('the action is gone before the cast') end
		pstfBarClick(litany())
		PSTF_PreviewAt(fx, fy)
	elseif step == 'aim2' and frames - at == 64 then
		note(string.format('no feet: "%s", far %s, pv "%s"', pstfPathText(), tostring(pstfTbc.far), pstfTbc.pv or '?'))
		if not pstfTbc.far or pstfPathText() ~= 'Too far!' or not pstfPathLabelOn() then return fail('no "Too far!" while aiming') end
		PSTF_ClickObject(foe)
		PSTF_PreviewAt(-1, -1)
		return go('refuse2')
	elseif step == 'refuse2' then
		if (pstfTbc.msg or '') == 'Too far!' then
			note(string.format('refused after %d ticks, used %s, acting %s', frames - at, tostring(used), tostring(acting)))
			if used or acting then return fail('the refused cast took the action') end
			jump(spot.near)
			return go('aim3')
		end
		if frames - at > 30 then return fail('no "Too far!" (used ' .. tostring(used) .. ', acting ' .. tostring(acting) .. ')') end
	elseif step == 'aim3' and frames - at == 10 then
		PSTF_PreviewAt(-1, -1)
		pstfBarClick(litany())
		casts0 = PSTF_Casts(morte)
	elseif step == 'aim3' and frames - at == 16 then
		PSTF_ClickObject(foe)
		return go('cast3')
	elseif step == 'cast3' then
		if PSTF_Casts(morte) > casts0 then
			note('from close up the same cast works with no feet left')
			round0 = round
			return go('next2')  -- action and feet are spent: the turn ends by itself
		end
		if frames - at > 120 then return fail('in reach with no feet: no cast (used ' .. tostring(used) .. ')') end
	end
end
-- the rest of the turns: step names without "next" in them fail above when the turn ends, so this part wraps it
local inner = pstfTestTick
local shown = 0
local othersTurn2 = false
function pstfTestTick()
	if step ~= 'next2' and step ~= 'tire4' and step ~= 'attack4' and step ~= 'ui' then return inner() end
	frames = frames + 1
	local cur, round, party, used, acting, ft = PSTF_TbcCurrent()
	if cur == -1 then return fail('the fight ended') end
	if step == 'next2' then
		if cur ~= morte then
			othersTurn2 = true
			if isParty(cur) and frames % 10 == 0 then PSTF_EndTurn() end
			return
		end
		if othersTurn2 and round > round0 then
			if not spots() then return fail('no spot round the foe') end
			go('tire4')
		end
		return
	end
	if cur ~= morte then return fail('the turn ended in the middle') end
	if step == 'tire4' then
		if ft < 0.06 then
			jump(spot.mid)
			return go('attack4')
		end
		if (frames - at) % 70 == 1 then
			local s = (math.floor((frames - at) / 70) % 2 == 0) and spot.mid or spot.near
			PSTF_EvalAs(morte, string.format('MoveToPoint([%d.%d])', s[1], s[2]), 1)
		end
		if frames - at > 900 then return fail('still has feet: ' .. ft) end
	elseif step == 'attack4' then
		-- 3. a plain click on the foe
		if frames - at == 50 then PSTF_ClickObject(foe) end
		if frames - at > 50 and (pstfTbc.msg or '') == 'Too far!' then
			note(string.format('attack refused after %d ticks, used %s', frames - at - 50, tostring(used)))
			if used or acting then return fail('the refused attack took the action') end
			PSTF_HoverAt(fx, fy)
			return go('ui')
		end
		if frames - at > 90 then return fail('the attack was not refused (used ' .. tostring(used) .. ', msg "' .. (pstfTbc.msg or '') .. '")') end
	elseif step == 'ui' then
		-- 4. the mouse and the interface
		local sw, sh = Infinity_GetScreenSize()
		if frames - at == 20 then
			if not pstfHov.on then return fail('no hover card over the foe') end
			local bar = 0
			for y = 120, 300, 4 do
				local plain, through = PSTF_OverUi(math.floor(sw / 2), y)
				if plain == 1 and through == 0 then bar = bar + 1 end
				if plain == 1 and through == 1 and y > 140 then return fail('the hover card stops the mouse at y ' .. y) end
			end
			note('hover card: the mouse goes through at ' .. bar .. ' heights')
			if bar < 4 then return fail('no health bar found in the middle of the screen') end
			local plain, through = PSTF_OverUi(math.floor(sw / 2), sh - 20)
			if plain ~= 1 or through ~= 1 then return fail('the bottom bar lets the mouse through') end
			PSTF_HoverAt(-1, -1)
			PSTF_Input(string.format('move %d %d', math.floor(sw / 2), sh - 20))
		elseif frames - at > 26 then
			if pstfTbc.pv == 'over the interface' and (pstfTbc.pathFt or 0) == 0 then
				note('mouse on the bottom bar: no line')
				note('ok')
				pstfTestTick = nil
			elseif frames - at > 80 then
				fail('mouse on the bottom bar: pv "' .. (pstfTbc.pv or '?') .. '", ' .. (pstfTbc.pathFt or 0) .. ' ft')
			end
		end
	end
end
