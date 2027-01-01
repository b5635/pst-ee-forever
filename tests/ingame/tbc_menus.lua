-- SPDX-License-Identifier: GPL-2.0-or-later
-- A turn-based fight waits while a menu screen is up: every menu is opened in a party member's turn with Blessing (30 s,
-- SPPR101) on the protagonist. The buff must have the same ticks left when the world is back, the turn and the feet must be
-- the same, and the world clock must not have moved. The map alone starts the clock again by itself (30 s on it ended the
-- buff), and every change of screen takes a tick off the clock (nine ended the fight as "a game was loaded"). Last, the map
-- in an enemy's turn: it stands still. All menus are tried before it says what failed.
--   tools\launch.ps1 -Save 000000126 -Lua tests\ingame\tbc_menus.lua -Env @{PSTF_TEST_TICK='1'} -Until 'tbc_menus: ok|TEST FAIL' -Close -Timeout 150
local thugs = {0x180018, 0x140014, 0x1C001C}
local tno = PSTF_PartyId(0)
local function eng() return e:GetActiveEngine() end
local function panel(n) return function() eng():OnLeftPanelButtonClick(n) end end
local function screen(f) return function() eng():SelectEngine(f()) end end
local home = screen(function() return worldScreen end)
-- name, frames it stays open, how it opens, how it closes
local menus = {
	{'map', 45, panel(1), home},
	{'journal', 45, panel(2), home},
	{'inventory', 45, panel(3), home},
	{'record', 45, panel(4), home},
	{'mage spells', 45, panel(5), home},
	{'priest spells', 45, panel(6), home},
	{'game menu (Escape)', 45, function() PSTF_Input('key escape') end, function() PSTF_Input('key escape') end},
	{'map, then the game menu', 60, panel(1), home, mid = {[25] = function() eng():OnLeftPanelButtonClick(7) end}},
	{'our options window', 70, screen(function() return optionsScreen end), home, mid = {[20] = function() Infinity_PushMenu('PSTF_OPTIONS') end,
		[50] = function() Infinity_PopMenu('PSTF_OPTIONS') end}},
	{'options', 45, screen(function() return optionsScreen end), home},
	-- the save screen opens from the options screen only, and goes back to it
	{'save', 100, screen(function() return optionsScreen end), home, mid = {[20] = function() optionsScreen:SaveGame(0) end,
		[75] = function() if Infinity_IsMenuOnStack('SAVE') then saveScreen:OnMainCancelButtonClick() end end}},
	{'map, 30 seconds', 960, panel(1), home},
	-- from one menu to the next, twelve times: each one takes a tick off the clock
	{'menu to menu', 150, function() end, home, hop = true},
}
local frames, step, at, k, was, bad = 0, 'start', 0, 1, nil, {}
local function note(s) PSTF_Note('tbc_menus: ' .. s) end
local function fail(s) PSTF_Note('TEST FAIL: tbc_menus: ' .. s) pstfTestTick = nil end
local function go(s) step, at = s, frames end
local function left()  -- the longest timed effect of Blessing on the protagonist
	local best = -1
	for l in PSTF_Effects(tno):gmatch('130:4096:(-?%d+)') do  -- not its glow (op 9): that one goes by real time
		if tonumber(l) > best then best = tonumber(l) end
	end
	return best
end
local function icon()
	local _, list = PSTF_Status(tno, 1)
	return tonumber((list or ''):match('SPPR101 %S+ %S+ r(%d+)')) or 0
end
local function look()
	local id, round, party, used, _, ft = PSTF_TbcCurrent()
	return {id = id, round = round, party = party, used = used, ft = ft, left = left(), icon = icon(), clock = PSTF_WorldTicks()}
end
local function text(s)
	return string.format('turn of %s round %d, %.1f ft, buff %d ticks, icon r%d, clock %d', s.id == -1 and 'nobody' or string.format('%X', s.id), s.round, s.ft or -1, s.left, s.icon, s.clock)
