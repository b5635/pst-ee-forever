-- scenario: save=000700073 env=PSTF_TBC_AUTOPARTY=1 timeout=500
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S54 (coverage plan G2): a spawn set off by the walker whose turn it is. AR1700#11: NearLocation([EA=2],1717,1273)
-- & !BitCheck(Once_Only_1700,AR1700,2) -> GhoulM01-04 around the point. The party stands ~260 px from it, a ghoul
-- is made hostile (fight), and on the protagonist's turn he walks onto the point. Checks: the 4 ghouls appear once
-- during his turn, his turn is not cut by them (he walks on), spawns inside the join radius are held from the tick
-- they appear (held invariant) and get their first turn later; the bit is set.
-- S.walkSpawn (lib.lua), shared with S55 (AR1400 Vargs).
S.walkSpawn{x = 1717, y = 1273, from = {260, 120}, foeAt = {80, 60}, count = 4,
	clearBit = {'Once_Only_1700', 'AR1700', 2},
	bitSet = function() local v = S.globalValue('Once_Only_1700', 'AR1700') or 0 return math.floor(v / 2) % 2 == 1 end,
	foe = function() return 0x30003 end}
