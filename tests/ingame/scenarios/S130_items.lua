-- scenario: save=000000126 env=PSTF_FEEDBACK_LOG=1 timeout=7200 list=items
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S130 (coverage plan G14): every magic item ability (463: potions, charms, scrolls, wands, eyes, teeth; list from
-- tools/cast_list.py items) used once by a party member on its own turn in a fight. Each party turn takes the next
-- ability: GiveItemCreate, then UseItem at the target (header target 5/7 = itself, 1 = the foe), UseItemPoint at the
-- foe's feet for area abilities (target 4) and for second abilities (UseItemPoint takes the ability number). The
-- turn is ended as a player would (End Turn) once the action is used and nothing acts for 30 ticks, or after 200
-- ticks unused. One line per ability:
--   S130: RES:hN name used=0|1 ticks=T target=X hp=+-d fx=+-n turn=ended|stall
-- used = the turn's action was spent (the use is the action, G12); a use the engine refuses (class, usability,
-- a quest item with no real ability) shows used=0 fx=0 (vanilla: recorded). Checks: no stall, nothing faults.
local H = 0x180018
local list = {}
local only = {}
for r in (pstfCastOnly or ''):gmatch('[^,%s]+') do only[r:upper()] = true end
for _, s in ipairs(pstfItemList or {}) do if next(only) == nil or only[s[1]] then list[#list + 1] = s end end
if #list == 0 then error('pstfItemList missing or -Only matched nothing') end
S.maxFrames = 400000
S.turnCap = 700
S.roundCap = 100000
local function hp(id) local _, _, h = PSTF_SpritePos(id, 1) return h or -1 end
local function nfx(id) local n = 0 for _ in string.gmatch(PSTF_Effects(id) or '', ';') do n = n + 1 end return n end
local function healParty() for i = 0, 7 do local q = PSTF_PartyId(i) if q and q ~= -1 and hp(q) < 300 then PSTF_SetHp(q, 400, 400) end end end
S.steps[10] = function()
	healParty()
	S.near(H, 90, 40)
	PSTF_SetHp(H, 3000, 3000)
	PSTF_MakeEnemy(H)
	S.note(#list .. ' item abilities to use')
end
local idx, pend, lastCur, tstart, prev = 1, nil, -2, 0, nil
local n = {used = 0, unused = 0}
local function finishOne(turn)
	local p = pend
	local s = p.s
	S.note(string.format('S130: %s:h%d %s used=%d ticks=%d user=%s target=%s hp=%+d fx=%+d turn=%s', s[1], s[2], s[5] ~= '' and s[5] or '-',
		p.used and 1 or 0, S.frame - p.frame, S.hx(p.user), S.hx(p.who), hp(p.who) - p.hp0, p.fx1 - p.fx0, turn))
	n[p.used and 'used' or 'unused'] = n[p.used and 'used' or 'unused'] + 1
	PSTF_Unapply(p.who, s[1])
	if p.who ~= p.user then PSTF_Unapply(p.user, s[1]) end
	prev = {res = s[1], user = p.user}
	pend = nil
	idx = idx + 1
end
local function foe()
	if hp(H) > 0 then return H end
	for i = 1, 30 do local id = PSTF_FightId(i) if id == -1 then break end if not S.isParty(id) and hp(id) > 0 then return id end end
	return H
end
S.tick = function(frame, cur)
	if frame < 30 then return end
	if cur ~= lastCur then
		if pend and lastCur == pend.user then finishOne('ended') end
		lastCur, tstart = cur, frame
		if cur ~= -1 and S.isParty(cur) then
			if idx > #list then PSTF_EndTurn() return end
			healParty()
			PSTF_SetHp(H, 3000, 3000)
			local s = list[idx]
			local f = foe()
			local self = s[3] == 5 or s[3] == 7
			local who = self and cur or f
			local fx, fy = S.pos(f)
			local use
			if s[3] == 4 or s[2] > 0 then use = string.format('UseItemPoint("%s",[%d.%d],%d)', s[1], fx, fy, s[2])
			else use = string.format('UseItem("%s",%s)', s[1], self and 'Myself' or 'NearestEnemyOf(Myself)') end
			-- the last user drops the last item first (DestroyItem is instant: it runs before the give)
			if prev and prev.user == cur then PSTF_EvalAs(cur, 'DestroyItem("' .. prev.res .. '")', 1) end
			PSTF_EvalAs(cur, string.format('GiveItemCreate("%s",Myself,0,0,0)', s[1]), (prev and prev.user == cur) and 0 or 1)
			PSTF_EvalAs(cur, use, 0)
			pend = {s = s, user = cur, who = who, frame = frame, hp0 = hp(who), fx0 = nfx(who), used = false, idle = 0}
			pend.fx1 = pend.fx0
		end
	end
	if pend and cur == pend.user then
		local _, _, _, used, acting = PSTF_TbcCurrent()
		if used == 1 or used == true then pend.used = true end
		pend.fx1 = nfx(pend.who)
		if pend.used and not (acting == 1 or acting == true) then pend.idle = pend.idle + 1 else pend.idle = 0 end
		if (pend.used and pend.idle >= 30) or (not pend.used and frame - pend.frame >= 200) then PSTF_EndTurn() end
		if frame - pend.frame > 650 then S.issue('stall: ' .. pend.s[1] .. ' held the turn > 650 ticks') finishOne('stall') PSTF_EndTurn() end
	elseif cur ~= -1 and S.isParty(cur) and frame - tstart == 3 then
		PSTF_EndTurn()
	end
	if idx > #list and not pend then
		S.note(string.format('%d item abilities: %d used the action, %d not', #list, n.used, n.unused))
		return S.finish('items')
	end
	if cur == -1 and frame % 300 == 0 then PSTF_SetHp(H, 3000, 3000) PSTF_MakeEnemy(H) S.near(H, 90, 40) end
end
