-- scenario: save=000000126 env= timeout=5400 list=wear
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S131 (coverage plan G14): equipped effects (timing 2) of every wearable item (151 rings, tattoos, lenses, eyes,
-- earrings, bracelets/charms, body armour; tools/cast_list.py wear) equipped and taken off on a party turn in a fight.
-- Each party turn takes the next item: GiveItemCreate, XEquipItem into its slot (SLOTS.IDS), 25 ticks, the derived
-- stats are read, XEquipItem off, 25 ticks, read again, DestroyItem, End Turn. One line per item:
--   S131: RES slot=N name on=<stat deltas> off=<deltas left> used=0|1
-- Checks: the stats change at once (the equipped effects apply in the turn, not at a round boundary) and go back
-- when it comes off (off = '-'); used = whether the equip spent the turn's action (vanilla: an equip costs no time;
-- recorded); nothing faults, no stall. An item the user cannot wear (class, a companion's own) shows on='-'.
local H = 0x180018
local list = {}
local only = {}
for r in (pstfCastOnly or ''):gmatch('[^,%s]+') do only[r:upper()] = true end
for _, s in ipairs(pstfItemList or {}) do if next(only) == nil or only[s[1]] then list[#list + 1] = s end end
if #list == 0 then error('pstfItemList missing or -Only matched nothing') end
S.maxFrames = 400000
S.turnCap = 700
S.roundCap = 100000
local kStats = {1, 2, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 24, 32, 36, 37, 38, 39, 40, 41, 42, 50, 51, 52, 73, 117, 145, 146, 151}
local function snap(id)
	local v = {}
	for x in (PSTF_Stat(id, (table.unpack or unpack)(kStats)) or ''):gmatch('-?%d+') do v[#v + 1] = tonumber(x) end
	return v
end
local function delta(a, b)
	local out = {}
	for i, st in ipairs(kStats) do if a[i] and b[i] and a[i] ~= b[i] then out[#out + 1] = st .. ':' .. string.format('%+d', b[i] - a[i]) end end
	return #out > 0 and table.concat(out, ',') or '-'
end
local function hp(id) local _, _, h = PSTF_SpritePos(id, 1) return h or -1 end
S.steps[10] = function()
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
	S.near(H, 90, 40)
	PSTF_SetHp(H, 3000, 3000)
	PSTF_MakeEnemy(H)
	S.note(#list .. ' wearable items')
end
local idx, pend, lastCur, tstart = 1, nil, -2, 0
local changed, none = 0, 0
S.tick = function(frame, cur)
	if frame < 30 then return end
	if cur ~= lastCur then
		if pend and lastCur == pend.user then S.issue(pend.s[1] .. ': the turn ended before the item came off') pend = nil idx = idx + 1 end
		lastCur, tstart = cur, frame
		if cur ~= -1 and S.isParty(cur) then
			if idx > #list then PSTF_EndTurn() return end
			for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 and hp(p) < 200 then PSTF_SetHp(p, 400, 400) end end
			PSTF_SetHp(H, 3000, 3000)
			local s = list[idx]
			-- the base is read 5 ticks into the turn: the turn start's effect step (a knock-down's AC ending, S131
			-- first run: EMBCHRM 'AC +4' on and off) lands in the derived stats a tick or two later
			pend = {s = s, user = cur, frame = frame, phase = 'wait', used = false}
		end
	end
	if pend and cur == pend.user then
		local _, _, _, used = PSTF_TbcCurrent()
		if used == 1 or used == true then pend.used = true end
		local p = pend
		if p.phase == 'wait' and frame - p.frame >= 5 then
			p.base, p.phase, p.frame = snap(cur), 'on', frame
			p.fx0 = PSTF_Effects(cur)
			PSTF_EvalAs(cur, string.format('GiveItemCreate("%s",Myself,0,0,0)', p.s[1]), 1)
			PSTF_EvalAs(cur, string.format('XEquipItem("%s",Myself,%d,TRUE)', p.s[1], p.s[2]), 0)
		elseif p.phase == 'on' and frame - p.frame >= 25 then
			p.on = delta(p.base, snap(cur))
			PSTF_EvalAs(cur, string.format('XEquipItem("%s",Myself,%d,FALSE)', p.s[1], p.s[2]), 1)
			p.phase, p.t = 'off', frame
		elseif p.phase == 'off' and frame - p.t >= 25 then
			p.off = delta(p.base, snap(cur))
			PSTF_EvalAs(cur, string.format('DestroyItem("%s")', p.s[1]), 1)
			S.note(string.format('S131: %s slot=%d %s on=%s off=%s used=%d', p.s[1], p.s[2], p.s[5] ~= '' and p.s[5] or '-', p.on, p.off, p.used and 1 or 0))
			if p.on ~= '-' then changed = changed + 1 else none = none + 1 end
			if p.on ~= '-' and p.off ~= '-' then
				-- XEquipItem into a slot already in use takes the worn item off, and it does not come back: its own
				-- equipped (timing 2) effects are gone after (S131: Annah's ring under Adahn's Ring, AC +1). Not the
				-- item under test; recorded as displaced.
				local fx1 = PSTF_Effects(cur)
				local function worn(t) local n = 0 for _ in tostring(t):gmatch(':2:') do n = n + 1 end return n end
				S.note(p.s[1] .. ': effects before ' .. tostring(p.fx0) .. ' | after ' .. tostring(fx1) .. ' | state ' .. S.hx(PSTF_State(cur, 1)))
				if worn(fx1) < worn(p.fx0) then
					S.note(string.format('%s: displaced the item worn in slot %d (%d equipped effects before, %d after): %s left', p.s[1], p.s[2], worn(p.fx0), worn(fx1), p.off))
				else
					S.issue(p.s[1] .. ': stats did not go back when it came off (' .. p.off .. ')')
				end
			end
			pend = nil
			idx = idx + 1
			PSTF_EndTurn()
		end
	elseif cur ~= -1 and S.isParty(cur) and frame - tstart == 3 then
		PSTF_EndTurn()
	end
	if idx > #list and not pend then
		S.note(string.format('%d wearables: %d changed a stat at once, %d changed none of the read stats', #list, changed, none))
		return S.finish('equip')
	end
	if cur == -1 and frame % 300 == 0 then PSTF_SetHp(H, 3000, 3000) PSTF_MakeEnemy(H) S.near(H, 90, 40) end
end
