-- SPDX-License-Identifier: GPL-2.0-or-later
-- The spell area preview as a player sees it, in a turn-based fight (all-spells save 000000990): spells picked on the hotbar, the
-- real mouse moved over the world, then a click.
--   1. nothing is shown before a spell is picked, and nothing for a spell with one target (Magic Missile);
--   2. an area spell picked: the area is there, follows the mouse, and holds the foes it is moved over; the picture lies under the
--      bottom bar: off while the mouse is on it;
--   3. a splash spell held over a friend marks the friend (+);
--   4. switched off in the options: nothing; on again: back;
--   5. the click: the engine looks round the very point that was shown, with the same radius, and nothing is shown any more.
--   tools\launch.ps1 -Save 000000990 -Lua tests\ingame\spell_area_aim.lua -Env @{PSTF_TEST_TICK='1'; PSTF_AREA_LOG='1'}
--     -Until 'spell_area_aim: ok|TEST FAIL' -Close -Timeout 200
local foes = {0x180018, 0x1C001C, 0x290029, 0x1B001B}
local f, at, step, tno, friend, path, shown = 0, 0, 'start', nil, nil, {}, nil
local function note(m) PSTF_Note('spell_area_aim: ' .. m) end
local function fail(m) PSTF_Note('TEST FAIL: spell_area_aim: ' .. step .. ': ' .. m) pstfTestTick = nil end
local function go(s) step, at = s, f note(s) end
local function pick(...)
	for _, want in ipairs({...}) do
		for i, b in ipairs(pstfBar) do
			if type(b.tip) == 'string' and b.tip:find(want, 1, true) and b.on then  -- greyed out: nothing left to cast
				local per = pstfBarPerPage()
				if pstfBg3 then pstfBarPage = math.floor((i - 1) / per) + 1 end
				pstfBarClick(pstfBg3 and (i - 1) % per + 1 or i)
				return want
			end
		end
	end
end
local function area()
	local on, res, a, takes, frames, lvl = PSTF_SpellArea()
	return on == 1, res, a, takes, frames
end
local cx, cy = 0, 0
local function mouse(x, y) PSTF_Input(string.format('world %d %d', math.floor(x), math.floor(y))) end
-- the mouse from a to b over n ticks, eased
local function glide(a, b, t, n)
	local k = math.min(1, t / n) k = k * k * (3 - 2 * k)
	mouse(a[1] + (b[1] - a[1]) * k, a[2] + (b[2] - a[2]) * k)
end

