-- scenario: save=000000126 env=PSTF_TBC_AUTOPARTY=0 timeout=600
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S190 ([gameplay] enemy_items, turn-based). A thug (level 2) with a Clot Charm is made hostile at 5 of 40 hit points; every party turn is
-- ended at once. On its first turn it must use the charm as its action: one use counted, hit points up, and no swing in that turn.
-- Toggle check: tools\with_ini.ps1 -Set 'gameplay.enemy_items=0' must fail it.
S.maxFrames = 4000
local on = PSTF_FoeItems(-1, 1000, 100)
local T, used0, mine, swings, last = -1, nil, 0, 0, -1
S.steps[4] = function()
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
	local x, y = S.pos(S.tno())
	S.spawnAt('ATHUG', x + 70, y + 30, nil, '', function(id) T = id end)
end
S.steps[150] = function()
	local stage, mark, _, held = PSTF_FoeStock(T)
	S.note(string.format('thug %s: stage %d, mark %d, holds [%s]', S.hx(T), stage, mark, held))
	if not string.find(held, 'CLOTCHRM') then return S.fail('the thug has no Clot Charm') end
	used0 = select(7, PSTF_FoeItems())
	PSTF_SetHp(T, 5, 40)
	PSTF_MakeEnemy(T)
end
S.tick = function(frame, cur)
	if on ~= 1 then return S.fail('gameplay.enemy_items is off') end
	if not used0 or cur == -1 then return end
	if cur == T then local _, sw = PSTF_TbcAttacks() swings = math.max(swings, sw or 0) end
	if cur ~= last then
		if S.isParty(cur) then PSTF_EndTurn() end
		if last == T then
			mine = mine + 1
			local used = select(7, PSTF_FoeItems()) - used0
			local _, _, hp = PSTF_SpritePos(T, 1)
			S.note(string.format('its turn %d is over: %d item(s) used, %d swing(s), hp %s', mine, used, swings, tostring(hp)))
			if used ~= 1 then S.issue('it did not use its charm on its first turn') end
			if (hp or 0) <= 5 then S.issue('its hit points did not go up') end
			if swings > 0 then S.issue('it swung as well: the item must be its action') end
			PSTF_FoeItems(-1, 100, 25)
			return S.finish('turn-based enemy items')
		end
		last = cur
	elseif S.isParty(cur) and frame % 20 == 0 then
		PSTF_EndTurn()
	end
end
