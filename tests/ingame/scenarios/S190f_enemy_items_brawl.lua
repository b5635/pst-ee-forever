-- scenario: save=000000126 env=PSTF_TBC_AUTOPARTY=1 timeout=400
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S190f ([gameplay] enemy_items): a whole brawl with nothing staged but the hit points. Thugs, a mage, a githzerai, a Dustman and
-- a zombie keep their own scripts, get their items (at twice the shipped chances, or some
-- runs have too few at level 1 to show anything) and fight the party. Turn-based; the same in real
-- time with -Env @{PSTF_TBC_NOFIGHT='1'}. Checks: everyone but the zombie had its roll, items were used, no order
-- failed, and (lib.lua) no turn got stuck. An order given in the ticks before the turn-based fight starts is cut off by it and
-- given again on the creature's own turn, so failures count from 300 ticks on. In real time the party is told to attack (its
-- own AI does not start a fight here). Notes list who held what at the start, what was left and what everybody was doing.
-- Toggle check: tools\with_ini.ps1 -Set 'gameplay.enemy_items=0' must fail it.
S.maxFrames = 2600
local on = PSTF_FoeItems()
local WHO = {{'ATHUG', 90, 40}, {'ATHUG', -90, 40}, {'THUGB1', 110, -30}, {'MAGEM1', 160, 30}, {'GITH', -130, -20},
	{'DUSTGD1', 60, 100}, {'ZOMBIE', 130, 100}}
local foes, start = {}, nil
local function count(k) return select(k, PSTF_FoeItems()) end
local function heal_party() for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end end
S.steps[4] = function() heal_party() PSTF_FoeItems(-1, 1000) end
for k, w in ipairs(WHO) do
	S.steps[8 + k * 8] = function()
		local x, y = S.pos(S.tno())
		S.spawnAt(w[1], x + w[2], y + w[3], nil, '', function(id) foes[#foes + 1] = {id = id, cre = w[1]} end)
	end
end
S.steps[200] = function()
	if #foes < #WHO then return S.fail('only ' .. #foes .. ' creatures appeared') end
	for _, f in ipairs(foes) do
		local stage, mark, may, held = PSTF_FoeStock(f.id)
		S.note(string.format('%s %s: stage %d, mark %d, may carry %d, holds [%s]', f.cre, S.hx(f.id), stage, mark, may, held))
		PSTF_SetHp(f.id, 40, 40)
	end
	for _, f in ipairs(foes) do PSTF_MakeEnemy(f.id) end
	start = {frame = S.frame, used = count(7)}
end
S.tick = function(frame)
	if on ~= 1 then return S.fail('gameplay.enemy_items is off') end
	if not start then return end
	if frame % 150 == 0 then heal_party() end
	if frame == start.frame + 300 then start.failed = count(8) end
	if PSTF_TbcCurrent() == -1 and frame % 60 == 0 then
		for i = 0, 7 do
			local p = PSTF_PartyId(i)
			if p and p ~= -1 and PSTF_Action(p, 1) == 0 then PSTF_EvalAs(p, 'Attack(NearestEnemyOf(Myself))', 0) end
		end
	end
	if (frame - start.frame) % 300 == 0 then
		local t = {}
		for _, f in ipairs(foes) do
			local _, _, hp = PSTF_SpritePos(f.id, 1)
			t[#t + 1] = string.format('%s hp %s action %s', f.cre, tostring(hp), tostring((PSTF_Action(f.id, 1))))
		end
		S.note(string.format('%d ticks: %s', frame - start.frame, table.concat(t, ', ')))
	end
	local alive = 0
	for _, f in ipairs(foes) do
		if S.dead(f.id) then f.dead = true end
		if not f.dead then
			alive = alive + 1
			if frame == start.frame + 300 and f.cre ~= 'ZOMBIE' then
				local stage, mark = PSTF_FoeStock(f.id)
				if PSTF_TbcCurrent() == -1 and (stage ~= 3 or mark ~= 1) then
					S.issue(string.format('%s: stage %d, mark %d after 300 ticks', f.cre, stage, mark))
				end
			end
		end
	end
	if alive == 0 or frame >= start.frame + 2000 then
		local used, failed = count(7) - start.used, count(8) - (start.failed or 0)
		S.note(string.format('%d ticks, %d foes left, %d items used, %d orders failed', frame - start.frame, alive, used, failed))
		for _, f in ipairs(foes) do
			if not f.dead then S.note(string.format('%s left over holds [%s]', f.cre, select(4, PSTF_FoeStock(f.id)))) end
		end
		if used == 0 then S.issue('nobody used an item') end
		if failed > 0 then S.issue(failed .. ' item order(s) failed') end
		PSTF_FoeItems(-1, 100)
		return S.finish('brawl')
	end
end
