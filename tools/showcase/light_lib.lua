-- SPDX-License-Identifier: GPL-2.0-or-later
-- Director helpers for the lighting Shorts (tools\showcase\record_light.ps1 puts bg3_lib.lua, then this file, in
-- front of each clip). All clips play in the all-spells save 000000990: the Hive at night, Ignus in the party.
-- Nothing is clicked: walks and casts go through scripts (PSTF_EvalAs), the camera follows Ignus (PSTF_LockCamera),
-- the look changes through PSTF_LightDebug / PSTF_LightSplit (the wipe, drawn per frame).
-- Env PSTF_TEST_TICK=1, PSTF_TBC_NOFIGHT=1 (real time: spells and walks run at full speed).
L = {}
function L.find(name)
	local i = 0
	for v in PSTF_PartyNames():gmatch('[^,]+') do
		if v:lower():find(name, 1, true) then return PSTF_PartyId(i) end
		i = i + 1
	end
	return nil
end

-- party ids, levels for the casts (PST level-ups wait for the button: set the levels), nobody dies on camera
function L.setup()
	H.step(function()
		L.ignus, L.grace, L.dakkon, L.tno = L.find('ignus'), L.find('grace'), L.find('dakkon') or L.find("dak'kon"), PSTF_PartyId(0)
		if not L.ignus then return H.fail('no Ignus: use the all-spells save 000000990') end
		for _, id in ipairs({L.ignus, L.dakkon, L.tno}) do
			if id then PSTF_EvalAs(id, 'ChangeStat(Myself,LEVEL,20,SET)') end
		end
		if L.grace then PSTF_EvalAs(L.grace, 'ChangeStat(Myself,LEVEL,14,SET)') end
		PSTF_UnselectAll()  -- no selection circles or move markers on camera
		H.ticks[#H.ticks + 1] = function()
			for i = 0, 7 do
				local p = PSTF_PartyId(i)
				if p and p ~= -1 and H.hp(p) > 0 and H.hp(p) < 40 then PSTF_SetHp(p, 90) end
			end
			for _, k in ipairs(L.foes or {}) do if H.hp(k) > 0 and H.hp(k) < 200 then PSTF_SetHp(k, 900, 900) end end
		end
		H.ticks[#H.ticks + 1] = function()  -- where Ignus and the view are, once a second (framing checks)
			if H.frame % 30 ~= 0 then return end
			local x, y = H.pos(L.ignus)
			local vx, vy = PSTF_ViewCenter()
			H.note(string.format('pos ignus %d,%d view %d,%d', x or -1, y or -1, vx or -1, vy or -1))
		end
		H.note(string.format('ignus %X grace %s dakkon %s', L.ignus, tostring(L.grace), tostring(L.dakkon)))
	end)
end

-- ids are read when the step runs: pass a party name key of L ('ignus', 'grace', 'dakkon', 'tno') or an id
function L.id(x) if type(x) == 'string' then return L[x] end return x end

function L.look(mode) H.step(function() PSTF_LightDebug(mode) end) end
-- wipe: `left` mode on the left of the line, the current PSTF_LightDebug mode on the right; the line moves
-- from -> to in ms (fractions of the view width). L.wipeOff() takes it away.
function L.wipe(left, from, to, ms)
	H.step(function() PSTF_LightSplit(to, left, from, ms) H.note(string.format('wipe %d %.2f->%.2f', left, from, to)) end)
	H.waitMs(ms)
end
function L.wipeOff() H.step(function() PSTF_LightSplit(-1) end) end
-- change the whole view from mode a to mode b with a sweep left to right (b comes in from the left)
function L.reveal(a, b, ms)
	H.step(function() PSTF_LightDebug(a) PSTF_LightSplit(0, b, 0, 0) end)
	L.wipe(b, 0, 1, ms)
	H.step(function() PSTF_LightDebug(b) PSTF_LightSplit(-1) end)
end
function L.title(s) H.step(function() H.note('title ' .. s) end) end

function L.follow(who) H.step(function() PSTF_LockCamera(L.id(who)) end) end
function L.walkTo(who, x, y, run)
	H.step(function() PSTF_EvalAs(L.id(who), string.format('%s([%d.%d])', run and 'RunToPoint' or 'MoveToPoint', x, y), 1) end)
end
-- walks the waypoints one after the other, each until arrived (or ms per leg)
function L.walk(who, pts, ms)
	for _, p in ipairs(pts) do
		L.walkTo(who, p[1], p[2])
		H.waitMs(400)
		H.waitUntil(function()
			local id = L.id(who)
			local x, y = H.pos(id)
			return x and math.abs(x - p[1]) + math.abs(y - p[2]) < 40 or H.still(id)
		end, ms or 9000)
	end
end

function L.makeFoes(ids)
	H.step(function()
		L.foes = {}
		for _, k in ipairs(ids) do
			local x = PSTF_SpritePos(k, 1)
			if x and x >= 0 then PSTF_MakeEnemy(k) PSTF_SetHp(k, 900, 900) L.foes[#L.foes + 1] = k end
		end
		H.note(#L.foes .. ' foes')
	end)
end
-- caster ('ignus' ...) casts spell number at the creature and the step waits until the engine said "casts" (+ hold ms)
function L.cast(caster, spell, target, hold)
	local before
	H.step(function()
		local who = L.id(caster)
		before = PSTF_Casts(who)
		PSTF_EvalAs(who, string.format('SpellNoDec(%s,%d)', target or 'NearestEnemyOf(Myself)', spell), 1)
		H.note(string.format('cast %d by %X', spell, who))
	end)
	H.waitUntil(function() return PSTF_Casts(L.id(caster)) > before end, 12000)
	H.step(function() H.note(string.format('cast %d landed', spell)) end)
	H.waitMs(hold or 2500)
end
