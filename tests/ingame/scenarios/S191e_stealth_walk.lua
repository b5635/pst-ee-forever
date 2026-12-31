-- scenario: save=000000990 timeout=200
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S191e: whoever is in stealth provokes no attack of opportunity.
--   1. Annah, hidden, beside a thug: the move preview does not warn, she walks out of its reach and nobody swings at her;
--   2. the check that the place would provoke: a party member who is not hidden gets the warning there, and the swing.
local foe = 0x180018
S.maxFrames = 4000
local foeTurns, foeSeen = 0, 0
local annah, other, step, at, ai_on, aoo0, x0, y0 = -1, -1, 'annah', nil, false, 0, 0, 0
local function hidden(id) return bit32.band(PSTF_State(id, 1) or 0, 0x400010) ~= 0 end
local function done(why)
	if ai_on then game:ToggleAI() end
	return S.finish(why)
end
local function reactions() local i = 0 for v in PSTF_MoveStats():gmatch('%d+') do i = i + 1 if i == 9 then return tonumber(v) end end return 0 end
-- a point 130 px from the thug's far side
local function away(id)
	local ax, ay = PSTF_SpritePos(id, 1)
	local bx, by = PSTF_SpritePos(foe, 1)
	local dx, dy = ax - bx, ay - by
	local len = math.max(1, math.sqrt(dx * dx + dy * dy))
	return math.floor(ax + dx / len * 130), math.floor(ay + dy / len * 100)
end
local function beside(id)
	local x, y = PSTF_SpritePos(foe, 1)
	PSTF_EvalAs(id, string.format('JumpToPoint([%d.%d])', x - 34, y + (id == annah and 0 or 6)), 1)
end
S.steps[3] = function()
	annah = S.find('Annah')
	other = PSTF_PartyId(0)
	if annah == -1 then return S.fail('no Annah') end
	if game and game:GetPartyAI() then game:ToggleAI() ai_on = true end
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
	PSTF_EvalAs(annah, 'ChangeStat(Myself,STEALTH,200,SET)', 1)
	PSTF_SharedTurns(0)
end
S.steps[8] = function() PSTF_SetHp(foe, 3000, 3000) S.near(foe, 60, 20) end
S.steps[20] = function() PSTF_MakeEnemy(foe) end
S.tick = function(frame, cur)
	if frame < 21 or annah == -1 or not cur or cur == -1 then return end
	local who = step == 'annah' and annah or other
	if cur ~= who then
		if cur == foe then foeTurns = foeTurns + 1 end
		if S.isParty(cur) and frame % 5 == 0 then PSTF_EndTurn() end
		at = nil
		return
	end
	if not at then
		if step == 'other' and foeTurns == foeSeen then if frame % 5 == 0 then PSTF_EndTurn() end return end  -- its one reaction may be used up
		at = frame
		if who == annah and not hidden(annah) then return done('she is not hidden (a natural 100): roll again') end
		S.note(string.format('%s: modal %d, hidden %s', step, PSTF_Modal(who), tostring(hidden(who))))
		beside(who)
		return
	end
	local t = frame - at
	if t == 10 then
		x0, y0 = PSTF_SpritePos(who, 1)
		PSTF_PreviewAt(away(who))
	elseif t == 40 then
		local warned = pstfTbc.aoo == true
		S.note(string.format('%s: preview %d ft, warned %s, modal %d', step, pstfTbc.pathFt or 0, tostring(warned), PSTF_Modal(who)))
		if (pstfTbc.pathFt or 0) <= 0 then S.issue(step .. ': no move preview') end
		if warned ~= (who == other) then S.issue(step .. (warned and ': warned while hidden' or ': no warning, the test proves nothing')) end
		local x, y = away(who)
		PSTF_PreviewAt(-1, -1)
		aoo0 = reactions()
		PSTF_EvalAs(who, string.format('MoveToPoint([%d.%d])', x, y), 1)
	elseif t == 160 then
		local x, y = PSTF_SpritePos(who, 1)
		local n, px = reactions() - aoo0, math.sqrt((x - x0) ^ 2 + (y - y0) ^ 2)
		S.note(string.format('%s: walked %d px, %d attack(s) of opportunity, hidden %s', step, px, n, tostring(hidden(who))))
		if px < 60 then S.issue(step .. ' did not walk off') end
		if who == annah and n ~= 0 then S.issue('an attack of opportunity on the hidden Annah') end
		if who == annah and not hidden(annah) then S.issue('the walk showed her') end
		if who == other and n == 0 then S.issue('none on the one who is not hidden either: the test proves nothing') end
		if who == other then return done('stealth and attacks of opportunity') end
		step, at, foeSeen = 'other', nil, foeTurns
		PSTF_EndTurn()
	end
end
