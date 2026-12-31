-- SPDX-License-Identifier: GPL-2.0-or-later
-- Settings that were off when the game started, switched on in the running game: every switch that applies at once goes
-- on, each part must then do its work in a fight, and after switching it all off again nothing of it may go on.
-- Run: tools\with_ini.ps1 -AllOff -Set 'menu.ingame_options=1','tbc.enabled=1','tbc.hud=1' -Run { tools\launch.ps1 -Save 000000126
--      -Lua tests\ingame\live_on.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'} -Until 'live_on: ok|TEST FAIL' -Close -Timeout 120 }
-- Toggle check: the prefix pstfLiveOff = true switches nothing on, so every check of a working part must fail.
local bad = {}
local function check(name, ok, got)
	PSTF_Note('live_on: ' .. (ok and 'yes ' or 'NO  ') .. name .. ' (' .. tostring(got) .. ')')
	if not ok then bad[#bad + 1] = name end
end
local function finish()
	pstfTestTick = nil
	if #bad > 0 then PSTF_Note('TEST FAIL: live_on: ' .. table.concat(bad, ', ')) else PSTF_Note('live_on: ok') end
end
if not PSTF_OptRows then PSTF_Note('TEST FAIL: live_on: the options panel is off') return end

local rows = {}
for id, num, lo, hi, live in string.gmatch(PSTF_OptRows(1), '([^;]-):(%d):(%-?%d+):(%-?%d+):(%d);') do
	-- menu.save_search and its save_scroll change the menus at the start only (live off, not on)
	if num == '0' and id ~= 'menu.save_search' and id ~= 'menu.save_scroll' and (tonumber((PSTF_OptGet(id))) or 0) == 0 then rows[#rows + 1] = id end
end
PSTF_Note('live_on: ' .. #rows .. ' switches are off; ' .. PSTF_Patches() .. ' sites written so far')

local function num(s, key) return tonumber(string.match(s or '', key .. '=(%-?%d+)')) or -1 end
local function now()
	local s = {}
	local sm = PSTF_SmoothState and PSTF_SmoothState() or ''
	s.interp, s.frames, s.ticks = num(sm, 'active'), num(sm, 'frames'), num(sm, 'ticks')
	s.light = PSTF_LightState and num(PSTF_LightState(), 'frames') or 0
	if PSTF_GoreState then s.gore, _, _, _, _, s.hits = PSTF_GoreState() end
	if PSTF_StatusFx then s.fx, s.fxp, s.quads = PSTF_StatusFx() end
	s.hd = PSTF_HiresSprites and num(PSTF_HiresSprites(), 'draws') or 0
	if PSTF_CombatText then s.lines, _, _, s.texts = PSTF_CombatText() end
	if PSTF_SaveBanner then s.shown, s.good, s.failed, s.engineLine = PSTF_SaveBanner() end
	if PSTF_InitDice then s.dice, _, s.throws = PSTF_InitDice(1) end
	return s
end

local n, i, enemy, a, b, c = 0, 0, -1, nil, nil, nil
local function stir()
	if enemy < 0 then return end
	if PSTF_GoreHit then PSTF_GoreHit(enemy, 2) end
	if PSTF_StatusFxHit then PSTF_StatusFxHit(enemy, 8, 6) end
	if PSTF_SaveTest then PSTF_SaveTest(enemy, 1) end
end

function pstfTestTick()
	n = n + 1
	if n == 10 then a = now() end
	if n > 10 and n <= 80 then  -- two a tick
		for _ = 1, 2 do
			i = i + 1
			local id = rows[i]
			if id and not pstfLiveOff then
				local st = PSTF_OptSet(id, 1)
				if st ~= 1 then check(id .. ' goes on', false, 'status ' .. tostring(st)) end
			end
		end
	end
	if n == 81 then
		if not pstfLiveOff then check('every switch was reached', i >= #rows, i .. ' of ' .. #rows) end
		enemy = PSTF_MakeEnemyNearest()
		PSTF_SetHp(enemy, 900, 900)
		local x, y = PSTF_SpritePos(enemy)
		C:Eval('MoveToPoint([' .. math.floor(x) .. '.' .. math.floor(y + 40) .. '])', 0)
	end
	if n > 90 and n % 10 == 0 and n < 300 then stir() end
	if n == 290 then
		b = now()
		check('frame interpolation runs', b.interp == 1, b.interp)
		check('it draws between ticks', b.frames - a.frames > (b.ticks - a.ticks) * 1.2, (b.frames - a.frames) .. ' frames, ' .. (b.ticks - a.ticks) .. ' ticks')
		check('lighting draws', b.light - a.light > 50, b.light - a.light)
		check('gore', (b.hits or 0) > 0, b.hits)
		check('status effects draw', (b.quads or 0) > 0, b.quads)
		check('HD creatures draw', b.hd - a.hd > 50, b.hd - a.hd)
		check('combat text', (b.texts or 0) > 0, b.texts)
		check('save banners', (b.good or 0) + (b.failed or 0) > 0, (b.good or 0) + (b.failed or 0))
		check("the engine's own save line is off", b.engineLine == 0, b.engineLine)
		check('initiative dice', (b.throws or 0) > 0, b.throws)
		local _, hook = PSTF_SameSound()
		check('one copy of a sound', hook == 1, hook)
		local chants, hooked = PSTF_CastChants()
		check('spell chants', chants == 1 and hooked == 1, tostring(chants) .. ' ' .. tostring(hooked))
		check('key scroll', PSTF_KeyScroll ~= nil and PSTF_KeyScroll() == 1, PSTF_KeyScroll and 'probe' or 'no probe')
		check('container colours', string.sub(tostring(PSTF_ContainerColors()), 1, 1) == '1', PSTF_ContainerColors())
		check('reveal button', PSTF_REVEAL == 1, PSTF_REVEAL)
		check('biography picture', PSTF_BIOPIC == 1, PSTF_BIOPIC)
		check('voices of screen texts', pstfTvOn ~= nil and pstfTvOn.quest == true and pstfTvOn.journal == true, pstfTvOn and tostring(pstfTvOn.quest))
		if pstfLiveOff then finish() end
	end
	if n == 300 then
		i = 0
		for k = #rows, 1, -1 do
			if rows[k] ~= 'tbc.turn_based' and PSTF_OptSet(rows[k], 0) ~= 1 then check(rows[k] .. ' goes off', false, 'status') end
		end
	end
	if n == 330 then b = now() end
	if n == 370 then
		c = now()
		check('interpolation is off', c.interp == 0, c.interp)
		check('lighting is off', c.light == b.light, c.light - b.light)
		check('gore is gone', (c.gore or 0) == 0, c.gore)
		check('status effects are gone', (c.fx or 0) == 0 and c.quads == b.quads, c.fx)
		check('HD creatures are off', c.hd == b.hd, c.hd - b.hd)
		check('combat text is gone', (c.lines or 0) == 0, c.lines)
		check("the engine's save line is back", c.engineLine == 1, c.engineLine)
		finish()
	end
end
