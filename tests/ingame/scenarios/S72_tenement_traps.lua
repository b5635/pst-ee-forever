-- scenario: save=000700083 env=PSTF_TBC_AUTOPARTY=1,PSTF_FEEDBACK_LOG=1 timeout=600
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S72 (coverage plan G7): a trap region crossed by the walker whose turn it is. AR0403 trap1 (0403TRAP:
-- Entered([EA=2]) -> ForceSpell([EA=2], TRAP_ARROW_STRIKE 2001 | TRAP_SPINNING_BLADES 2003), one response at random).
-- A Starved Dog thug is made hostile beside the party; on the protagonist's turn he walks into the trap. Checks: the
-- trap goes off once (combat.log TRAP; trapped 1 -> 0; its projectile flies at once: a region is never a combatant,
-- nothing waits for its turn), the walker's turn ends. The save passed the trap: PSTF_SetTrap arms it first.
-- Real time (S72b) the trap's 1d6/1d4 spell hurts nobody either (its projectile flies, no damage lands).
local hp, drops, last = {}, {}, nil
S.walkSpawn{region = 'trap1', from = {-260, 120}, foeAt = {80, 60}, count = 0, watch = 600,
	foe = function() return 0x30003 end,
	pre = function()  -- the walkthrough save passed this trap: arm it again
		local r = S.region('trap1')
		S.note(string.format('trap1 before: trapped %d detected %d; armed, flags %X', r.trapped, r.detected, PSTF_SetTrap(r.id, 1, 0)))
	end,
	tick = function(frame, cur, phase)
		for i = 0, 7 do
			local p = PSTF_PartyId(i)
			if p and p ~= -1 then
				local _, _, h = PSTF_SpritePos(p, 1)
				if hp[p] and h and h < hp[p] then
					drops[#drops + 1] = {frame = frame, id = p, d = hp[p] - h, cur = cur, phase = phase}
					S.note(string.format('%s loses %d HP at tick %d (turn of %s, phase %s)', S.hx(p), hp[p] - h, frame, S.hx(cur), phase))
				end
				hp[p] = h
			end
		end
	end,
	check = function()
		local r = S.region('trap1')
		S.note(string.format('trap1 after: trapped %s detected %s; %d HP drops', tostring(r and r.trapped), tostring(r and r.detected), #drops))
		local trapDrops = 0
		for _, d in ipairs(drops) do if d.phase == 'walking' or d.phase == 'after' then trapDrops = trapDrops + 1 end end
		-- real time (S72b): the trap goes off (trapped 1 -> 0, its projectile flies) and nobody loses HP either
		S.note(trapDrops .. ' party HP drops after the walk (real time S72b: none)')
		if not r or r.trapped ~= 0 then S.issue('trap1 is still armed: it never went off') end
	end}
