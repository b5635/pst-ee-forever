-- scenario: save=000000126 env=PSTF_TBC_NOFIGHT=1 timeout=600
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S190d ([gameplay] enemy_items, real time): the harmful items and a candy, given to one thug at a time (chances at 0 %, so
-- the roll adds nothing):
--   1. Adder's Tear on the party: used, and the party's hit points go down;
--   2. Thrice-Blind Charm on the party: used;
--   3. Quivering Candy on itself: used;
--   4. Murk on the party: used (Blacksphere in the game's files has no damage, only unconsciousness on a failed save, so
--      the test logs who got it and does not require it to land; Murk is last because a sleeping party cannot create the
--      next test creature).
-- The test turns the party's own AI off (nothing may kill the test creatures before they act) and restores it at the end.
-- Toggle check: tools\with_ini.ps1 -Set 'gameplay.enemy_items=0' must fail it.
S.maxFrames = 3500
local on = PSTF_FoeItems(-1, 0, 100)
local T1, T2, T3, T4 = -1, -1, -1, -1
local hp1 = 0
local ai_on = false

local function has(text, res) return string.find(text or '', res .. ':') ~= nil end
local function kill(id) if id and id >= 0 then PSTF_EvalAs(id, 'Kill(Myself)', 1) end end
local function party_hp()
	local n = 0
	for i = 0, 7 do
		local p = PSTF_PartyId(i)
		if p and p ~= -1 then n = n + (select(3, PSTF_SpritePos(p, 1)) or 0) end
	end
	return n
end
local function reset_party()
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
end
local function quiet(id)
	for l = 0, 7 do PSTF_EvalAs(id, 'ChangeAIScript("",' .. l .. ')', 0) end
end
local function near(cre, dx, dy, set)
	local x, y = S.pos(S.tno())
	S.spawnAt(cre, x + dx, y + dy, nil, '', set)
end

S.steps[4] = function()
	if game and game:GetPartyAI() then game:ToggleAI() ai_on = true end
	PSTF_FoeItems(-1, 0, 100)
	reset_party()
	near('ATHUG', 100, 40, function(id) T1 = id quiet(id) end)
end
S.steps[40] = function()
	if T1 < 0 then return S.fail('the first thug did not appear') end
	PSTF_SetHp(T1, 500, 500)
	PSTF_EvalAs(T1, 'GiveItemCreate("ADDRTEAR",Myself,1,1,1)', 0)
	PSTF_MakeEnemy(T1)
	hp1 = party_hp()
	S.note('party hit points before Adder\'s Tear: ' .. tostring(hp1))
end
S.steps[250] = function()
	local stage, mark, may, held = PSTF_FoeStock(T1)
	local now = party_hp()
	S.note(string.format('Adder\'s Tear: stage %d mark %d may %d holds [%s], party hit points %d -> %d', stage, mark, may, held, hp1, now))
	if has(held, 'ADDRTEAR') then S.issue('the thug did not use Adder\'s Tear') end
	if now >= hp1 then S.issue('Adder\'s Tear did not hurt the party') end
	kill(T1)
	reset_party()
	near('ATHUG', 100, 40, function(id) T2 = id quiet(id) end)
end
S.steps[290] = function()
	if T2 < 0 then return S.fail('the second thug did not appear') end
	PSTF_SetHp(T2, 500, 500)
	PSTF_EvalAs(T2, 'GiveItemCreate("TBCHRM",Myself,1,1,1)', 0)
	PSTF_MakeEnemy(T2)
end
S.steps[500] = function()
	local stage, mark, may, held = PSTF_FoeStock(T2)
	S.note(string.format('Thrice-Blind Charm: stage %d mark %d may %d holds [%s]', stage, mark, may, held))
	if has(held, 'TBCHRM') then S.issue('the thug did not use the Thrice-Blind Charm') end
	kill(T2)
	reset_party()
	near('ATHUG', 70, 40, function(id) T4 = id quiet(id) end)
end
S.steps[540] = function()
	if T4 < 0 then return S.fail('the third thug did not appear') end
	PSTF_SetHp(T4, 500, 500)
	PSTF_EvalAs(T4, 'GiveItemCreate("C_2211",Myself,1,1,1)', 0)
	PSTF_MakeEnemy(T4)
end
S.steps[780] = function()
	local stage, mark, may, held = PSTF_FoeStock(T4)
	S.note(string.format('Quivering Candy: stage %d mark %d may %d holds [%s]', stage, mark, may, held))
	if has(held, 'C_2211') then S.issue('the thug did not use its Quivering Candy') end
	kill(T4)
	reset_party()
	near('ATHUG', 400, 0, function(id) T3 = id quiet(id) end)
end
S.steps[820] = function()
	if T3 < 0 then return S.fail('the fourth thug did not appear') end
	PSTF_SetHp(T3, 500, 500)
	PSTF_EvalAs(T3, 'GiveItemCreate("MURK",Myself,1,1,1)', 0)
	PSTF_MakeEnemy(T3)
end
S.steps[1050] = function()
	local stage, mark, may, held = PSTF_FoeStock(T3)
	local slept = {}
	for i = 0, 7 do
		local p = PSTF_PartyId(i)
		if p and p ~= -1 and (PSTF_HasEffect(p, 39) or -1) >= 0 then slept[#slept + 1] = S.hx(p) end
	end
	S.note(string.format('Murk: stage %d mark %d may %d holds [%s], party asleep %s', stage, mark, may, held,
		#slept > 0 and table.concat(slept, ' ') or 'none (all saved)'))
	if has(held, 'MURK') then S.issue('the thug did not use Murk') end
	PSTF_FoeItems(-1, 100, 25)
	if ai_on then game:ToggleAI() end
	return S.finish('enemy items: tricks and a candy')
end
