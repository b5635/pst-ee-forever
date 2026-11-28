-- scenario: save=000700069 env=PSTF_TBC_AUTOPARTY=1 timeout=500
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S55 (coverage plan G2): AR1400 Varg pack spawned by the walker whose turn it is (S54 rules, S.walkSpawn there).
-- AR1400#6: !BitCheck(1400_Status,AR1400,1) & NearLocation([EA=2],964,1093) -> 7 Vargs at x 355-872 (save 069 has
-- no creature in the area: the foe is a Varg spawned beside the party)
S.walkSpawn{x = 964, y = 1093, from = {380, 170}, foeAt = {80, 60}, count = 7, foeCre = 'Varg',
	clearBit = {'1400_Status', 'AR1400', 1},
	bitSet = function() local v = S.globalValue('1400_Status', 'AR1400') or 0 return v % 2 == 1 end}
