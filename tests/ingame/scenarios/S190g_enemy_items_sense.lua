-- scenario: save=000000126 env=PSTF_TBC_NOFIGHT=1 timeout=300
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S190g ([gameplay] enemy_items, real time): are the items used where they make sense? One small scene after another, each
-- with fresh creatures (their own scripts and items taken away) that get only the items named here:
--   self      one with a Knot Charm and a Quivering Candy, both the spell Strength: one is used, the other stays;
--   handon    a fighter with both beside another fighter: takes one itself and gives the other one the charm;
--   bless     two Blessed Candies side by side, the second one turning hostile once the first has blessed both: it keeps its own;
--   strength  a mage with a Knot Charm beside a fighter whose own candy already gave it Strength: not a second one for him;
--   heal2     two healers with a Heart Charm each and one ally at 35 of 80: one charm is enough, the other stays (the second healer stands in
--             the first one's way: if that one can't get there, the other must take over);
--   worst     a healer at 45 % beside an ally at 10 %: the ally gets it;
--   healthy   everybody over half: the healing item stays;
--   embalm    a second Dustman beside a zombie that is embalmed already: keeps its charm.
-- Toggle check: tools\with_ini.ps1 -Set 'gameplay.enemy_items=0' must fail it.
S.maxFrames = 3000
local on = PSTF_FoeItems(-1, 0, 100)
local ALL = {'BANDAGE', 'BLOODFLY', 'NEEDLE', 'CLOTCHRM', 'BLOOCHRM', 'HEARCHRM', 'SPICE', 'BONECHRM', 'ROCHCHRM', 'C_2102', 'KNOTCHRM',
	'C_2214', 'ADDRTEAR', 'TBCHRM', 'MURK', 'C_1101', 'C_1106', 'C_1301', 'C_2114', 'C_2211', 'EMBCHRM', 'PFEJAR'}
