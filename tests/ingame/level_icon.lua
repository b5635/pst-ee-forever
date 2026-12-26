-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test of the level-up icon ([menu] level_up_corner, src/modules/menu/level_icon.h): party members get experience, their
-- icon shows, the live switch moves it from its own spot to the portrait's top right corner and back, and a real click on it in
-- the corner opens the Level Up screen. Works in every layout; the shots show the place.
-- Run: tools\launch.ps1 -Save 000000200 -Lua tests\ingame\level_icon.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1';
--      PSTF_CMD_DIR='D:\pst-ee-forever\build\tmp'} -Until 'level_icon: ok|TEST FAIL' -Close -Timeout 90
-- The other layouts: under tools\with_ini.ps1 -Set 'tbc.bg3_layout=0' (classic bar), and 'tbc.bg3_layout=0','party.enabled=0','mp.enabled=0',
-- 'menu.ingame_options=0','menu.level_up_corner=1' with save 000000126 (the game's own bar). Shots logs\level_icon_{off,on}.bmp. With Argent77's Level-Up Icon Tweaks installed the
-- icon is in the corner with the switch off too: first line pstfLvlOff = 'corner'.
local want = pstfLvlOff or 'bar'
local function note(s) PSTF_Note('level_icon: ' .. s) end
local function fail(s) PSTF_Note('TEST FAIL: level_icon: ' .. s) pstfDlgTest = nil end
local steps, at, t = {}, 1, Infinity_GetClockTicks()
local function add(ms, f) steps[#steps + 1] = {ms, f} end
local pre, home, places, last = nil, {}, {}, 0

-- icon, portrait and health bar of member p in the menu's own px
local function rects(p)
	local l = {Infinity_GetArea(pre .. 'Lvl' .. p)}
	if pre == 'pstfLvl' then
		l = {Infinity_GetArea('pstfLvl' .. p)}
		return l, {344 + 85 * p, 4, 74, 58}, {342 + 85 * p, 64, 78, 16}
	end
	return l, {Infinity_GetArea(pre .. 'Pic' .. p)}, {Infinity_GetArea(pre .. 'Hp' .. p)}
end
local function inside(a, b) return a[1] >= b[1] and a[2] >= b[2] and a[1] + a[3] <= b[1] + b[3] and a[2] + a[4] <= b[2] + b[4] end
local function place(p)
	local l, f, h = rects(p)
	if not l[1] then return 'no icon' end
	if inside(l, f) then return f[1] + f[3] - l[1] - l[3] <= 2 and l[2] - f[2] <= 2 and 'corner' or 'face' end
	return inside(l, h) and 'bar' or 'outside'
end
local function all(expect)
	for p = 0, last do
		local at = place(p)
		if at ~= expect then local l = rects(p) return fail(('member %d: icon at %s (%s), not in the %s'):format(p, at, table.concat(l, ','), expect)) end
	end
	note((last + 1) .. ' icons: ' .. expect)
	return true
end
-- without the in-game options panel there is no live switch: its variable
local function switch(v) if PSTF_OptSet then PSTF_OptSet('menu.level_up_corner', v) else PSTF_LVLTOP = v end end
local function shot(name) if PSTF_Shot then PSTF_Shot('pst_forever/logs/level_icon_' .. name .. '.bmp') end end

add(1500, function()
	pre = pstfPortLayout and 'pstfPort' or pstfBarFit and 'pstfClassic' or pstfLvlFit and 'pstfLvl' or nil
	if not pre then return fail('no layout of ours has the icon (level_up_corner and ingame_options both off?)') end
	last = Infinity_GetNumCharacters() - 1
	note('layout ' .. pre .. ', ' .. (last + 1) .. ' members')
	switch(0)
	if worldScreen:CheckIfPaused() then note('the world was paused') worldScreen:TogglePauseGame(true) end  -- queued actions need world ticks
	for p = 0, last do PSTF_EvalAs(PSTF_PartyId(p), 'AddXPObject(Myself,3000000)') end
	return true
end)
add(1500, function()
	local can = 0
	for p = 0, last do
		local v = Infinity_CanLevelUp(p)
		if v and v ~= 0 then can = can + 1 end
	end
	if can == 0 and Infinity_GetClockTicks() - t < 10000 then return end
	if can == 0 then return fail('nobody can level up, world paused: ' .. tostring(worldScreen:CheckIfPaused())) end
	note(can .. ' members can level up')
	return all(want)
end)
add(100, function() shot('off') return true end)
add(400, function() switch(1) return true end)
add(300, function() return all('corner') end)
add(100, function() shot('on') return true end)
add(400, function() switch(0) return true end)
add(300, function() return all(want) end)
add(100, function() switch(1) return true end)
add(500, function()
	for p = 0, last do
		local v = Infinity_CanLevelUp(p)
		if v and v ~= 0 then
			local l = rects(p)
			local sw, sh = Infinity_GetScreenSize()
			local dx, dy = 0, 0
			if pre ~= 'pstfPort' then dx, dy = math.floor((sw - 1024) / 2), sh - 85 end
			note('click on the icon of member ' .. p)
			PSTF_Input(('move %d %d; wait 150; click 1'):format(l[1] + l[3] / 2 + dx, l[2] + l[4] / 2 + dy))
			return true
		end
	end
end)
add(1500, function()
	switch(0)
	shot('click')
	if not Infinity_IsMenuOnStack('CHARGEN_PROFICIENCIES') then return fail('the click did not open the Level Up screen') end
	note('the click opened the Level Up screen')
	return true
end)

function pstfDlgTest()
	local s = steps[at]
	if not s then note('ok') pstfDlgTest = nil return end
	if Infinity_GetClockTicks() - t < s[1] then return end
	if s[2]() then at, t = at + 1, Infinity_GetClockTicks() end
end
