-- scenario: save=000000126 env=PSTF_TBC_AUTOPARTY=0 timeout=600
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S190e ([gameplay] enemy_items, turn-based): a thug with Bandages heals a hurt ally with them, on its turn.
-- Both thugs start the fight at full hit points; once it is running the ally is set to 10 of 80. The thug must spend its
-- turn's action on the ally: the Bandages go, the ally's hit points go up, and the thug walks to the ally if it has to.
-- Toggle check: tools\with_ini.ps1 -Set 'gameplay.enemy_items=0' must fail it.
S.maxFrames = 5000
local on = PSTF_FoeItems(-1, 0, 100)
local A, B = -1, -1
local hurt, hurt_at, used_at, hp0 = false, 0, nil, 0
-- Remove the thugs' own healing items (their CRE and random treasure): only the test's Bandages are left.
local function clear_heals(id)
	if not id or id < 0 then return end
	for _, res in ipairs({'BANDAGE','BLOODFLY','NEEDLE','CLOTCHRM','BLOOCHRM','HEARCHRM','SPICE'}) do
		PSTF_EvalAs(id, string.format('DestroyItem("%s")', res), 1)
	end
end
S.steps[4] = function()
	PSTF_FoeItems(-1, 0, 100)
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
	local x, y = S.pos(S.tno())
	S.spawnAt('ATHUG', x + 70, y + 40, nil, '', function(id) A = id end)
end
S.steps[30] = function()
	local x, y = S.pos(S.tno())
	S.spawnAt('ATHUG', x + 140, y + 40, nil, '', function(id) B = id end)
end
S.steps[90] = function()
	if A < 0 or B < 0 then return S.fail('a thug never appeared') end
	clear_heals(A)
	clear_heals(B)
end
S.steps[110] = function()
	if A < 0 or B < 0 then return S.fail('a thug never appeared') end
	PSTF_EvalAs(A, 'GiveItemCreate("BANDAGE",Myself,1,1,1)', 0)
end
S.steps[160] = function()
	if A < 0 or B < 0 then return S.fail('a thug went away') end
	local _, _, _, held = PSTF_FoeStock(A)
	S.note(string.format('the healer holds [%s]', held))
	if not string.find(held, 'BANDAGE') then return S.fail('the healer has no Bandages') end
	PSTF_SetHp(A, 40, 40)
	PSTF_SetHp(B, 80, 80)
	PSTF_MakeEnemy(A)
	PSTF_MakeEnemy(B)
end
S.tick = function(frame, cur)
	if on ~= 1 then return S.fail('gameplay.enemy_items is off') end
	if cur == -1 then return end
	if not hurt then
		hurt, hurt_at = true, frame
		PSTF_SetHp(B, 10, 80)
		hp0 = select(3, PSTF_SpritePos(B, 1))
		S.note(string.format('fight running: the ally is at %s of 80', tostring(hp0)))
		return
	end
	if not used_at then
		local _, _, _, held = PSTF_FoeStock(A)
		if not string.find(held, 'BANDAGE') then
			used_at = frame
			S.note(string.format('the Bandages went %d ticks after the ally was hurt', frame - hurt_at))
		elseif frame > hurt_at + 2000 then
			return S.fail('the thug did not use its Bandages')
		end
	elseif frame >= used_at + 20 then
		local _, _, hp = PSTF_SpritePos(B, 1)
		S.note(string.format('the ally is at %s of 80 (was %s)', tostring(hp), tostring(hp0)))
		if (hp or 0) <= hp0 then S.issue('the hurt ally was not healed') end
		PSTF_FoeItems(-1, 100, 25)
		return S.finish('turn-based ally heal')
	end
	if S.isParty(cur) and frame % 20 == 0 then PSTF_EndTurn() end
end
