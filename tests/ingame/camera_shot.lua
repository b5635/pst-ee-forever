-- SPDX-License-Identifier: GPL-2.0-or-later
-- [tbc] camera_action: an attack from afar or a spell moves the view so that both ends of it are seen, clear of the HUD.
-- Ignus and the Nameless One act at a Hive thug far away. Before each order the view is put so that the thug stands under
-- the turn order cards, under the bottom bar, under the portraits (classic: past the left edge), or off the screen. Afterwards both must be on the screen
-- and under none of the HUD's items (the items' own areas, not the numbers the mod aims for). Three more cases must not move
-- the view: both in plain sight already ('clear': mid screen; 'beside': the thug right of the turn order cards, as high up), and the option off (the toggle check: the thug stays covered).
--   tools\itest.ps1 -Save 000000990 -Lua tests\ingame\camera_shot.lua -Env @{PSTF_TEST_TICK='1'} -Until 'camera_shot: ok|TEST FAIL' -Timeout 240
-- Nordom's crossbow: -Save 000000200 and a copy with the prefix line   pstfShot = {archer = 'Nordom'}
-- The classic layout: the same under with_ini.ps1 -Set 'tbc.bg3_layout=0'. Shots with env PSTF_CMD_DIR = an existing folder: logs\camera_<n>_<case>.bmp
local P = pstfShot or {archer = 'Ignus', caster = true}
local LOGS = 'pst_forever/logs/camera_'
local CASES = {'top', 'bottom', 'left', 'off', 'clear', 'beside', 'optoff'}
local STAY = {clear = true, beside = true}  -- both in plain sight already
local f, foe, home, bows, mage = 0, -1, nil, -1, -1
local todo, turn, was, done, bad, moves = {}, nil, -1, 0, {}, 0
local function note(m) PSTF_Note('camera_shot: ' .. m) end
local function stop(m) pstfTestTick = nil PSTF_CameraShot(1) PSTF_Note(m) end
local function fail(m) stop('TEST FAIL: camera_shot: ' .. m) end
local function pos(id) local x, y = PSTF_SpritePos(id, 1) return x, y end
local function byName(want)
	local i = 0
	for v in PSTF_PartyNames():gmatch('[^,]+') do
		if v:find(want) then return PSTF_PartyId(i) end
		i = i + 1
	end
	return -1