function pstfTestTick()
	f = f + 1
	local t = f - at
	if f == 3 then
		tno = PSTF_PartyId(0)
		friend = PSTF_PartyId(1)
		for _, st in ipairs({'LEVEL', 'LEVEL2', 'LEVEL3'}) do C:Eval('ChangeStat(Myself,' .. st .. ',20,SET)', 0) end
		local x, y = PSTF_SpritePos(tno, 1)
		cx, cy = x + 330, y + 40
		local off = {{0, 0}, {80, 45}, {-60, 60}, {60, -50}}
		for i, id in ipairs(foes) do
			PSTF_EvalAs(id, string.format('JumpToPoint([%d.%d])', cx + off[i][1], cy + off[i][2]), 1)
		end
		return
	end
	if f == 12 then for _, id in ipairs(foes) do PSTF_MakeEnemy(id) PSTF_SetHp(id, 1000, 1000) end return end
	if f < 20 then return end
	local cur, _, _, used = PSTF_TbcCurrent()
	if cur == -1 then if f > 600 then fail('no fight') end return end
	if step == 'start' then
		if cur ~= tno then if f % 10 == 0 then PSTF_EndTurn() end if f > 3000 then fail('never his turn') end return end
		if at == 0 then at = f PSTF_CenterAt(cx - 100, cy) return end
		if t < 25 then return end
		if area() then return fail('shown with no spell in hand') end
		if pick('Magic Missile') then mouse(cx, cy) return go('single') end
		return go('single')
	end
	if cur ~= tno then return fail('the turn ended in the middle') end
	if step == 'single' and t == 12 then
		if area() then return fail('shown for Magic Missile') end
		PSTF_Input('click 3')  -- a right click lets go of the spell
	elseif step == 'single' and t == 24 then
		local name = pick('Horror', 'Stygian Ice Storm', 'Acid Storm', 'Confusion')
		if not name then
			for i, b in ipairs(pstfBar) do
				if type(b.tip) == 'string' then note((b.on and 'on  ' or 'off ') .. b.tip:gsub('\n.*', '')) end
			end
			return fail('no area spell to cast on the hotbar')
		end
		note('picked ' .. name)
		return go('follow')
	elseif step == 'follow' then
		glide({cx - 420, cy - 200}, {cx, cy + 10}, t, 60)
		if t == 14 then path[1] = {area()} end
		if t == 85 then
			local on, res, a, takes = area()
			note(string.format('%s: %s takes %s', res, a, takes))
			if not on or not path[1][1] then return fail('no area while aiming') end
			if a == path[1][3] then return fail('it does not follow the mouse') end
			for _, id in ipairs(foes) do if not takes:find(string.format('%X', id), 1, true) then return fail(string.format('%X is not marked', id)) end end
			PSTF_LightShot('pst_forever/logs/spell_area_aim.bmp', 1)
			return go('switch')
		end
	elseif step == 'switch' then
		if t == 2 then PSTF_OptSet('spellarea.preview', 0) end
		if t == 6 then if area() then return fail('still shown when switched off') end PSTF_OptSet('spellarea.preview', 1) end
		if t == 10 then if not area() then return fail('not back when switched on') end return go('style') end
	elseif step == 'style' then
		if t == 1 then PSTF_OptSet('spellarea.dim_outside', 0) end
		if t == 12 then PSTF_LightShot('pst_forever/logs/spell_area_glow.bmp', 1) end
		if t == 16 then PSTF_OptSet('spellarea.dim_outside', 1) return go('friend') end
	elseif step == 'friend' then
		if t == 2 then PSTF_Input('click 3') end
		if t == 14 then
			local name = pick('Conflagration', 'Ice Knife', 'Force Missiles', 'Elemental Strike')
			if not name then return fail('no splash spell on the hotbar') end
			note('picked ' .. name)
			local x, y = PSTF_ObjectPoint(friend)  -- those who wait for their turn stay put, so the splash goes on a friend
			mouse(x, y)
		end
		if t == 40 then
			local on, res, a, takes = area()
			note(string.format('%s: %s takes %s', res, a, takes))
			if not on or not takes:find('+', 1, true) then return fail('the friend in the splash is not marked') end
			PSTF_LightShot('pst_forever/logs/spell_area_friend.bmp', 1)
		end
		if t == 58 then PSTF_Input('click 3') end
		if t == 70 then
			pick('Horror', 'Stygian Ice Storm', 'Acid Storm', 'Confusion')
			mouse(cx + 150, cy + 20)
			return go('click')
		end
	elseif step == 'click' then
		if t == 14 then
			local on, _, a = area()
			if not on then return fail('no area before the click') end
			shown = a
			PSTF_AreaSearches()
			PSTF_Input('click 1')
		elseif t > 14 then
			local s = PSTF_AreaSearches()
			if s ~= '' then
				local x, y, r = shown:match('circle (%-?%d+),(%-?%d+) r (%d+)')
				local ex, ey, er = s:match('circle (%-?%d+),(%-?%d+) r (%d+)')
				note('shown ' .. shown .. ' engine ' .. s)
				if math.abs(x - ex) > 24 or math.abs(y - ey) > 24 or r ~= er then return fail('the engine looks elsewhere') end
				if area() then return fail('still shown after the cast') end
				PSTF_Note('spell_area_aim: ok')
				pstfTestTick = nil
			elseif t > 260 then return fail('the click cast nothing (used ' .. tostring(used) .. ')') end
		end
	end
end
