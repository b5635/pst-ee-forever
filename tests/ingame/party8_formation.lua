-- SPDX-License-Identifier: GPL-2.0-or-later
-- 9-member party: formations with 9 places ([party] formation8). The engine's formation tables have 7
-- points; a member past the 7th used to keep where it stood relative to the leader (and its own
-- facing). Checks, for every formation 0..11:
--  1. points: CAIGroup::GetOffsets (hooked) at 6 angles with all 9 selected: every point equals the
--     engine's RotateOffsets of the table point (rot=, our 8th and 9th included: the engine's tables and angle,
--     ours rotated the same way); 9 distinct points, ours >= 1.5 squares from every other;
--     facings (GetFacings, hooked) equal the table facings + angle.
--  2. walking: formations 1..11 (0 = follow the leader, no offsets), the selection is sent across the
--     area (PSTF_GroupMove = a ground click); everyone stops; the 8th and 9th end within 48 px of their
--     spot unless a wall or someone else is on it (then the engine picks the nearest open square, as for
--     its own 7: those land 0..7 px off, 95..196 px where blocked; at most 2 blocked walks), and nobody
--     shares a spot. Targets: A (the leader's start) and B = A + 176 px east, in turn.
--  3. a selection smaller than the party (area moves read all 9 points): points 7 and 8 are still ours.
-- Save 000000201 (stable 9-member party, all selected at load).
-- Run: tools\launch.ps1 -Save 000000201 -Lua tests\ingame\party8_formation.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'party8_formation: ok|TEST FAIL' -Close -Timeout 300
-- Toggle check: [party] formation8=0 fails it at step 1 ("formation8 is off").
local f = 0
local function fail(msg) PSTF_Note('TEST FAIL: party8_formation: ' .. msg) pstfTestTick = nil end
local function trunc(x) if x >= 0 then return math.floor(x) end return -math.floor(-x) end
local function pairsOf(s, key)
	local part = s:match(key .. '=([%-%d,;]+)')
	local p = {}
	if not part then return p end
	for x, y in part:gmatch('(%-?%d+),(%-?%d+)') do p[#p + 1] = { tonumber(x), tonumber(y) } end
	return p
end
local function listOf(s, key)
	local part = s:match(key .. '=([%-%d,]+)')
	local p = {}
	if not part then return p end
	for v in part:gmatch('%-?%d+') do p[#p + 1] = tonumber(v) end
	return p
end
local function query(form, angle)
	local s = PSTF_Formation(form, angle)
	return s, tonumber(s:match('selected=(%-?%d+)')), s:match('f8=(%d)') == '1', pairsOf(s, 'pts'), pairsOf(s, 'rot'),
		listOf(s, 'face'), listOf(s, 'want'), listOf(s, 'ids')
end
local function cheb(a, b) return math.max(math.abs(a[1] - b[1]), math.abs(a[2] - b[2])) end

-- 1. points and facings, all 9 selected
local function checkPoints(form, angle, want_sel8)
	local s, sel, f8, p, rot, face, want = query(form, angle)
	if not f8 then return 'formation8 is off (no rotation hook): ' .. s end
	if #p ~= 9 or #rot ~= 9 then return ('formation %d angle %d: %d points, %d rotated'):format(form, angle, #p, #rot) end
	for i = 1, 9 do
		if p[i][1] ~= rot[i][1] or p[i][2] ~= rot[i][2] then
			return ('formation %d angle %d: point %d is %d,%d, engine rotation of the table %d,%d'):format(form, angle,
				i - 1, p[i][1], p[i][2], rot[i][1], rot[i][2])
		end
	end
	for i = 1, 9 do
		for j = i + 1, 9 do
			local d = cheb(p[i], p[j])
			if d == 0 then return ('formation %d angle %d: points %d and %d equal'):format(form, angle, i - 1, j - 1) end
			if j >= 8 and d < 1500 then
				return ('formation %d angle %d: point %d only %d from point %d'):format(form, angle, j - 1, d, i - 1)
			end
		end
	end
	if want_sel8 then
		if sel ~= 9 or #face ~= 9 then return ('want 9 selected, got %s (%d facings)'):format(tostring(sel), #face) end
		for i = 1, 9 do
			if face[i] ~= want[i] then
				return ('formation %d angle %d: facing %d is %d, want %d'):format(form, angle, i - 1, face[i], want[i])
			end
		end
	end
	return nil
end

-- the angle GroupSetTarget gives GetOffsets for a move from the leader to the target (lin 5DDC80 L194-218)
local function moveAngle(lx, ly, tx, ty)
	local dx, dy = tx - lx, ty - ly
	local r = math.floor(math.sqrt(dx * dx + dy * dy))
	local a = math.acos(math.abs(dx) / r)
	if dx < 0 then
		if dy < 0 then a = a + math.pi else a = math.pi - a end
	elseif dy < 0 then
		a = 2 * math.pi - a
	end
	return (trunc(a * 360 / (2 * math.pi)) + 90) % 360
end

local walk = nil   -- {form, ticks, spots, ids, dir}
local forms = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 }
local wi = 0
local dir = 1
local ends = nil
local blocked = 0
local worst8, report = 0, {}

local function startWalk()
	wi = wi + 1
	local form = forms[wi]
	local _, sel, _, _, _, _, _, ids = query(form, 0)
	if sel ~= 9 or #ids ~= 9 then return fail('walk: want 9 selected, got ' .. tostring(sel)) end
	local lx, ly = PSTF_SpritePos(ids[1], 1)
	-- fixed targets A (the leader's start) and B = A + 176 px east, walked in turn
	if not ends then ends = { { lx + 176, ly }, { lx, ly } } end
	local tx, ty = ends[dir][1], ends[dir][2]
	dir = 3 - dir
	local angle = moveAngle(lx, ly, tx, ty)
	local _, _, _, p = query(form, angle)
	local spots = {}
	for i = 1, 9 do
		spots[i] = { tx + trunc(16 * p[i][1] / 1000), ty + trunc(12 * p[i][2] / 1000) }
	end
	if PSTF_GroupMove(tx, ty, form) ~= form then return fail('PSTF_GroupMove unavailable') end
	walk = { form = form, ticks = 0, spots = spots, ids = ids, angle = angle, still = 0 }
end

local function finishWalk()
	local errs, pos = {}, {}
	local worst7 = 0
	for i = 1, 9 do
		local x, y = PSTF_SpritePos(walk.ids[i], 1)
		pos[i] = { x, y }
		errs[i] = math.floor(math.sqrt((x - walk.spots[i][1]) ^ 2 + (y - walk.spots[i][2]) ^ 2))
		if i < 8 and errs[i] > worst7 then worst7 = errs[i] end
	end
	for i = 1, 9 do
		for j = i + 1, 9 do
			if pos[i][1] == pos[j][1] and pos[i][2] == pos[j][2] then
				return fail(('walk formation %d: members %d and %d stand on one spot'):format(walk.form, i - 1, j - 1))
			end
		end
	end
	PSTF_Note(('party8_formation: walk formation %d angle %d: spot errors %s px (8th %d, 9th %d, worst of 7 %d)'):format(
		walk.form, walk.angle, table.concat(errs, ','), errs[8], errs[9], worst7))
	for k = 8, 9 do
	if errs[k] > 48 then
		-- a wall or someone else on the spot: the engine sends it to the nearest open square, as for the 7
		local sx, sy = walk.spots[k][1], walk.spots[k][2]
		local cost, occ = PSTF_WalkCost(sx, sy), PSTF_SearchByte(sx, sy)
		if cost >= 255 or occ ~= 0 then
			PSTF_Note(('party8_formation: walk formation %d: the spot %d,%d of member %d is blocked (cost %d, occupancy %d): %d px off'):format(
				walk.form, sx, sy, k, cost, occ, errs[k]))
			blocked = blocked + 1
		else
			return fail(('walk formation %d: member %d ended %d px from its open spot %d,%d (worst of the other 7: %d)'):format(
			walk.form, k, errs[k], sx, sy, worst7))
		end
	else
		worst8 = math.max(worst8, errs[k])
	end
	end
	walk = nil
	return true
end

local phase = 'points'
function pstfTestTick()
	f = f + 1
	if f == 3 then game:SelectAll() end
	if f < 6 then return end
	if phase == 'points' then
		local n = 0
		for form = 0, 11 do
			for _, angle in ipairs({ 0, 45, 90, 135, 180, 270 }) do
				local why = checkPoints(form, angle, true)
				if why then return fail(why) end
				n = n + 1
			end
		end
		PSTF_Note('party8_formation: points and facings ok for ' .. n .. ' formation/angle pairs')
		phase = 'walk'
		startWalk()
		return
	end
	if phase == 'walk' then
		if not walk then return end
		walk.ticks = walk.ticks + 1
		local moving = false
		for i = 1, 9 do
			local _, _, _, _, _, path = PSTF_SpritePos(walk.ids[i], 1)
			if path == 1 then moving = true end
		end
		if moving then walk.still = 0 else walk.still = walk.still + 1 end
		if walk.ticks > 600 then return fail('walk formation ' .. walk.form .. ': still walking after 600 ticks') end
		if walk.ticks < 10 or walk.still < 15 then return end
		if not finishWalk() then return end
		if wi < #forms then return startWalk() end
		phase = 'small'
		return
	end
	if phase == 'small' then
		PSTF_UnselectAll()
		local n = 0
		for _, form in ipairs({ 1, 3, 5, 7, 9, 11 }) do
			for _, angle in ipairs({ 0, 90 }) do
				local _, sel = query(form, angle)
				if sel >= 9 then return fail('UnselectAll left ' .. tostring(sel) .. ' selected') end
				local why = checkPoints(form, angle, false)
				if why then return fail('small selection: ' .. why) end
				n = n + 1
			end
		end
		-- the options panel switches it while the game runs: off = the engine's rule, our point not asked for
		if PSTF_OptSet then
			local function calls() return tonumber(PSTF_Formation(1, 0):match('calls=(%d+)')) or -1 end
			local c0 = calls()
			if PSTF_OptSet('party.formation8', 0) ~= 1 then return fail('party.formation8 is not live') end
			local c1 = calls()
			PSTF_OptSet('party.formation8', 1)
			local c2 = calls()
			if c1 ~= c0 or c2 ~= c1 + 2 then return fail(('live switch: calls %d -> %d off -> %d on'):format(c0, c1, c2)) end
		end
		local s = PSTF_Formation(1, 0)
		if blocked > 4 then return fail(blocked .. ' of ' .. 2 * #forms .. ' spots of the 8th and 9th were blocked: too few checked') end
		PSTF_Note(('party8_formation: ok (12 formations x 6 angles, %d walks, 8th and 9th within %d px, %d spots blocked, %d small-selection pairs; %s)')
			:format(#forms, worst8, blocked, n, s:match('calls=[%d,]+') or ''))
		pstfTestTick = nil
	end
end
