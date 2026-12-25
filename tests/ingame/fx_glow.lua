-- SPDX-License-Identifier: GPL-2.0-or-later
-- How bright spell effects come out with the mod against the original game, on the same frame: each spell is cast, the game is
-- paused at moments of its effect and one full-size shot is taken per look. Shots: pst_forever\logs\glow_<RES>_<n>_<look>.bmp;
-- `python -I tools/hires/glow_check.py [--sheet OUT.png]` compares them (burnt-out share against the original's) and fails
-- when the mod's picture is blown out.
--   tools\launch.ps1 -Save 000000990 -Lua tests\ingame\fx_glow.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'}
--     -Until 'fx_glow: ok|TEST FAIL' -Close -Timeout 300
-- Prefix: pstfGlowList = {{caster, RES, id, BAM drawn, {ms after it shows, ..}}, ..}, pstfGlowLooks = {{name, {key, value, ..}}, ..}
-- (PSTF_LightSet keys), pstfGlowNight = true (the save's own hour), pstfGlowSpawn = 'CHIGH' (the target; for a save with nobody about).
local list = pstfGlowList or {
	{'Grace', 'SPPR204', 1204, 'SP24SPHM', {300, 700, 1100}},
	{'Nameless', 'SPWI107', 2107, 'S002', {150, 500}},
	{'Nameless', 'SPWI506', 2506, 'S056', {600, 2500, 5000}},
}
local looks = pstfGlowLooks or {{'mod', {}}}
local shipped = {fx_soften = 0, fx_boost = 5, bloom = 1, bloom_strength = 25, emissive = 1, fx_lights = 1, key_shadow_strength = 60, sprite_shadow_strength = 75}
local f, foe, who, step, shot, at, state, look, sub, tod, tries = 0, nil, {}, 1, 1, 0, 'start', 0, 0, nil, 0
local cx, cy
local function now() return Infinity_GetClockTicks() end
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) pstfDlgTest = nil end
local function go(s) state, at = s, now() end
local function pause(on)
	if worldScreen:CheckIfPaused() ~= on then worldScreen:TogglePauseGame(true) end
end
local function member(name)
	local i = 0
	for v in PSTF_PartyNames():gmatch('[^,]+') do
		if v == name then return PSTF_PartyId(i), i end
		i = i + 1
	end
end
local was = {}
local function original(on)
	PSTF_LightDebug(on and 4 or 0)
	PSTF_HiresEffects(on and 0 or 1)
	PSTF_HiresSprites(on and 0 or 1)
end
was.fx_edge = 1
local function set(l, on)
	for i = 1, #l[2], 2 do
		local k = l[2][i]
		if on then PSTF_LightSet(k, l[2][i + 1]) else PSTF_LightSet(k, was[k]) end
	end
end
function pstfDlgTest()
	f = f + 1
	local t = now() - at
	if state == 'start' then
		if f < 30 then return end
		for k, v in pairs(shipped) do was[k] = tonumber((PSTF_OptGet('lighting.' .. k))) or v end
		for _, s in ipairs(list) do
			local id, i = member(s[1])
			if not id then return fail('no ' .. s[1] .. ': use the all-spells save') end
			who[s[1]] = id
			for _, st in ipairs({'LEVEL', 'LEVEL2', 'LEVEL3'}) do C:Eval('ChangeStat(Myself,' .. st .. ',20,SET)', i) end
		end
		if pstfGlowSpawn then
			local x, y = PSTF_SpritePos(PSTF_PartyId(0), 1)
			C:Eval(string.format('CreateCreature("%s",[%d.%d],0)', pstfGlowSpawn, x + 190, y - 40), 0)
		end
		tod = PSTF_LightGlobal()
		if not pstfGlowNight then C:Eval('DayNight(12)', 0) end
		PSTF_EffectMotion(0)
		go('day')
	elseif state == 'day' then
		if pstfGlowNight and t > 1000 or PSTF_LightGlobal() ~= tod or t > 20000 then
			PSTF_Note(string.format('fx_glow: tint %06X', PSTF_LightGlobal()))
			go('place')
		end
	elseif state == 'place' then
		foe = foe or PSTF_MakeEnemyNearest()
		PSTF_SetHp(foe, 1000, 1000)
		cx, cy = PSTF_SpritePos(foe, 1)
		PSTF_EvalAs(foe, 'ChangeAIScript("",0)', 1)
		PSTF_EvalAs(foe, 'ClearAllActions()', 1)
		PSTF_EvalAs(who[list[step][1]], string.format('JumpToPoint([%d.%d])', cx - 180, cy + 40), 1)
		go('cast')
	elseif state == 'cast' then
		if t < 700 then return end
		PSTF_CenterAt(cx, cy)
		PSTF_EvalAs(who[list[step][1]], 'SpellNoDec(NearestEnemyOf(Myself),' .. list[step][3] .. ')', 1)
		go('wait')
	elseif state == 'wait' then
		local last = PSTF_HiresEffects():match('last=(%w+)') or ''
		if t > 200 and last:sub(1, #list[step][4]) == list[step][4] then shot = 1 go('run') return end
		if t > 12000 then
			tries = tries + 1
			if tries > 2 then return fail(list[step][2] .. ' drew no ' .. list[step][4]) end
			go('place')
		end
	elseif state == 'run' then
		local ms = list[step][5][shot]
		if not ms then
			if t > 7000 then
				step, tries = step + 1, 0
				if not list[step] then
					PSTF_Note('fx_glow: ok')
					pstfDlgTest = nil
					return
				end
				go('place')
			end
			return
		end
		if t >= ms then
			pause(true)
			look, sub = 0, 0
			state = 'shoot'
		end
	elseif state == 'shoot' then
		sub = sub + 1
		local l = looks[look]
		if sub == 1 then
			if look == 0 then original(true) else set(l, true) end
		elseif sub == 8 then
			PSTF_LightShot(string.format('pst_forever/logs/glow_%s_%d_%s.bmp', list[step][2], shot, look == 0 and 'original' or l[1]), 1)
		elseif sub == 10 then
			if look == 0 then original(false) else set(l, false) end
			look, sub = look + 1, 0
			if not looks[look] then
				pause(false)
				at = now() - list[step][5][shot]
				shot, state = shot + 1, 'run'
			end
		end
	end
end
