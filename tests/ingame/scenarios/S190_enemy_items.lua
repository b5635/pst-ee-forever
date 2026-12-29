-- scenario: save=000000126 env=PSTF_TBC_AUTOPARTY=0 timeout=600
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S190 ([gameplay] enemy_items, turn-based). A thug carrying a Clot Charm (the roll is off, the item is given by the test)
-- is made hostile at full hit points; in the fight its hit points are set to 5 of 40. On its next turn it must use the charm
-- as its action: the charm goes, its hit points go up, and it does not swing.
-- Toggle check: tools\with_ini.ps1 -Set 'gameplay.enemy_items=0' must fail it.
S.maxFrames = 5000
local on = PSTF_FoeItems(-1, 0, 100)
local T, swings, hurt, hurt_at, used_at = -1, 0, false, 0, nil
-- The CRE and its random treasure can bring other healing items. Remove them so the Clot Charm is the only one.
local function clear_heals(id)
	if not id or id < 0 then return end
	for _, res in ipairs({'BANDAGE','BLOODFLY','NEEDLE','CLOTCHRM','BLOOCHRM','HEARCHRM','SPICE'}) do
		PSTF_EvalAs(id, string.format('DestroyItem("%s")', res), 1)
	end
end
S.steps[4] = function()
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
	local x, y = S.pos(S.tno())
	S.spawnAt('ATHUG', x + 70, y + 30, nil, '', function(id) T = id end)
end
S.steps[80] = function()
	if T < 0 then return S.fail('the thug never appeared') end
	clear_heals(T)
end
S.steps[100] = function()
	if T < 0 then return S.fail('the thug never appeared') end
	PSTF_EvalAs(T, 'GiveItemCreate("CLOTCHRM",Myself,1,1,1)', 0)
end
S.steps[150] = function()
	if T < 0 then return S.fail('the thug went away') end
	local _, _, _, held = PSTF_FoeStock(T)
	S.note(string.format('thug %s at the start: holds [%s]', S.hx(T), held))
	if not string.find(held, 'CLOTCHRM') then return S.fail('the thug has no Clot Charm') end
	PSTF_SetHp(T, 40, 40)
	PSTF_MakeEnemy(T)
end
S.tick = function(frame, cur)
	if on ~= 1 then return S.fail('gameplay.enemy_items is off') end
	if cur == -1 then return end
	if not hurt then
		if T and T >= 0 then
			hurt = true
			hurt_at = frame
			PSTF_SetHp(T, 5, 40)
			swings = 0
			S.note('fight running: the thug is now at 5 of 40 hit points')
		end
		return
	end
	if cur == T then
		local _, sw = PSTF_TbcAttacks()
		swings = math.max(swings, sw or 0)
	end
	if not used_at then
		local _, _, _, held = PSTF_FoeStock(T)
		if not string.find(held, 'CLOTCHRM') then
			used_at = frame
			S.note(string.format('the charm went %d ticks after the thug was hurt, holds [%s]', frame - hurt_at, held))
		elseif frame > hurt_at + 2000 then
			return S.fail('the thug did not use its Clot Charm')
		end
	elseif frame >= used_at + 20 then
		local _, _, hp = PSTF_SpritePos(T, 1)
		S.note(string.format('its turn is over: hp %s, %d swing(s)', tostring(hp), swings))
		if (hp or 0) <= 5 then S.issue('its hit points did not go up') end
		if swings > 0 then S.issue('it swung as well: the item must be its action') end
		PSTF_FoeItems(-1, 100, 25)
		return S.finish('turn-based enemy items')
	end
	if cur ~= T and S.isParty(cur) and frame % 20 == 0 then PSTF_EndTurn() end
end
