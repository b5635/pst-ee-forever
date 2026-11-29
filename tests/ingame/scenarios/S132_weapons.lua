-- scenario: save=000000126 env=PSTF_FEEDBACK_LOG=1 timeout=7200 list=weapons
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S132 (coverage plan G14): every weapon ability (227 melee, 12 ranged, 1 launcher; tools/cast_list.py weapons)
-- used once by a party member on its own turn: GiveItemCreate, XEquipItem into the weapon slot (SLOT_WEAPON 35),
-- Attack(NearestEnemyOf(Myself)). The turn is ended once the action is used and nothing acts for 30 ticks (the
-- attack round with its APR, tbc_apr rules), or after 200 ticks unused. One line per weapon:
--   S132: RES:hN name used=0|1 swings=N ticks=T target=X hp=+-d fx=+-n turn=ended|stall
-- swings = the user's swings that turn (PSTF_TbcAttacks); fx = effects added on the foe (on-hit poison, drain ...).
-- A weapon the user cannot equip (class, a companion's own weapon) shows used=1 with its fists' swing or used=0:
-- recorded (vanilla usability). Checks: no stall, nothing faults.
local H = 0x180018
local list = {}
local only = {}
for r in (pstfCastOnly or ''):gmatch('[^,%s]+') do only[r:upper()] = true end
for _, s in ipairs(pstfItemList or {}) do if next(only) == nil or only[s[1]] then list[#list + 1] = s end end
if #list == 0 then error('pstfItemList missing or -Only matched nothing') end
-- -Only with one ability: every party member uses it once (6 turns: who it is changes what happens, S132 Ice Knife)
if next(only) ~= nil and #list == 1 then for _ = 1, 5 do list[#list + 1] = list[1] end end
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
	S.note(#list .. ' weapon abilities to swing')
end
local idx, pend, lastCur, tstart, prev = 1, nil, -2, 0, nil
local n = {used = 0, unused = 0}
local function finishOne(turn)
	local p = pend
	local s = p.s
	S.note(string.format('S132: %s:h%d %s used=%d swings=%d ticks=%d user=%s target=%s hp=%+d fx=%+d turn=%s', s[1], s[2], s[5] ~= '' and s[5] or '-',
		p.used and 1 or 0, p.swings or 0, S.frame - p.frame, S.hx(p.user), S.hx(p.who), hp(p.who) - p.hp0, p.fx1 - p.fx0, turn))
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
			who = f
			local use = 'Attack(NearestEnemyOf(Myself))'
			-- the last user drops the last item first (DestroyItem is instant: it runs before the give)
			if prev and prev.user == cur then PSTF_EvalAs(cur, 'DestroyItem("' .. prev.res .. '")', 1) end
			PSTF_EvalAs(cur, string.format('GiveItemCreate("%s",Myself,0,0,0)', s[1]), (prev and prev.user == cur) and 0 or 1)
			PSTF_EvalAs(cur, string.format('XEquipItem("%s",Myself,35,TRUE)', s[1]), 0)
			PSTF_EvalAs(cur, use, 0)
			pend = {s = s, user = cur, who = who, frame = frame, sw0 = select(2, PSTF_TbcAttacks()) or 0, hp0 = hp(who), fx0 = nfx(who), used = false, idle = 0}
			pend.fx1 = pend.fx0
		end
	end
	if pend and cur == pend.user then
		local _, _, _, used, acting = PSTF_TbcCurrent()
		if used == 1 or used == true then pend.used = true end
		pend.fx1 = nfx(pend.who)
		local _, sw = PSTF_TbcAttacks()
		if sw then pend.swings = math.max(pend.swings or 0, sw) end
		if pend.used and not (acting == 1 or acting == true) then pend.idle = pend.idle + 1 else pend.idle = 0 end
		if (pend.used and pend.idle >= 30) or (not pend.used and frame - pend.frame >= 200) then PSTF_EndTurn() end
		if frame - pend.frame == 300 then PSTF_Objects(pend.who) end  -- a long turn: what of the user's is still out (log)
		if frame - pend.frame > 900 then S.issue('stall: ' .. pend.s[1] .. ' held the turn > 900 frames') finishOne('stall') PSTF_EndTurn() end  -- the spell hold cap: 300 world ticks (~2 frames each)
	elseif cur ~= -1 and S.isParty(cur) and frame - tstart == 3 then
		PSTF_EndTurn()
	end
	if idx > #list and not pend then
		S.note(string.format('%d weapon abilities: %d used the action, %d not', #list, n.used, n.unused))
		return S.finish('weapons')
	end
	if cur == -1 and frame % 300 == 0 then PSTF_SetHp(H, 3000, 3000) PSTF_MakeEnemy(H) S.near(H, 90, 40) end
end
