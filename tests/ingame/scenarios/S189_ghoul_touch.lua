-- scenario: save=000700073 env=PSTF_TBC_AUTOPARTY=1 timeout=600
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S189 ([gameplay] ghoul_paralysis): the Drowned Nations ghouls of S33 with a chance of 100 %, so every hit asks for the save vs
-- death. The first party member who fails it is paralyzed (op109); no more touches from then on (chance 0), and it must lose
-- exactly 1 of its own turns (5 s), then be free. Toggle check: tools\with_ini.ps1 -Set 'gameplay.ghoul_paralysis=0' must fail it.
local on = PSTF_GhoulTouch(-1, 100)
S.brawl{name = 'Ghoul', provoke = false, partyHp = true, maxFrames = 9000}
local inner, who, lost, mine, last = S.tick, nil, 0, false, -1
local function held(id) return PSTF_HasEffect(id, 109, 1) > 0 end  -- ticks left, -1 = none
S.tick = function(frame, cur, started)
	if on ~= 1 then return S.fail('gameplay.ghoul_paralysis is off') end
	if not who then
		for i = 0, 7 do
			local p = PSTF_PartyId(i)
			if p and p ~= -1 and held(p) then
				who = p
				PSTF_GhoulTouch(-1, 0)
				local _, _, seen, asked = PSTF_GhoulTouch()
				S.note(string.format('%s is paralyzed at tick %d (%d ghoul hits, %d saves): %s', S.hx(p), frame, seen, asked, tostring(PSTF_Conditions(p))))
				break
			end
		end
		if frame == S.maxFrames - 60 then S.issue('nobody was paralyzed') end
	elseif cur ~= last then
		if last == who and mine then  -- the turn that just ended began after the touch
			if held(who) then lost = lost + 1 else
				PSTF_GhoulTouch(-1, 25)
				if lost ~= 1 then S.issue(string.format('%s lost %d turns, 1 wanted', S.hx(who), lost)) end
				return S.finish(string.format('%s lost %d turns and acted in the next', S.hx(who), lost))
			end
		end
		mine = cur == who
	end
	last = cur
	return inner(frame, cur, started)
end
