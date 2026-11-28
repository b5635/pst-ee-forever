-- SPDX-License-Identifier: GPL-2.0-or-later
-- BG3 Short clip "melee" (the Hive, save 000000126): a turn-based brawl played with the real mouse. The Nameless One
-- scouts the ground (path line + feet), hovers a thug (hit chance), clicks it; the attack die rolls, the numbers show.
-- The others click their foe; End Turn with the button. Foes stand two rounds, then may die. Env PSTF_TEST_TICK=1.
H.id = 'bg3_melee'
H.run(function()
	H.waitMs(13000)
	H.calibrate()
	H.step(function()
		local first = PSTF_MakeEnemyNearest()
		H.foes = {first}
		PSTF_SetHp(first, 110, 110)
		H.makeFoes({0x180018, 0x140014, 0x1C001C}, 110)
		H.foeFloor = 30
		local tno = PSTF_PartyId(0)
		H.lookAt(first, 0, 90)
		H.fight{
			turn = function(id, n, round)
				if round >= 3 then H.foeFloor = nil end
				if id == tno or n <= 2 then H.scoutAttackTurn(id) else H.attackTurn(id) end
			end,
			enemy = function(id) if math.random() < 0.5 then H.lookAt(id) end end,
			stop = function() return H.foesLeft() == 0 end,
		}
		H.waitMs(3500)
	end)
end)
