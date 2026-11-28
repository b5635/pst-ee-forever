-- scenario: save=000700178 env=PSTF_TBC_AUTOPARTY=1 timeout=600
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S113 + S74 (coverage plan G7): a party member at 1 HP walks into a damage trap in her own turn and dies there.
-- AR0702 "Acid Trap 1" (0702ACID: Entered([EA=2]) -> ForceSpell([EA=2], TRAP_ACID_RAIN 2006, 3d6 acid). Annah
-- (1 HP) walks onto it on her turn, a Varg fights the party. Real time (S113b) this trap goes off (trapped -> 0) but
-- its spell hurts nobody (no projectile), vanilla: so the trap's hit is stood in for by 20 damage (op 12) the tick
-- she stands in it, still inside her walk turn. Checks: the trap goes off, she dies mid-turn, leaves the fight, the
-- turn order goes on (later turns, no stuck turn).
local annah
local turnsAfter, deadAt = 0, nil
S.steps[2] = function() annah = S.find('Annah') end
S.cfg = {region = 'Acid Trap 1', from = {-260, 120}, foeAt = {60, 50}, count = 0, watch = 900, foeCre = 'Varg',
	walker = function() return annah end,
	pre = function()
		local r = S.region('Acid Trap 1')
		PSTF_SetTrap(r.id, 1, 0)
		S.cfg.noHeal = annah
	end,
	tick = function(frame, cur, phase)
		if phase == 'walking' and not S.lowered and cur == annah then
			S.lowered = true
			PSTF_SetHp(annah, 1, 48)
			S.note('Annah at 1 HP as her walk starts')
		end
		local _, _, h = PSTF_SpritePos(annah, 1)
		local r = S.region('Acid Trap 1')
		if S.lowered and not S.hit and r and r.trapped == 0 and h and h > 0 then
			S.hit = frame
			PSTF_StatusFxApply(annah, 12, 20, 0, 0)
			S.note(string.format('the trap went off at tick %d (turn of %s): 20 damage stands in for its spell', frame, S.hx(cur)))
		end
		if S.lowered and not deadAt and h and h <= 0 then deadAt = frame S.note(string.format('Annah dead at tick %d (turn of %s, phase %s)', frame, S.hx(cur), phase)) end
		if deadAt and cur ~= S.lastCur and cur ~= -1 then turnsAfter = turnsAfter + 1 end
		S.lastCur = cur
	end,
	check = function()
		local r = S.region('Acid Trap 1')
		S.note(string.format('trap after: trapped %d; turns after her death %d; Annah in fight %s', r.trapped, turnsAfter, tostring(S.inFight(annah))))
		if r.trapped ~= 0 then S.issue('the trap never went off') end
		if not deadAt then S.issue('Annah did not die on the trap') end
		if deadAt and S.inFight(annah) then S.issue('dead Annah is still in the fight') end
		if deadAt and turnsAfter < 2 then S.issue('the turn order did not go on after her death') end
	end}
S.walkSpawn(S.cfg)