local LEN, ai_on = 230, false  -- `len`: a creature uses one item in 90 world ticks (180 of these), a second use needs longer
local c = {}
local function held(k) return (select(4, PSTF_FoeStock(c[k]))) end
local function has(k, res) return string.find(held(k), res .. ':') ~= nil end
local function hp(k) return (select(3, PSTF_SpritePos(c[k], 1))) or 0 end
-- op 44 = the strength itself; the status icon's spell name is not always known for a gift
local function strong(k) return (';' .. (PSTF_StatusFxEffects(c[k]) or '')):find(';44:', 1, true) ~= nil end
-- cre, items, hit points now and at most, ticks after the first ones at which it turns hostile
local SCENES = {
	{name = 'self', len = 420, who = {{'ATHUG', {'KNOTCHRM', 'C_2211'}, 40, 40}}, check = function()
		local n = (has(1, 'KNOTCHRM') and 1 or 0) + (has(1, 'C_2211') and 1 or 0)
		if n == 2 then S.issue('self: used neither of its Strength items') elseif n == 0 then S.issue('self: used Strength twice') end
	end},
	{name = 'handon', len = 440, who = {{'ATHUG', {'KNOTCHRM', 'C_2211'}, 40, 40, 12}, {'ATHUG', {}, 40, 40}}, check = function()
		if has(1, 'KNOTCHRM') or has(1, 'C_2211') then S.issue('handon: it kept one of its Strength items to itself') end
		if not strong(2) then S.issue('handon: the other fighter got no Strength') end
	end},
	{name = 'bless', who = {{'ATHUG', {'C_1101'}, 40, 40}, {'ATHUG', {'C_1101'}, 40, 40, 90}}, check = function()
		if has(1, 'C_1101') then S.issue('bless: the first one did not use its candy') end
		if not has(2, 'C_1101') then S.issue('bless: the second one blessed again') end
	end},
	{name = 'strength', who = {{'ATHUG', {'C_2211'}, 40, 40}, {'MAGEM1', {'KNOTCHRM'}, 40, 40, 90}}, check = function()
		if has(1, 'C_2211') then S.issue('strength: the fighter did not use its candy') end
		if not has(2, 'KNOTCHRM') and not strong(2) then S.issue('strength: the mage gave the fighter a second Strength') end
	end},
	{name = 'heal2', len = 520, watch = 40, who = {{'ATHUG', {'HEARCHRM'}, 40, 40}, {'ATHUG', {'HEARCHRM'}, 40, 40}, {'ATHUG', {}, 35, 80}}, check = function()
		local n = (has(1, 'HEARCHRM') and 1 or 0) + (has(2, 'HEARCHRM') and 1 or 0)
		if hp(3) <= 35 then S.issue('heal2: the hurt one was not healed') end
		if n == 0 then S.issue('heal2: both spent a Heart Charm on one wound') end
		for k = 1, 2 do
			if (PSTF_Action(c[k], 1)) == 34 then S.issue('heal2: healer ' .. k .. ' is stuck in its item order') end
		end
	end},
	{name = 'worst', who = {{'ATHUG', {'CLOTCHRM'}, 18, 40}, {'ATHUG', {}, 8, 80}}, check = function()
		if hp(2) <= 8 then S.issue('worst: the one hurt worst was not healed') end
		if hp(1) > 18 then S.issue('worst: it healed itself first') end
	end},
	{name = 'healthy', who = {{'ATHUG', {'CLOTCHRM'}, 30, 40}, {'ATHUG', {}, 50, 80}}, check = function()
		if not has(1, 'CLOTCHRM') then S.issue('healthy: a healing item went without need') end
	end},
	{name = 'embalm', who = {{'DUSTGD1', {'EMBCHRM'}, 40, 40}, {'DUSTGD1', {'EMBCHRM'}, 40, 40, 100}, {'ZOMBIE', {}, 20, 20}}, check = function()
		if has(1, 'EMBCHRM') then S.issue('embalm: the first Dustman did not use its charm') end
		if not has(2, 'EMBCHRM') then S.issue('embalm: the zombie was embalmed twice') end
	end},
}
S.steps[3] = function()
	if on ~= 1 then return S.fail('gameplay.enemy_items is off') end
	if game and game:GetPartyAI() then game:ToggleAI() ai_on = true end
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
end
local NEXT = 10
for _, sc in ipairs(SCENES) do
	local t0, len = NEXT, sc.len or LEN
	for k, w in ipairs(sc.who) do
		S.steps[t0 + k * 8] = function()
			if k == 1 then c = {} end
			local x, y = S.pos(S.tno())
			S.spawnAt(w[1], x + 30 + 45 * k, y + 50, nil, '', function(id)
				c[k] = id
				for l = 0, 7 do PSTF_EvalAs(id, 'ChangeAIScript("",' .. l .. ')', 0) end
			end)
		end
		S.steps[t0 + 40 + k] = function()
			if not c[k] then return S.fail(sc.name .. ': creature ' .. k .. ' never appeared') end
			for _, res in ipairs(ALL) do PSTF_EvalAs(c[k], 'DestroyItem("' .. res .. '")', 1) end
			for _, res in ipairs(w[2]) do PSTF_EvalAs(c[k], 'GiveItemCreate("' .. res .. '",Myself,1,1,1)', 0) end
		end
		S.steps[t0 + 60 + k + (w[5] or 0)] = function()
			PSTF_SetHp(c[k], w[3], w[4])
			S.note(string.format('%s: %d %s turns hostile, %d of %d hp, holds [%s]', sc.name, k, w[1], w[3], w[4], held(k)))
			PSTF_MakeEnemy(c[k])
		end
	end
	if sc.watch then
		for t = t0 + 70, t0 + len - 10, sc.watch do
			S.steps[t] = S.steps[t] or function()
				local o = {}
				for k in ipairs(sc.who) do
					local x, y = S.pos(c[k])
					o[#o + 1] = string.format('%d at %d,%d hp %d action %s', k, x, y, hp(k), tostring((PSTF_Action(c[k], 1))))
				end
				S.note(sc.name .. ': ' .. table.concat(o, '; '))
			end
		end
	end
	S.steps[t0 + len - 6] = function()
		for k, w in ipairs(sc.who) do
			S.note(string.format('%s: %d %s hp %d holds [%s] status [%s] effects [%s]', sc.name, k, w[1], hp(k), held(k),
				select(2, PSTF_Status(c[k], 1)) or '', PSTF_StatusFxEffects and PSTF_StatusFxEffects(c[k]) or ''))
		end
		sc.check()
		for k in ipairs(sc.who) do PSTF_EvalAs(c[k], 'DestroySelf()', 1) end
	end
	NEXT = t0 + len
end
S.steps[NEXT + 5] = function()
	PSTF_FoeItems(-1, 100, 25)
	if ai_on then game:ToggleAI() end
	return S.finish('items used where they make sense')
end
