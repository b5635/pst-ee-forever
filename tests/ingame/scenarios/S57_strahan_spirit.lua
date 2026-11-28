-- scenario: save=000700027 env=PSTF_TBC_AUTOPARTY=1 timeout=500
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S57 (coverage plan G2): a death watched by the area script. AR0208: Dead(Strahan) & !BitCheck(0208_Status,AR0208,2)
-- -> CreateCreature("GSpirit") once + BitSet 2. Strahan (CRE STRAHAN, death variable Strahan) is spawned hostile
-- beside the party; after a round he takes 20 damage at 1 HP (op 12: the engine's death path). One GSpirit appears after the
-- death, its side by its EA; the bit is set.
S.varSpawn{count = 1, foeCre = 'STRAHAN', clearBit = {'0208_Status', 'AR0208', 2}, watch = 1200,
	set = function(foe) PSTF_SetHp(foe, 1, 300) PSTF_StatusFxApply(foe, 12, 20, 0, 0) end,  -- 20 crushing damage (op 12)
	check = function(sp)
		local _, _, hp = PSTF_SpritePos(S.find('Strahan Runeshadow'), 1)
		if not S.bitSet('0208_Status', 'AR0208', 2) then S.issue('0208_Status bit 2 not set') end
		S.note('Strahan dead: ' .. tostring(S.global('Strahan', 'GLOBAL', 1) or S.find('Strahan Runeshadow') == -1))
	end}
