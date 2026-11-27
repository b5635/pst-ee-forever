-- scenario: save=000700083 env=PSTF_TBC_AUTOPARTY=1 timeout=700
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S46 The Nameless One dies mid-fight (HP 1, Starved Dogs, AR0403): he gets up where the engine puts him, the
-- fight ends, nobody held, no fault. Vanilla (S46b, real time): about 150 ticks after the death
-- CGameArea::HandleNamelessDeath heals him and a party LeaveAreaLUA moves the party to AR0403's revival point
-- (1248,876). Before the fix the held party never ran it: he got up in place and the thug killed him 4 times.
-- The thug hits for sure (THAC0 1): the death comes from its own swing, not from us.
S.steps[150] = function() if S.caster then PSTF_EvalAs(S.caster, 'ChangeStat(Myself,THAC0,1,SET)') end end
S.steps[200] = function() PSTF_SetHp(S.tno(), 1, 1) S.note('protagonist at 1 HP') end
-- The thug picks its own target: if he still stands, 20 damage (op 12) kills him mid-fight.
S.steps[700] = function() local _, _, hp = PSTF_Stats(S.tno()) if hp > 0 then PSTF_StatusFxApply(S.tno(), 12, 20, 0, 0) S.note('protagonist takes 20 damage') end end
S.brawl{name = 'Starved Dog Barking Thug', provoke = false, hp = 200, maxFrames = 9000}

local died, dx, dy, upAt, checked, last, inner = nil, nil, nil, nil, false, nil, S.tick
S.tick = function(frame, ...)
	local tno = S.tno()
	local _, _, hp = PSTF_Stats(tno)
	local x, y = PSTF_SpritePos(tno)
	local line = string.format('hp %s at %s,%s', tostring(hp), tostring(x), tostring(y))
	if line ~= last and (died or hp == 0) then
		local wt = PSTF_WorldTime()  -- logs each call: only on a change
		if not died then died, dx, dy = wt, x, y end
		S.note(string.format('%d ticks after the death: %s', wt - died, line))
	end
	last = line
	if died and hp > 0 and not upAt then upAt = frame end
	if upAt and not checked and frame >= upAt + 30 then
		checked = true
		local d = math.floor(math.sqrt((x - dx) ^ 2 + (y - dy) ^ 2))
		if d < 300 then S.issue(string.format('got up %d px from where he died (%d,%d): the party was not moved', d, x, y))
		else S.note(string.format('got up at %d,%d, %d px from where he died (the revival point)', x, y, d)) end
	end
	return inner(frame, ...)
end
local innerFinish = S.finish
S.finish = function(why)
	if not upAt then S.issue('the Nameless One never died and got up') end
	return innerFinish(why)
end