end
function pstfTestTick()
	frames = frames + 1
	local since = frames - at
	if step == 'start' and frames == 5 then
		PSTF_SharedTurns(0)
		for _, t in ipairs(thugs) do PSTF_MakeEnemy(t) end
		go('fight')
	elseif step == 'fight' then
		local id, _, party = PSTF_TbcCurrent()
		if party and id ~= -1 then
			PSTF_EvalAs(id, 'ActionOverride(Player1,ApplySpellRES("SPPR101",Myself))')
			if id ~= tno then PSTF_EndTurn() return end
			PSTF_EvalAs(tno, 'ApplySpellRES("SPPR101",Myself)')
			go('blessed')
		elseif since > 3000 then return fail('no turn of the protagonist') end
	elseif step == 'blessed' and since == 60 then
		go('open')
	elseif step == 'open' then
		local m = menus[k]
		if not m then
			PSTF_EndTurn()
			return go('foe')
		end
		if since == 1 then PSTF_EvalAs(tno, 'ApplySpellRES("SPPR101",Myself)') end  -- a fresh one for each menu
		if since == 30 then
			was = look()
			if was.id ~= tno then return fail(m[1] .. ': not the protagonist\'s turn before it opens: ' .. text(was)) end
			m[3]()
			go('wait')
		end
	elseif step == 'wait' then
		local m = menus[k]
		if m.mid and m.mid[since] then m.mid[since]() end
		if m.hop and since % 10 == 1 and since < 125 then eng():OnLeftPanelButtonClick(3 + math.floor(since / 10) % 2) end
		if since == 30 and m[1] == 'journal' and pstfTbc.hideJournal then  -- [tbc] hide_journal closes it at once
			k = k + 1
			return go('open')
		end
		if since == 30 and eng() == worldScreen then
			bad[#bad + 1] = m[1] .. ' did not open'
			note(bad[#bad])
			k = k + 1
			return go('open')
		end
		if since == m[2] then
			note(m[1] .. ': still up: ' .. text(look()))
			m[4]()
			go('back')
		end
	elseif step == 'back' and since == 20 then
		local m, now = menus[k], look()
		note(m[1] .. ': before ' .. text(was))
		note(m[1] .. ': after  ' .. text(now))
		local why = {}
		if eng() ~= worldScreen then return fail(m[1] .. ' did not close') end
		if now.id ~= was.id or now.round ~= was.round then why[#why + 1] = 'turn or round changed' end
		if now.left ~= was.left or now.icon ~= was.icon then why[#why + 1] = 'buff ' .. was.left .. ' -> ' .. now.left end
		if math.abs((now.ft or 0) - (was.ft or 0)) > 0.01 then why[#why + 1] = 'feet changed' end
		if now.clock - was.clock > 20 then why[#why + 1] = 'the world ran ' .. (now.clock - was.clock) .. ' ticks' end
		if #why > 0 then bad[#bad + 1] = m[1] .. ': ' .. table.concat(why, ', ') end
		if now.id ~= tno then return fail(table.concat(bad, ' | ')) end
		k = k + 1
		go('open')
	elseif step == 'foe' then
		local id, _, party = PSTF_TbcCurrent()
		if since > 3000 then return fail('no turn of an enemy') end
		if id ~= -1 and party then PSTF_EndTurn() end
		if id == -1 or party then return end
		panel(1)()
		was = {id = id}
		go('foe map')
	elseif step == 'foe map' then
		if since == 10 then was.x, was.y = PSTF_SpritePos(was.id, 1) was.clock = PSTF_WorldTicks() end
		if since == 90 then
			local x, y = PSTF_SpritePos(was.id, 1)
			local id, ran = PSTF_TbcCurrent(), PSTF_WorldTicks() - was.clock
			note(string.format('map in the turn of %X: %d,%d -> %d,%d, the world ran %d ticks', was.id, was.x, was.y, x, y, ran))
			if id ~= was.id or x ~= was.x or y ~= was.y or ran ~= 0 then bad[#bad + 1] = 'map in an enemy turn: it went on' end
			home()
			go('foe back')
		end
	elseif step == 'foe back' then  -- and then the fight goes on: somebody else's turn comes
		if PSTF_TbcCurrent() ~= was.id then
			if #bad > 0 then return fail(table.concat(bad, ' | ')) end
			note('ok') pstfTestTick = nil
		elseif since > 1500 then return fail('the fight did not go on after the map') end
	end
end
