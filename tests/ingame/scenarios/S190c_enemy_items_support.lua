-- scenario: save=000000126 env=PSTF_TBC_NOFIGHT=1 timeout=600
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S190c ([gameplay] enemy_items, real time): who gets the special rolls, and the items that go to another creature.
--   1. a human thug, a Dustman and a githzerai stand near the party with the chances at 1000 %: only the Dustman gets the
--      embalming roll (EMBCHRM or PFEJAR), only the githzerai a Whispering Flask, the human neither;
--   2. a thug with Bandages heals a hurt ally: the ally's hit points go up and the item goes;
--   3. a Dustman with a lesser embalming charm uses it on an undead (ZOMBIE): the zombie gets the embalming effect;
--   4. a githzerai with a Whispering Flask uses it on a hurt githzerai: the flask goes and the ally gets Aid / hit points;
--   5. a Dustman with a jar of embalming fluid uses it on an undead, as 3 does with the lesser charm (PFEJAR is the
--      game's jar with its target changed from the user to another creature; tools/make_pfejar.py makes it).
-- The test turns the party's own AI off (nothing may kill the test creatures before they act) and restores it at the end.
-- Toggle check: tools\with_ini.ps1 -Set 'gameplay.enemy_items=0' must fail it.
S.maxFrames = 3500
local on = PSTF_FoeItems(-1, 1000, 100)
local H, D, G = -1, -1, -1
local A, B, D2, Z, G2, H2 = -1, -1, -1, -1, -1, -1
local D3, Z2 = -1, -1
local hpB0, hpG0 = 0, 0
local ai_on = false

local function has(text, res) return string.find(text or '', res .. ':') ~= nil end
local function kill(id) if id and id >= 0 then PSTF_EvalAs(id, 'Kill(Myself)', 1) end end
local function quiet(id)
	for l = 0, 7 do PSTF_EvalAs(id, 'ChangeAIScript("",' .. l .. ')', 0) end
end
local function hurt_party()
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
end
local function enemy(id) if id and id >= 0 then PSTF_MakeEnemy(id) end end
local function near(cre, dx, dy, set)
	local x, y = S.pos(S.tno())
	S.spawnAt(cre, x + dx, y + dy, nil, '', set)
end
-- The game's CRE files (and their random treasure) can bring healing or embalming items of their own. Remove them
-- before the test gives its item, or the creature may spend that one and leave the tested one behind.
local function clear(id, items)
	if not id or id < 0 then return end
	for _, res in ipairs(items) do PSTF_EvalAs(id, string.format('DestroyItem("%s")', res), 1) end
end
local HEALS = {'BANDAGE','BLOODFLY','NEEDLE','CLOTCHRM','BLOOCHRM','HEARCHRM','SPICE'}
local EMBALMS = {'EMBCHRM','PFEJAR'}

S.steps[4] = function()
	if game and game:GetPartyAI() then game:ToggleAI() ai_on = true end
	PSTF_FoeItems(-1, 1000, 100)
	hurt_party()
	near('ATHUG', 70, 40, function(id) H = id quiet(id) end)
end
S.steps[30] = function()
	near('DUSTGD1', 70, -40, function(id) D = id quiet(id) end)
end
S.steps[60] = function()
	near('GITH', -70, 40, function(id) G = id quiet(id) end)
end
S.steps[90] = function()
	if H < 0 or D < 0 or G < 0 then return S.fail('the three did not appear') end
	enemy(H) enemy(D) enemy(G)
end
S.steps[180] = function()
	if H < 0 or D < 0 or G < 0 then return S.fail('the three went away') end
	local _, _, _, heldH = PSTF_FoeStock(H)
	local _, _, _, heldD = PSTF_FoeStock(D)
	local _, _, _, heldG = PSTF_FoeStock(G)
	S.note(string.format('human holds [%s], Dustman [%s], githzerai [%s]', heldH, heldD, heldG))
	if has(heldH, 'SPICE') or has(heldH, 'EMBCHRM') or has(heldH, 'PFEJAR') then
		S.issue('a human got a Dustman or githzerai item')
	end
	if not (has(heldD, 'EMBCHRM') or has(heldD, 'PFEJAR')) then S.issue('the Dustman got no embalming item') end
	if not has(heldG, 'SPICE') then S.issue('the githzerai got no Whispering Flask') end
	kill(H) kill(D) kill(G)
end
S.steps[200] = function()
	PSTF_FoeItems(-1, 0, 100)
	near('ATHUG', 60, 40, function(id) A = id quiet(id) end)
end
S.steps[230] = function()
	near('ATHUG', 140, 40, function(id) B = id quiet(id) end)
end
S.steps[260] = function()
	if A < 0 or B < 0 then return S.fail('the two thugs did not appear') end
	clear(A, HEALS)
	clear(B, HEALS)
	PSTF_SetHp(A, 40, 40)
	PSTF_SetHp(B, 80, 80)
end
S.steps[290] = function()
	if A < 0 or B < 0 then return S.fail('the two thugs did not appear') end
	PSTF_EvalAs(A, 'GiveItemCreate("BANDAGE",Myself,1,1,1)', 0)
	PSTF_SetHp(B, 10, 80)
	enemy(A) enemy(B)
	hpB0 = select(3, PSTF_SpritePos(B, 1))
end
S.steps[440] = function()
	if A < 0 or B < 0 then return S.fail('the two thugs went away') end
	local _, _, _, heldA = PSTF_FoeStock(A)
	local _, _, hpB = PSTF_SpritePos(B, 1)
	S.note(string.format('ally heal: A holds [%s], B hp %s -> %s', heldA, tostring(hpB0), tostring(hpB)))
	if has(heldA, 'BANDAGE') then S.issue('the thug did not use its Bandages') end
	if (hpB or 0) <= hpB0 then S.issue('the hurt ally was not healed') end
	kill(A) kill(B)
end
S.steps[470] = function()
	near('DUSTGD1', 60, -40, function(id) D2 = id quiet(id) end)
end
S.steps[500] = function()
	near('ZOMBIE', 140, -40, function(id) Z = id quiet(id) end)
end
S.steps[530] = function()
	if D2 < 0 or Z < 0 then return S.fail('the Dustman or zombie did not appear') end
	clear(D2, HEALS)
	clear(D2, EMBALMS)
end
S.steps[560] = function()
	if D2 < 0 or Z < 0 then return S.fail('the Dustman or zombie did not appear') end
	PSTF_EvalAs(D2, 'GiveItemCreate("EMBCHRM",Myself,1,1,1)', 0)
	PSTF_SetHp(D2, 40, 40)
	PSTF_SetHp(Z, 20, 20)
	enemy(D2) enemy(Z)
end
S.steps[720] = function()
	if D2 < 0 or Z < 0 then return S.fail('the Dustman or zombie went away') end
	local _, _, _, heldD = PSTF_FoeStock(D2)
	local left = PSTF_HasEffect(Z, 380)
	S.note(string.format('embalming: D holds [%s], zombie embalmed effect left %s', heldD, tostring(left)))
	if has(heldD, 'EMBCHRM') or has(heldD, 'PFEJAR') then S.issue('the Dustman did not use its embalming item') end
	if (left or -1) < 0 then S.issue('the zombie got no embalming effect') end
	kill(D2) kill(Z)
end
S.steps[750] = function()
	near('GITH', -60, 40, function(id) G2 = id quiet(id) end)
end
S.steps[780] = function()
	near('GITH', -140, 40, function(id) H2 = id quiet(id) end)
end
S.steps[810] = function()
	if G2 < 0 or H2 < 0 then return S.fail('the two githzerai did not appear') end
	-- GITH carries a Clot Charm of its own. Take it and every other healing item away, so the flask is what is left.
	clear(G2, HEALS)
	clear(H2, HEALS)
end
S.steps[840] = function()
	if G2 < 0 or H2 < 0 then return S.fail('the two githzerai did not appear') end
	PSTF_EvalAs(G2, 'GiveItemCreate("SPICE",Myself,1,1,1)', 0)
	PSTF_SetHp(G2, 40, 40)
	PSTF_SetHp(H2, 10, 40)
	enemy(G2) enemy(H2)
	hpG0 = select(3, PSTF_SpritePos(H2, 1))
end
S.steps[1000] = function()
	if G2 < 0 or H2 < 0 then return S.fail('the two githzerai went away') end
	local _, _, _, heldG = PSTF_FoeStock(G2)
	local _, _, hpG = PSTF_SpritePos(H2, 1)
	local aid = PSTF_HasEffect(H2, 129)
	S.note(string.format('whispering: G holds [%s], ally hp %s -> %s, aid effect %s', heldG, tostring(hpG0), tostring(hpG), tostring(aid)))
	if has(heldG, 'SPICE') then S.issue('the githzerai did not use its Whispering Flask') end
	if (hpG or 0) <= hpG0 and (aid or -1) < 0 then S.issue('the hurt githzerai ally got no healing') end
	kill(G2) kill(H2)
end
S.steps[1030] = function()
	near('DUSTGD1', 60, -40, function(id) D3 = id quiet(id) end)
end
S.steps[1060] = function()
	near('ZOMBIE', 140, -40, function(id) Z2 = id quiet(id) end)
end
S.steps[1090] = function()
	if D3 < 0 or Z2 < 0 then return S.fail('the second Dustman or zombie did not appear') end
	clear(D3, HEALS)
	clear(D3, EMBALMS)
end
S.steps[1120] = function()
	if D3 < 0 or Z2 < 0 then return S.fail('the second Dustman or zombie did not appear') end
	PSTF_EvalAs(D3, 'GiveItemCreate("PFEJAR",Myself,1,1,1)', 0)
	PSTF_SetHp(D3, 40, 40)
	PSTF_SetHp(Z2, 20, 20)
	enemy(D3) enemy(Z2)
end
S.steps[1280] = function()
	if D3 < 0 or Z2 < 0 then return S.fail('the second Dustman or zombie went away') end
	local _, _, _, heldD = PSTF_FoeStock(D3)
	local left = PSTF_HasEffect(Z2, 380)
	S.note(string.format('jar of embalming fluid: D holds [%s], zombie embalmed effect left %s', heldD, tostring(left)))
	if has(heldD, 'PFEJAR') then S.issue('the Dustman did not use its jar of embalming fluid') end
	if (left or -1) < 0 then S.issue('the zombie got no effect from the jar of embalming fluid') end
	PSTF_FoeItems(-1, 100, 25)
	if ai_on then game:ToggleAI() end
	return S.finish('enemy items: support and special rolls')
end
