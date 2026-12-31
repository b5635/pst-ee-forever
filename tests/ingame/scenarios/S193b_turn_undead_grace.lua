-- scenario: save=000000200 env=PSTF_TBC_NOFIGHT=1 timeout=200
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S193b ([tbc] turn_undead): of the eight members of the 8-Party save nobody may turn undead, Fall-From-Grace least of all: a priest,
-- but not one from the character maker. The priest who may: S193.
-- Not run yet (written 2026-12-31 on a machine without the game).
S.steps[10] = function()
	local priests = 0
	for i = 0, 7 do
		local p = PSTF_PartyId(i)
		if p and p ~= -1 then
			local class = PSTF_Class(p)
			if class == 3 then priests = priests + 1 end
			local may = PSTF_TurnUndead(p)
			S.note(string.format('%s: class %s, may turn undead %d', S.hx(p), tostring(class), may))
			if may ~= 0 then S.issue(S.hx(p) .. ' may turn undead') end
		end
	end
	if priests == 0 then return S.fail('no priest in the party') end
	S.finish('looked at the party')
end
