-- SPDX-License-Identifier: GPL-2.0-or-later
-- A curse whose effects carry no spell name keeps its icon while menus open and close in a turn-based fight, and no fade sound
-- plays: a menu takes a tick or two off the world clock, which looked like a loaded game (player's save "enter crypt get cursed").
-- With that save it walks into the crypt first; its skeleton priest (elsewhere a Hive thug) casts Curse in its own turn.
--   tools\launch.ps1 -Save 000000126 -Lua tests\ingame\menu_curse.lua -Env @{PSTF_TEST_TICK='1'} -Until 'menu_curse: ok|TEST FAIL' -Close -Timeout 120
local frames, step, at, k, victim, sounds, bad, caster, trips = 0, 'start', 0, 1, nil, 0, {}, nil, 0
local function note(s) PSTF_Note('menu_curse: ' .. s) end
local function fail(s) PSTF_Note('TEST FAIL: menu_curse: ' .. s) pstfTestTick = nil end
local function go(s) step, at = s, frames note('step ' .. s) end
local function eng() return e:GetActiveEngine() end
local function icon(id)
	local _, list = PSTF_Status(id, 1)
	return tonumber((list or ''):match('SPPR103 %S+ %S+ r(%d+)')) or 0
end
local function wearOffs() local _, _, n = PSTF_StatusSounds() return n or 0 end
local menus = {
	{'options', function() eng():OnLeftPanelButtonClick(7) end},
	{'inventory', function() eng():OnLeftPanelButtonClick(3) end},
	{'map', function() eng():OnLeftPanelButtonClick(1) end},
	{'record', function() eng():OnLeftPanelButtonClick(4) end},
}
-- The options five times more, each opened at another moment: a menu takes one or two ticks off, and only two at one look showed it.
for i = 1, 5 do menus[#menus + 1] = menus[1] end
function pstfTestTick()
	frames = frames + 1
	local since = frames - at
	if since > 2400 then return fail('stuck at step ' .. step) end
	if step == 'start' and frames == 20 then
		PSTF_SharedTurns(0)
		if PSTF_AreaRes() == 'AR1400' then
			local x, y = PSTF_SpritePos(PSTF_PartyId(0), 1)
			local best, d
			for id, name, tx, ty in PSTF_Regions(4000):gmatch('(%d+):travel:%d:%d:([^:]*):[^:]*:(%-?%d+),(%-?%d+)') do
				local q = (tx - x) ^ 2 + (ty - y) ^ 2
				if not d or q < d then d, best = q, {id = tonumber(id), name = name, x = tonumber(tx), y = tonumber(ty)} end
			end
			if not best then return fail('no way into the crypt') end
			note('into ' .. best.name)
			PSTF_CenterAt(best.x, best.y)
			game:SelectAll()
			PSTF_ClickObject(best.id, best.x, best.y)
			return go('travel')
		end
		for _, t in ipairs({0x180018, 0x140014}) do PSTF_MakeEnemy(t) end
		go('fight')
	elseif step == 'travel' then
		if PSTF_AreaRes() ~= 'AR1400' and eng() == worldScreen then go('fight') end
	elseif step == 'fight' then
		for i = 0, 5 do local p = PSTF_PartyId(i) if p and p ~= -1 then
			if since % 60 == 1 then PSTF_SetHp(p, 200, 200) end
			if icon(p) > 2 and not victim then victim = p end
		end end
		local id, _, party = PSTF_TbcCurrent()
		if id == -1 then return end
		if victim and party then
			sounds = wearOffs()
			note(string.format('%X is cursed, icon r%d', victim, icon(victim)))
			return go('open')
		end
		if since % 15 ~= 0 then return end
		if party then PSTF_EndTurn()
		elseif not victim and caster ~= id then
			caster = id
			PSTF_EvalAs(id, 'SpellNoDec(NearestEnemyOf(Myself),1103)', 1)
		end
	elseif step == 'open' and since == 12 + k * 5 % 9 then
		was = icon(victim)
		menus[k][2]()
		go('in ' .. menus[k][1])
	elseif step:sub(1, 3) == 'in ' then
		if since == 24 then
			if eng() == worldScreen then return fail(menus[k][1] .. ' did not open') end
			inside = icon(victim)
			eng():SelectEngine(worldScreen)
		elseif since == 42 then
			local now, n = icon(victim), wearOffs()
			note(string.format('%s: icon r%d, r%d inside, r%d after, fade sounds %d', menus[k][1], was, inside, now, n - sounds))
			if inside ~= was or now ~= was or n ~= sounds then bad[#bad + 1] = menus[k][1] end
			sounds = n
			k = k + 1
			if menus[k] then return go('open') end
			if #bad > 0 then return fail('the curse faded in: ' .. table.concat(bad, ', ')) end
			note('ok') pstfTestTick = nil
		end
	end
end