end
-- every HUD item on the screen now: {name, x, y, w, h}
local function hud(sw, sh)
	local out = {}
	local function add(name)
		local x, y, w, h = Infinity_GetArea(name)
		if x and w > 1 and h > 1 and x + w > 0 and y + h > 0 then out[#out + 1] = {name, x, y, w, h} end
	end
	for i = 1, #pstfTbc.cards do add('pstfCardFrame' .. i) end
	for i = 1, PSTF_BAR do if pstfBarOn(i) then add('pstfBarHit' .. i) end end
	if pstfParty() then add('pstfPanel') add('pstfEndTurn') end
	add('pstfMode')
	if pstfBg3 then
		for p = 0, Infinity_GetNumCharacters() - 1 do add('pstfPortBg' .. p) end
		out[#out + 1] = {'bottom bar', math.floor((sw - 1024) / 2), sh - 85, 1024, 85}
	else
		out[#out + 1] = {'bottom bar', 0, sh - 85, sw, 85}
	end
	return out
end
-- where a creature is on the screen, worked out here from the view's centre and the zoom: feet and head
local function onScreen(id)
	local sw, sh = Infinity_GetScreenSize()
	local x, y = pos(id)
	local cx, cy = PSTF_ViewCenter()
	local z = PSTF_Zoom()
	return (x - cx) / z + sw / 2, (y - cy) / z + sh / 2, 70 / z
end
local function covered(id)
	local sw, sh = Infinity_GetScreenSize()
	local x, y, tall = onScreen(id)
	local l, t, r, b = x - 12, y - tall, x + 12, y
	if l < 0 or t < 0 or r > sw or b > sh then return string.format('off the screen (%d,%d)', x, y) end
	for _, a in ipairs(hud(sw, sh)) do
		if l < a[2] + a[4] and r > a[2] and t < a[3] + a[5] and b > a[3] then return 'under ' .. a[1] end
	end
end
-- the view's centre that puts the thug at a spot of the screen
local function place(case, actor)
	local sw, sh = Infinity_GetScreenSize()
	local z = PSTF_Zoom()
	local fx, fy = pos(foe)
	local ax, ay = pos(actor)
	local at = {top = {sw / 2, 50}, bottom = {sw / 2, sh - 30}, left = {pstfBg3 and 40 or -60, sh / 2}, off = {sw + 150, sh / 2}, beside = {sw - 60, 95}, optoff = {sw / 2, 50}}
	if case == 'clear' then return math.floor((fx + ax) / 2), math.floor((fy + ay) / 2) end
	local p = at[case]
	return math.floor(fx - (p[1] - sw / 2) * z), math.floor(fy - (p[2] - sh / 2) * z)
end
local function finish(t, what)
	local _, _, _, by, at = PSTF_CameraShot()
	if t.case ~= 'optoff' and by == t.actor and at ~= foe then  -- somebody else joined and stood nearer: says nothing about the thug
		return note(string.format('%s %s: again, the order went to %X', what, t.case, at))
	end
	done = done + 1
	if not STAY[t.case] and t.case ~= 'optoff' then moves = moves + 1 end
	local cx, cy = PSTF_ViewCenter()
	local _, moved, clear = PSTF_CameraShot()
	local a, b = covered(t.actor), covered(foe)
	local d = math.max(math.abs(cx - t.vx), math.abs(cy - t.vy))
	note(string.format('%d %s %s: before %s; view moved %d px (%d moves, %d clear); actor %s, target %s', done, what, t.case, t.before or 'both seen', d,
		moved - t.moved, clear - t.clear, a or 'seen', b or 'seen'))
	if PSTF_Shot then PSTF_Shot(LOGS .. done .. '_' .. t.case .. '.bmp', 1) end
	local why
	if STAY[t.case] then
		if d > 1 or clear - t.clear ~= 1 then why = 'the view moved though both were seen; boxes ' .. tostring((select(6, PSTF_CameraShot()))) end
	elseif t.case == 'optoff' then
		if d > 1 or not b then why = 'the option is off and the view moved' end
	elseif a or b then why = 'actor ' .. (a or 'seen') .. ', target ' .. (b or 'seen')
	elseif moved - t.moved ~= 1 then why = (moved - t.moved) .. ' moves, not 1' end
	if why then bad[#bad + 1] = what .. ' ' .. t.case .. ': ' .. why end
	PSTF_CameraShot(1)
end
function pstfTestTick()
	f = f + 1
	if f == 2 then
		PSTF_CombatMode(1, 'camera_shot') PSTF_SharedTurns(0) PSTF_Swarm(0) PSTF_AttackEndsTurn(0)
		if game and game:GetPartyAI() then game:ToggleAI() end
		bows = byName(P.archer)
		if bows == -1 then return fail('no ' .. P.archer) end
		if P.caster then mage = PSTF_PartyId(0) end
		foe = P.foe or PSTF_MakeEnemyNearest()
		if P.foe == nil and foe == -1 then return fail('no foe') end
		home = {pos(foe)}
		for l = 0, 7 do PSTF_EvalAs(foe, 'ChangeAIScript("",' .. l .. ')', 0) end
		for _, c in ipairs(CASES) do todo[#todo + 1] = {bows, c} if mage ~= -1 then todo[#todo + 1] = {mage, c} end end
	end
	if f == 4 then PSTF_MakeEnemy(foe) end
	if f < 6 then return end
	if f % 10 == 0 then
		PSTF_SetHp(foe, 900, 900)
		for i = 0, 8 do local id = PSTF_PartyId(i) if id ~= -1 then PSTF_SetHp(id, 300, 300) end end
	end
	if f > 6000 then return fail('took too long, ' .. done .. ' done') end
	local cur = PSTF_TbcCurrent()
	if cur == -1 then if f > 400 and not was then fail('no fight') end return end
	if cur ~= was then
		if turn and turn.ordered and not turn.over then bad[#bad + 1] = turn.case .. ': the turn ended before it was looked at' end
		was, turn = cur, nil
		for i, c in ipairs(todo) do
			if c[1] == cur then turn = {actor = cur, case = c[2], at = f, n = i} break end
		end
	end
	if #todo == 0 then
		if moves < (mage ~= -1 and 6 or 3) then return fail('only ' .. moves .. ' cases moved the view') end
		if #bad > 0 then return fail(#bad .. ' bad: ' .. table.concat(bad, '; ')) end
		return stop('camera_shot: ok, ' .. done .. ' cases')
	end
	if not turn or turn.over then
		if f % 4 == 0 then PSTF_EndTurn() end
		return
	end
	local n = f - turn.at
	if n == 2 then  -- both to their places: the actor on another side of the thug every other turn
		PSTF_EvalAs(foe, string.format('JumpToPoint([%d.%d])', home[1], home[2]), 1)
		PSTF_EvalAs(cur, string.format('JumpToPoint([%d.%d])', home[1] + (turn.case == 'beside' and -60 or P.dx or -300), home[2] + (turn.case == 'beside' and 200 or P.dy or 30)), 1)
	elseif n == 14 then
		local vx, vy = place(turn.case, cur)
		PSTF_CenterAt(vx, vy)
		if turn.case == 'optoff' then PSTF_CameraShot(0) end
	elseif n == 18 then
		turn.vx, turn.vy = PSTF_ViewCenter()
		turn.before = covered(foe)
		if STAY[turn.case] then
			local why = turn.before or covered(cur)
			if why and turn.case == 'clear' then return fail('clear: they do not fit: ' .. why) end
			if why then
				note(turn.case .. ': skipped, they do not fit: ' .. why)
				turn.over = true
				table.remove(todo, turn.n)
				return
			end
		elseif not turn.before then  -- the map ends there
			local x, y = onScreen(foe)
			note(string.format('%s: skipped, the view cannot go that far (the thug is at %d,%d)', turn.case, x, y))
			turn.over = true
			table.remove(todo, turn.n)
			return
		end
		local _, m, c = PSTF_CameraShot()
		turn.moved, turn.clear, turn.ordered = m, c, true
		PSTF_EvalAs(cur, cur == mage and 'SpellNoDec(NearestEnemyOf(Myself),2107)' or 'Attack(NearestEnemyOf(Myself))')
	elseif n == 34 then  -- a second later: the pan (a quarter of a second) is over, the shot is still going on
		local n0 = done
		finish(turn, cur == mage and 'spell' or 'attack')
		turn.over = true
		if done > n0 then table.remove(todo, turn.n) end
	end
end
