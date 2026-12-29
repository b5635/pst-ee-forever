-- scenario: save=000700073 env=PSTF_TBC_NOFIGHT=1 timeout=400
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S189b: the real-time run of S189 (no turn-based fight). The ghouls hit with a chance of 100 %; the first party member who fails
-- the save vs death is paralyzed for 30 s (450 ticks). Then the option goes off and no further ghoul hit is counted.
local on = PSTF_GhoulTouch(-1, 100)
S.maxFrames = 6000
local who, from, off, seen0 = nil, nil, nil, 0
local function held(id) return PSTF_HasEffect(id, 109, 1) > 0 end  -- ticks left, -1 = none
S.steps[8] = function()
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
	local g = S.find('Ghoul')
	if g == -1 then return S.fail('no ghoul') end
	S.near(g, 60, 0)
	PSTF_SetHp(g, 3000, 3000)
	S.ghoul = g
end
S.steps[20] = function() PSTF_MakeEnemy(S.ghoul) end
S.tick = function(frame)
	if on ~= 1 then return S.fail('gameplay.ghoul_paralysis is off') end
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 and not who and held(p) then who, from = p, frame end end
	if who and from == frame then
		PSTF_GhoulTouch(-1, 0)
		S.note(string.format('%s is paralyzed at tick %d', S.hx(who), frame))
	elseif who and not off and not held(who) then
		local t = frame - from
		S.note(string.format('%s was paralyzed for %d ticks (%.1f s)', S.hx(who), t, t / 15))
		if math.abs(t - 450) > 10 then S.issue('not 30 seconds') end
		off = frame
		PSTF_GhoulTouch(0)
		seen0 = select(3, PSTF_GhoulTouch())
	elseif off and frame - off > 300 then
		local seen = select(3, PSTF_GhoulTouch())
		if seen ~= seen0 then S.issue('switched off, but ghoul hits still count') end
		PSTF_GhoulTouch(1, 25)
		return S.finish('real-time ghoul touch')
	end
	if frame == S.maxFrames - 60 and not off then S.issue(who and 'still paralyzed' or 'nobody was paralyzed') end
end
