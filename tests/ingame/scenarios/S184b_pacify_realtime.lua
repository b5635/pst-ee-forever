-- scenario: save=000000990 env=PSTF_FEEDBACK_LOG=1,PSTF_TBC_NOFIGHT=1 timeout=300
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S184b: the real-time A/B of S184 (no turn-based fight). The same five thugs turn hostile round the party, Dak'kon
-- (mage level 20) casts Pacify at the nearest; 150 ticks later: which creatures carry its hold (op109), the thugs
-- among them. Shows whom the engine's own Pacify picks while a fight is on in real time.
local thugs = {0x180018, 0x1C001C, 0x1F001F, 0x220022, 0x230023}
S.maxFrames = 1000
local dak, castAt = -1, nil
local function pacified(id) local v = PSTF_HasEffect(id, 109) return v == 1 or v == true end
S.steps[3] = function()
	dak = S.find("Dak'kon")
	for _, st in ipairs({'LEVEL', 'LEVEL2'}) do PSTF_EvalAs(dak, 'ChangeStat(Myself,' .. st .. ',20,SET)', 0) end
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
end
S.steps[8] = function() for i, t in ipairs(thugs) do PSTF_SetHp(t, 300, 300) S.near(t, 60 + 30 * i, -40 + 20 * i) end end
S.steps[12] = function() for _, t in ipairs(thugs) do PSTF_MakeEnemy(t) end end
S.steps[40] = function() castAt = S.frame PSTF_EvalAs(dak, 'SpellNoDec(NearestEnemyOf(Myself),2108)', 1) S.note('Pacify cast (real time)') end
S.tick = function(frame)
	if castAt and frame == castAt + 150 then
		local t, others = {}, 0
		for _, h in ipairs(thugs) do t[#t + 1] = S.hx(h) .. '=' .. tostring(pacified(h)) end
		for id in pairs(S.ids()) do if pacified(id) then others = others + 1 end end
		S.note(string.format('real time: thugs pacified %s; creatures with the hold in the area: %d', table.concat(t, ' '), others))
		return S.finish('real-time Pacify')
	end
end
