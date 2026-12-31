-- scenario: save=000000126 env=PSTF_TBC_AUTOPARTY=1 timeout=600
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S192c ([gameplay] weapon_actions): creatures without a weapon. Three vargouilles of 14, 40 and 200 hit points bite (Chomp, with 0, 2
-- and 3 uses), a wererat of 200 claws or bites (3 uses). Checks: each offers what it should, and at least two actions are chosen and
-- swung by themselves.
-- Toggle check: tools\with_ini.ps1 -Set 'gameplay.weapon_actions=0' must fail it.
--   tools\scenario.ps1 -Id S192c
S.maxFrames = 6000
local PLAN = {{'Varg', 14, 'bite chomp=0'}, {'Varg', 40, 'bite chomp=2'}, {'Varg', 200, 'bite chomp=3'}, {'Mantuok', 200, 'claw rend=3', 'bite chomp=3'}}
local ids = {}
local function ai() local _, _, _, n = PSTF_WeaponActs(S.tno()) local t = {} for v in string.gmatch(n, '(%d+)') do t[#t + 1] = tonumber(v) end return t[10], t[2] end
S.steps[4] = function() PSTF_CombatMode(0) for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 500, 500) end end end
for k, p in ipairs(PLAN) do
	S.steps[k * 20] = function() ids[k] = S.ids() S.spawn(p[1], 60 + 30 * k, 60 - 30 * k) end
	S.steps[k * 20 + 16] = function()
		local id = S.newIn(ids[k])
		if id == -1 then return S.issue(p[1] .. ' did not appear') end
		p.id = id
		PSTF_SetHp(id, p[2], p[2])
	end
end
-- real time until all four are there (a fight holds whoever would create the next one), and their hit points have settled
S.steps[110] = function()
	PSTF_CombatMode(1)
	for _, p in ipairs(PLAN) do
		if p.id then
			PSTF_MakeEnemy(p.id)
			local on, what = PSTF_WeaponActs(p.id)
			if on ~= 1 then return S.fail('gameplay.weapon_actions is off') end
			if what ~= p[3] and what ~= p[4] then S.issue(string.format('%s with %d hit points: %s, wanted %s', p[1], p[2], what, p[3])) end
		end
	end
end
S.tick = function(frame, cur)
	if frame < 130 or frame % 60 ~= 0 then return end
	local chosen, swung = ai()
	if chosen >= 2 and swung >= 2 then return S.finish(string.format('%d chosen, %d swung', chosen, swung)) end
	if frame >= S.maxFrames - 60 then S.issue(string.format('only %d chosen, %d swung', chosen, swung)) S.finish('time') end
end
