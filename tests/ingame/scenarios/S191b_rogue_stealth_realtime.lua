-- scenario: save=000000990 env=PSTF_TBC_NOFIGHT=1 timeout=300
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S191 ([gameplay] rogue_stealth, turn-based): a thug turns hostile beside the party, stealth 200 for Annah (fighter-thief), so
-- only a natural 100 fails (then: "roll again", the scenario says so and is no ISSUE).
--   1. as the fight opens she tries once and is hidden: modal state 3, STATE_INVISIBLE; nobody else tries;
--   2. she passes three turns of her own hidden, and the thug never picks her while she is; every roll shows its banner;
--   2b. on her fourth turn the 3 rounds are up: one new roll, a few ticks in (it may fail: then she is seen);
--   3. then she attacks: visible again, and the blow is noted (a backstab when it hits from behind: the engine's rule).
-- S191b = the same start in real time (PSTF_TBC_NOFIGHT). Toggle check: tools\with_ini.ps1 -Set 'gameplay.rogue_stealth=0'
-- must fail it.
local foe, real = 0x180018, S.id == 'S191b'
S.maxFrames = 6000
local annah, turns, fights0, tries0, hidden0, attacked, started, shown, ai_on = -1, 0, 0, 0, 0, nil, nil, nil, false
local rolls0, rollAt = 0, nil
local function rolls() local _, good, bad = PSTF_SaveBanner() return good + bad end
local function hidden(id) return bit32.band(PSTF_State(id, 1) or 0, 0x400010) ~= 0 end
local function look() return string.format('modal %d, state %X', PSTF_Modal(annah), PSTF_State(annah, 1) or 0) end
local function done(why)
	if ai_on then game:ToggleAI() end
	return S.finish(why)
end
S.steps[3] = function()
	annah = S.find('Annah')
	if annah == -1 then return S.fail('no Annah') end
	if game and game:GetPartyAI() then game:ToggleAI() ai_on = true end
	local on
	on, fights0, tries0, hidden0 = PSTF_RogueStealth()
	if on ~= 1 then return S.fail('gameplay.rogue_stealth is off') end
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
	PSTF_EvalAs(annah, 'ChangeStat(Myself,STEALTH,200,SET)', 1)
end
S.steps[8] = function() PSTF_SetHp(foe, 3000, 3000) S.near(foe, 60, 20) end
S.steps[20] = function()
	rolls0 = rolls()
	if hidden(annah) then S.issue('Annah is hidden before the fight') end
	PSTF_MakeEnemy(foe)
end
S.tick = function(frame, cur)
	if frame < 21 or annah == -1 then return end
	local changed = S.trackTurns(cur, frame)
	if not started then
		local _, fights, tries, hid = PSTF_RogueStealth()
		if fights == fights0 then
			if frame > 900 then S.fail('no fight started') end
			return
		end
		started = frame
		S.note(string.format('the fight starts at %d: %d tried, %d hid; %s', frame, tries - tries0, hid - hidden0, look()))
		if tries - tries0 ~= 1 then S.issue('one rogue in the party, ' .. (tries - tries0) .. ' tries') end
		if hid == hidden0 then return done('a natural 100: roll again') end
		return
	end
	if frame == started + 6 and rolls() ~= rolls0 + 1 then S.issue('no banner for the roll: ' .. rolls() - rolls0) end
	if frame == started + 6 and not hidden(annah) then S.issue('she hid, but is not invisible: ' .. look()) end
	if hidden(annah) and frame > started + 6 then
		local _, target = PSTF_Side(foe, 1)
		if target == annah then S.issue('the thug targets the hidden Annah') end
	end
	if select(2, PSTF_RogueStealth()) > fights0 + 1 then return S.fail('it counted a second start of the same fight') end
	if real then
		if frame == started + 150 then
			S.note('150 ticks on: ' .. look())
			PSTF_EvalAs(annah, 'Attack(NearestEnemyOf(Myself))', 1)
			attacked = frame
		end
	elseif cur ~= -1 then
		if changed and cur == annah then
			turns = turns + 1
			S.note(string.format('Annah turn %d: %s', turns, look()))
			if turns <= 3 and not hidden(annah) then S.issue('visible again on her turn ' .. turns) end
			if turns == 4 then rollAt = frame + 12 rolls0 = rolls() else PSTF_EndTurn() end
		elseif S.isParty(cur) and cur ~= annah then PSTF_EndTurn()
		elseif rollAt and frame == rollAt then
			S.note(string.format('her 3 rounds are up: %d new roll(s), %s', rolls() - rolls0, look()))
			if rolls() ~= rolls0 + 1 then S.issue('the stealth roll after 3 rounds: ' .. rolls() - rolls0 .. ' times') end
			if not hidden(annah) then return done('the second roll failed') end
			PSTF_EvalAs(annah, 'Attack(NearestEnemyOf(Myself))', 1)
			attacked = frame
		end
	end
	if attacked and not shown and not hidden(annah) then
		shown = frame
		S.note(string.format('her attack shows her after %d ticks: %s', frame - attacked, look()))
	end
	if shown then
		if frame < shown + 40 then return end
		S.note('the thug lost ' .. (3000 - (select(3, PSTF_SpritePos(foe, 1)) or 0)) .. ' hit points so far')
		return done('rogues start hidden')
	end
	if attacked and frame > attacked + 600 then S.issue('still hidden 600 ticks after the attack order') return done('no attack') end
end
