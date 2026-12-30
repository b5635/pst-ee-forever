-- SPDX-License-Identifier: GPL-2.0-or-later
-- Every player spell cast out of a fight: which names show over the creatures, and which icons they get. Needs spell_list.lua in front:
--   tools\status_audit.ps1            (runs this, then python -I tools/status_audit.py)
-- A spell on one ally is cast twice, at the caster and at Morte. Lines: "status_audit: BEGIN RES at", "... icon ID RES rN kind",
-- "... effect ID op:left" (a timed effect that came with the spell), "... END RES cast|nocast".
local f, at, i, phase, me, jobs, cur = 0, 0, 1, 'start', {}, {}, nil
local only = pstfAuditOnly
local paused = 0  -- pstfAuditPause = true: the game is paused for a moment on every other tick after a cast (each pause takes a tick off the clock)
local PRES = {}
for _, op in ipairs({7, 8, 9, 50, 51, 52, 61, 138, 140, 141, 174, 215, 347, 353, 369, 370, 371, 372, 373}) do PRES[op] = true end
local FOE = 0x180018
local function note(m) PSTF_Note('status_audit: ' .. m) end
local function slotOf(name)
	local n = 0
	for v in PSTF_PartyNames():gmatch('[^,]+') do if v == name then return n end n = n + 1 end
	return -1
end
local function hp(id) local _, _, h = PSTF_SpritePos(id, 1) return h or -1 end
local function rig(id)
	local first = 1
	for _, st in ipairs({'SAVEVSDEATH', 'SAVEVSWANDS', 'SAVEVSPOLY', 'SAVEVSBREATH', 'SAVEVSSPELL'}) do
		PSTF_EvalAs(id, 'ChangeStat(Myself,' .. st .. ',30,SET)', first)
		first = 0
	end
	PSTF_EvalAs(id, 'ChangeStat(Myself,RESISTMAGIC,0,SET)', 0)
	PSTF_SetHp(id, 1000, 1000)
