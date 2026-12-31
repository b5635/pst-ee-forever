-- scenario: save=000000990 timeout=300
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S191d ([gameplay] rogue_stealth, turn-based): Annah starts a fight hidden and her player thinks for a long time. The engine
-- counts the 3 rounds to the next stealth roll in ticks of her own AI, so it used to roll again every 15 seconds of one turn.
--   1. 800 ticks (over 50 seconds) of her first turn: no new roll, still hidden;
--   2. the same in her second turn, so nothing piles up from turn to turn.
local foe, WAIT = 0x180018, 800
S.maxFrames = 6000
local annah, turns, t0, rolls0, ai_on = -1, 0, nil, 0, false
local function rolls() local _, good, bad = PSTF_SaveBanner() return good + bad end
local function hidden(id) return bit32.band(PSTF_State(id, 1) or 0, 0x400010) ~= 0 end
local function done(why)
	if ai_on then game:ToggleAI() end
	return S.finish(why)
end
S.steps[3] = function()
	annah = S.find('Annah')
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
	local changed = S.trackTurns(cur, frame)
	if changed and cur == annah then
		turns = turns + 1
		if not hidden(annah) then return done('she is not hidden (a natural 100): roll again') end
		t0, rolls0 = frame, rolls()
	end
	if cur ~= annah then
		if S.isParty(cur) then PSTF_EndTurn() end
		return
	end
	if t0 and frame == t0 + WAIT then
		local n = rolls() - rolls0
		S.note(string.format('Annah turn %d: %d ticks, %d new stealth roll(s), modal %d, hidden %s', turns, WAIT, n, PSTF_Modal(annah),
			tostring(hidden(annah))))
		if n ~= 0 then S.issue(n .. ' stealth rolls inside one turn') end
		if not hidden(annah) then S.issue('she is seen, and nobody did anything') end
		if turns == 2 or not hidden(annah) then return done('a long turn in stealth') end
		PSTF_EndTurn()
	end
end
