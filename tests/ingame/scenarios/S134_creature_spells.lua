-- scenario: save=000000126 env=PSTF_FEEDBACK_LOG=1 timeout=2400 list=spells
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S134 (coverage plan G15): every SPL with an ability header that is not a player spell or an innate (53: trap spells
-- SPWI001-010, IGSPARK/IGARM, the BD* restored-content spells, PRAYERB/G, SPWI108A, HOWL, DHELL ...; list from
-- tools/cast_list.py spells, header list=spells) cast once by a hostile creature in its own turn: ForceSpellRES at the
-- Nameless One (Player1), at itself for a self-only header (target 5/7). The Hive thug and every thug that joins cast
-- the next spell at their turn start; party turns are ended at once (party AI off). One line per spell:
--   S134: RES name cast=N ticks=T target=X hp=+-d fx=+-n state=BITS turn=ended|stall
-- cast = the engine's "casts" feedback; fx = effects added on the target by the end of the caster's turn. A spell
-- the engine refuses for a creature shows cast=0 fx=0 hp=0 (vanilla: recorded, not changed). Checks: every cast's
-- turn ends (no stall, lib's turn cap), nothing faults. -Only RES,RES = just these (tools\scenario.ps1 -Only).
local H = 0x180018
local list = {}
local only = {}
for r in (pstfCastOnly or ''):gmatch('[^,%s]+') do only[r:upper()] = true end
for _, s in ipairs(pstfCastList or {}) do if next(only) == nil or only[s[1]] then list[#list + 1] = s end end
if #list == 0 then error('pstfCastList missing or -Only matched nothing') end
S.maxFrames = 60000
S.turnCap = 700
local function hp(id) local _, _, h = PSTF_SpritePos(id, 1) return h or -1 end
local function nfx(id) local n = 0 for _ in string.gmatch(PSTF_Effects(id) or '', ';') do n = n + 1 end return n end
S.steps[10] = function()
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
	S.near(H, 90, 40)
	PSTF_SetHp(H, 3000, 3000)
	PSTF_MakeEnemy(H)
	S.note(#list .. ' spells to cast')
end
local idx, pend, lastCur, ended, results = 1, nil, -2, {start = 0}, {cast = 0, none = 0}
local function finishOne(turn)
	local p = pend
	local s = p.s
	local who = p.who
	local cast = PSTF_Casts(p.caster) - p.casts0
	local line = string.format('S134: %s %s cast=%d ticks=%d caster=%s target=%s hp=%+d fx=%+d state=%X turn=%s', s[1], s[3] ~= '' and s[3] or '-',
		cast, S.frame - p.frame, S.hx(p.caster), S.hx(who), hp(who) - p.hp0, p.fx1 - p.fx0, (PSTF_State(who, 1) or 0) % 4294967296, turn)
	S.note(line)
	results[(cast > 0 or p.fx1 ~= p.fx0 or hp(who) ~= p.hp0) and 'cast' or 'none'] = results[(cast > 0 or p.fx1 ~= p.fx0 or hp(who) ~= p.hp0) and 'cast' or 'none'] + 1
	PSTF_Unapply(who, s[1])
	if who ~= p.caster then PSTF_Unapply(p.caster, s[1]) end
	for i = 0, 7 do local q = PSTF_PartyId(i) if q and q ~= -1 then PSTF_SetHp(q, 400, 400) end end
	pend = nil
	idx = idx + 1
end
S.tick = function(frame, cur)
	if frame < 30 then return end
	if pend and cur == pend.caster then pend.fx1 = nfx(pend.who) end
	if cur ~= lastCur then
		if pend and lastCur == pend.caster then finishOne('ended') end
		lastCur = cur
		ended.start = frame
		if cur ~= -1 and not S.isParty(cur) and idx <= #list and not pend then
			local s = list[idx]
			local self = s[2] == 5 or s[2] == 7
			local who = self and cur or S.tno()
			PSTF_SetHp(cur, 3000, 3000)
			pend = {s = s, caster = cur, who = who, frame = frame, casts0 = PSTF_Casts(cur), hp0 = hp(who), fx0 = nfx(who)}
			pend.fx1 = pend.fx0
			PSTF_EvalAs(cur, string.format('ForceSpellRES("%s",%s)', s[1], self and 'Myself' or 'Player1'), 1)
		end
	end
	if cur ~= -1 and S.isParty(cur) and (frame - ended.start) % 40 == 3 then PSTF_EndTurn() end
	if pend and frame - pend.frame > 650 then finishOne('stall') S.issue('stall: ' .. list[idx - 1][1] .. ' held its caster\'s turn > 650 ticks') end
	if idx > #list and not pend then
		S.note(string.format('%d spells: %d did something (cast/effects/hp), %d nothing', #list, results.cast, results.none))
		return S.finish('creature spells')
	end
	if cur == -1 and frame > 400 and frame % 300 == 0 then  -- the fight ended (a spell killed or charmed): start one again
		PSTF_SetHp(H, 3000, 3000) PSTF_MakeEnemy(H) S.near(H, 90, 40)
	end
end