end
local function near()
	local x, y = PSTF_SpritePos(me.tno, 1)
	local _, list = PSTF_Actors(450)  -- logs a line each: once a cast
	local out, have, others = {}, {}, {}
	local function add(id) if id and id ~= -1 and not have[id] and #out < 14 then have[id] = true out[#out + 1] = id end end
	for k = 0, 7 do add(PSTF_PartyId(k)) end
	add(FOE)
	for id, ax, ay in (list or ''):gmatch('(%-?%d+),(%-?%d+),(%-?%d+)') do
		others[#others + 1] = {tonumber(id), (ax - x) ^ 2 + (ay - y) ^ 2}
	end
	table.sort(others, function(a, b) return a[2] < b[2] end)
	for _, o in ipairs(others) do add(o[1]) end
	return out
end
local function icons(id)
	local t, _, l = {}, PSTF_Status(id, 1)
	for r, n, k in (l or ''):gmatch('([%w_%-#]+) %S+ %S+ r(%d+) (%a+)') do t[r] = 'r' .. n .. ' ' .. k end
	return t
end
local function effects(id)
	local t = {}
	for op, ty, left in (PSTF_Effects(id) or ''):gmatch('(%d+):(%d+):(%-?%d+)') do
		if ty == '4096' and not PRES[tonumber(op)] and tonumber(left) >= 25 then t[op] = math.max(t[op] or 0, tonumber(left)) end
	end
	return t
end
local function look(first)
	for _, id in ipairs(cur.ids) do
		local s = cur.seen[id]
		if not s then s = {ic = icons(id), fx = effects(id)} cur.seen[id] = s  -- what it had before is no news
		elseif not first then
			for r, v in pairs(icons(id)) do if not s.ic[r] then s.ic[r] = v note(string.format('icon %X %s %s', id, r, v)) end end
			for op, l in pairs(effects(id)) do if not s.fx[op] then s.fx[op] = l note(string.format('effect %X %s:%d', id, op, l)) end end
		end
	end
end
local function setup()
	me.tno, me.grace, me.morte = PSTF_PartyId(0), PSTF_PartyId(slotOf('Grace')), PSTF_PartyId(slotOf('Morte'))
	if game and game:GetPartyAI() then game:ToggleAI() end
	for _, st in ipairs({'LEVEL', 'LEVEL2', 'LEVEL3'}) do C:Eval('ChangeStat(Myself,' .. st .. ',20,SET)', 0) end
	C:Eval('ChangeStat(Myself,LEVEL,14,SET)', slotOf('Grace'))
	local x, y = PSTF_SpritePos(me.tno, 1)
	PSTF_EvalAs(FOE, string.format('JumpToPoint([%d.%d])', x + 70, y), 1)
	local add = function(res, id, name, who, target, on) if not only or only:find(res, 1, true) then jobs[#jobs + 1] = {res = res, id = id, name = name, who = who, target = target, on = on} end end
	for _, s in ipairs(pstfSpellList) do
		local who = s[1]:sub(1, 4) == 'SPWI' and me.tno or me.grace
		if s[5] == 1 or s[1] == 'SPWI108' then add(s[1], s[2], s[3], who, 'NearestEnemyOf(Myself)', 'foe')
		else
			add(s[1], s[2], s[3], who, 'Myself', 'self')
			if s[6] == 1 then add(s[1], s[2], s[3], who, '"Morte"', 'Morte') end
		end
	end
	add('SPIN101', 3101, 'Litany of Curses', me.morte, 'NearestEnemyOf(Myself)', 'foe')
	add('SPIN107', 3107, 'Kiss', me.grace, 'NearestEnemyOf(Myself)', 'foe')
end
function pstfDlgTest()  -- env PSTF_DLG_TEST=1: every main-loop iteration, paused too
	if paused > 0 then
		paused = paused + 1
		if paused > 3 then paused = 0 worldScreen:TogglePauseGame(true) end
	end
end
function pstfTestTick()
	f = f + 1
	local now = PSTF_WorldTicks()
	if phase == 'start' then
		if f == 10 then setup() end
		if f == 60 then PSTF_MakeEnemy(FOE) rig(FOE) note(#jobs .. ' casts') end
		if f == 120 then phase = 'next' end
		return
	end
	for k = 0, 7 do local p = PSTF_PartyId(k) if p and p ~= -1 and hp(p) < 60 then PSTF_SetHp(p, 80) end end
	if phase == 'next' then
		cur = jobs[i]
		if not cur then note('ok') pstfTestTick = nil return end
		if hp(FOE) <= 0 then
			FOE = PSTF_MakeEnemyNearest()
			if not FOE or FOE == -1 then PSTF_Note('TEST FAIL: status_audit: no foe left') pstfTestTick = nil return end
			rig(FOE)
		elseif hp(FOE) < 600 then PSTF_SetHp(FOE, 1000, 1000) end
		if cur.on == 'foe' then
			local x, y = PSTF_SpritePos(FOE, 1)
			PSTF_EvalAs(cur.who, string.format('JumpToPoint([%d.%d])', x - 60, y), 1)
		end
		at, phase = now, 'cast'
	elseif phase == 'cast' and now - at >= 6 then
		cur.seen, cur.ids = {}, near()
		look(true)
		note('BEGIN ' .. cur.res .. ' ' .. cur.on .. ' ' .. cur.name)
		cur.casts, cur.done = PSTF_Casts(cur.who), nil
		PSTF_EvalAs(cur.who, 'SpellNoDec(' .. cur.target .. ',' .. cur.id .. ')', 1)
		at, phase = now, 'watch'
	elseif phase == 'watch' then
		if not cur.done and PSTF_Casts(cur.who) > cur.casts then cur.done = now end
		if pstfAuditPause and cur.done and now - cur.done < 40 and f % 4 == 0 then paused = 1 worldScreen:TogglePauseGame(true) end
		if f % 6 == 0 then look() end
		if (cur.done and now - cur.done >= 85) or (not cur.done and now - at >= 240) then
			note('END ' .. cur.res .. ' ' .. (cur.done and 'cast' or 'nocast'))
			for id in pairs(cur.seen) do PSTF_Unapply(id, cur.res) end
			i, at, phase = i + 1, now, 'rest'
		end
	elseif phase == 'rest' and now - at >= 12 then phase = 'next' end
end
