-- SPDX-License-Identifier: GPL-2.0-or-later
-- BG3 Short clip "party8" (8-member save 000000200, the Hive): eight companions and the thugs in one initiative
-- order; each party turn is a quick mouse attack, End Turn with the button. Two rounds, then foes may die.
-- Env PSTF_TEST_TICK=1.
H.id = 'bg3_party8'
H.run(function()
	H.waitMs(13000)
	H.calibrate()
	H.step(function()
		-- Hive thugs only: the nearest creature in this save can be a second Morte (MakeEnemyNearest took it)
		H.makeFoes({0x180018, 0x140014, 0x1C001C, 0x220022}, 140)
		local first = H.foes[1]
		H.foeFloor = 30
		H.fight{
			turn = function(id, n, round)
				if round >= 3 then H.foeFloor = nil end
				if n % 3 == 1 then H.scoutAttackTurn(id) else H.attackTurn(id) end
			end,
			enemy = function(id) if math.random() < 0.3 then H.lookAt(id) end end,
			stop = function() return H.foesLeft() == 0 end,
			ms = 420000,
		}
		H.waitMs(3000)
	end)
end)
