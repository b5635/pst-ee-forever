-- SPDX-License-Identifier: GPL-2.0-or-later
-- Combat mode switch ([tbc] turn_based, the mode button above the turn strip, Lua PSTF_CombatMode), Hive save 000000126:
--   1. a hostile thug beside the Nameless One starts a turn-based fight;
--   2. a real click on the mode button (PSTF_Input at pstfModeAt) hands the fight back at once: real time, the
--      button says "Real-time combat", turn_based_exit.wav played (6th PSTF_CombatMode value), and with the thug still hostile and near no fight starts for 200 ticks
--      (the toggle check: turn-based would start one within a few ticks);
--   3. real time: hovering the thug's feet shows "NN%" next to the cursor for the selected party member
--      ([tbc] realtime_hit_chance), and nothing with it off;
--   4. PSTF_CombatMode(1) switches back: the fight starts again, and no sound (only
--      the button plays one). The mode the game started in (the player's ini) is put back at the end, pass or fail.
--   tools\with_ini.ps1 -Set 'tbc.dice_panel=1' -Run { tools\launch.ps1 -Save 000000126 -Lua tests\ingame\tbc_mode.lua -Env @{PSTF_TEST_TICK='1'}
--     -Until 'tbc_mode: ok|TEST FAIL' -Close -Timeout 300 }
local thug = 0x180018
local f, step, at, tno, start = 0, 0, 0, nil, nil
local function fail(m) PSTF_Note('TEST FAIL: tbc_mode: ' .. m) PSTF_HoverAt(-1, -1) PSTF_CombatMode(start or 1, 'tbc_mode test: put back') pstfTestTick = nil end
local function mode() return (PSTF_CombatMode()) end
local function keepAlive()
	for _, id in ipairs({thug, tno}) do
		local _, _, h = PSTF_SpritePos(id, 1)
		if h and h > 0 and h < 40 then PSTF_SetHp(id, 90) end
	end
end
function pstfTestTick()
	f = f + 1
	if f == 2 then
		tno = PSTF_PartyId(0)
		start = mode():match('^1 ') and 1 or 0
		if start == 0 then PSTF_CombatMode(1, 'tbc_mode test') end  -- the player chose real time: turn-based for the test
		local x, y = PSTF_SpritePos(tno, 1)
		PSTF_EvalAs(thug, string.format('JumpToPoint([%d.%d])', math.floor(x + 30), math.floor(y)), 1)
		return
	end
	if f == 6 then PSTF_MakeEnemy(thug) return end
	if f < 8 then return end
	keepAlive()
	local cur = PSTF_TbcCurrent()
	if step == 0 then
		if cur ~= -1 then
			step, at = 1, f
			PSTF_Note('tbc_mode: fight started (' .. mode() .. ')')
		elseif f > 400 then
			return fail('no fight started')
		end
		return
	end
	if step == 1 and f - at > 400 then return fail('the mode button never showed (an attack roll on screen the whole time?)') end
	if step == 1 and f - at >= 20 and pstfModeShown() then  -- hidden while an attack roll shows
		local a = pstfModeAt
		if not a then return fail('the mode button was never laid out') end
		if pstfModeText() ~= 'Turn-based combat' then return fail('the button says ' .. pstfModeText() .. ', not Turn-based combat') end
		PSTF_Input(string.format('move %d %d; click 1; wait 50; move 40 40', a[1] + math.floor(a[3] / 2), a[2] + math.floor(a[4] / 2)))
		PSTF_Note(string.format('tbc_mode: clicking the mode button at %d,%d', a[1] + math.floor(a[3] / 2), a[2] + math.floor(a[4] / 2)))
		step, at = 2, f
		return
	end
	if step == 2 then
		if cur == -1 and mode():match('^0 ') then
			if pstfModeText() ~= 'Real-time combat' then return fail('real time but the button says ' .. pstfModeText()) end
			if not mode():match(' 1$') then return fail('the button click played no exit sound: ' .. mode()) end
			PSTF_Note('tbc_mode: real time after ' .. (f - at) .. ' ticks (' .. mode() .. ')')
			step, at = 3, f
		elseif f - at > 120 then
			return fail('the click did not switch to real time: ' .. mode())
		end
		return
	end
	if step == 3 then
		if cur ~= -1 then return fail('a fight started in real time') end
		if f - at == 200 then
			PSTF_Note('tbc_mode: 200 ticks in real time with the thug hostile and near, no fight')
			local tx, ty = PSTF_SpritePos(thug, 1)
			PSTF_HoverAt(tx, ty)
			step, at = 4, f
		end
		return
	end
	if step == 4 and f - at == 30 then
		local on, txt = pstfHovHitOn(), pstfHovHitOn() and pstfHovHit() or ''
		PSTF_Note(string.format('tbc_mode: real time hover on the thug -> card %s, chance at cursor %s "%s"', tostring(pstfHov.on),
			tostring(on), txt))
		if not pstfHov.on then return fail('no hover card in real time') end
		if not on or not txt:match('^%d+%%$') then return fail('no hit chance by the cursor in real time') end
		PSTF_OptSet('tbc.realtime_hit_chance', 0)
		step, at = 5, f
		return
	end
	if step == 5 and f - at == 30 then
		local on = pstfHovHitOn()
		PSTF_OptSet('tbc.realtime_hit_chance', 1)
		if on then return fail('realtime_hit_chance=0 still shows the chance') end
		PSTF_HoverAt(-1, -1)
		PSTF_CombatMode(1, 'tbc_mode test')
		step, at = 6, f
		return
	end
	if step == 6 then
		if cur ~= -1 then
			PSTF_Note('tbc_mode: turn-based again, fight back after ' .. (f - at) .. ' ticks (' .. mode() .. ')')
			if not mode():match(' 1$') then return fail('switching back by the probe played a sound: ' .. mode()) end
			PSTF_RollProbe(0, 1, 14)  -- the attack die's box: the button goes while it shows
			step, at = 65, f
			return
		elseif f - at > 300 then
			return fail('no fight after switching back to turn-based')
		end
	end
	if step == 65 and f - at == 5 then
		PSTF_Note('tbc_mode: attack roll on screen -> mode button shown ' .. tostring(pstfModeShown()))
		if pstfModeShown() then return fail('the mode button shows while the attack roll plays') end
		step, at = 66, f
		return
	end
	if step == 66 then  -- back once the roll's box is gone
		if pstfModeShown() then
			PSTF_Note('tbc_mode: mode button back ' .. (f - at) .. ' ticks after the roll')
			if start == 0 then PSTF_CombatMode(0, 'tbc_mode test: put back') end
			step, at = 7, f
		elseif f - at > 600 then
			return fail('the mode button never came back after the attack roll')
		end
		return
	end
	if step == 7 and mode():match('^' .. start .. ' ') then
		PSTF_Note('tbc_mode: ok (the mode it started in is back: ' .. mode() .. ')')
		pstfTestTick = nil
	end
end
