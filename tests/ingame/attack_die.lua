-- SPDX-License-Identifier: GPL-2.0-or-later
-- Attack die ([tbc] dice_panel, attack_die.h) in a real fight with the 8-member party (the portrait column
-- runs down to the bar): the die spins from the attack animation's start (never while the attacker moves) and stops on the engine's roll within 300 ms (6+ real rolls, no spin over 2.9 s without one); it is
-- drawn by GL (no BAM fallback), its panel sits right of the portraits and above the bar, and probe rolls
-- show the critical colours (nat 20 gold, nat 1 red).
-- Run: tools\with_ini.ps1 -Set 'tbc.dice_panel=1' -Run { tools\launch.ps1 -Save 000000200 -Lua tests\ingame\attack_die.lua -Env @{PSTF_TEST_TICK='1';
--      PSTF_TBC_AUTOPARTY='1'; PSTF_SHOT_DIR='<dir>'; PSTF_SHOT_EVERY_MS='400'} -Until 'attack_die: ok|TEST FAIL' -Close -Timeout 300 }
-- Log: `tbc: attack die spins: X swings at Y`, `tbc: attack die: X -> Y: d20 N + M = T, Hit (...)`.
local f, enemy = 0, -1
local probe = 0      -- frame the probe rolls start (after enough real rolls were seen)
local lastRolls, rollAt, spinAt, worstStop, worstSpin = 0, nil, nil, 0, 0  -- ms (Infinity_GetClockTicks)
local WANT = 6
local spinPos, probeStep, probeRolls = nil, nil, 0  -- {id, x, y} of the active creature while the die spins
local function fail(msg) PSTF_Note('TEST FAIL: attack_die: ' .. msg) pstfTestTick = nil end
local function state()
	local s = PSTF_AttackDie()
	local ph, roll, total, look, settled, alpha, spins, rolls, draws, fails, rect =
		s:match('^(%a+) (%-?%d+) (%-?%d+) (%a+) (%d) ([%d%.]+) (%d+) (%d+) (%d+) (%d+) (%S+)$')
	local x, y, w, h = rect:match('(%-?%d+),(%-?%d+),(%-?%d+),(%-?%d+)')
	return {phase = ph, roll = tonumber(roll), look = look, settled = settled == '1', spins = tonumber(spins),
		rolls = tonumber(rolls), draws = tonumber(draws), fails = tonumber(fails), x = tonumber(x), y = tonumber(y),
		w = tonumber(w), h = tonumber(h)}
end
function pstfTestTick()
	f = f + 1
	if f == 2 then
		if PSTF_PartyId(7) == -1 then return fail('needs the 8-member save 000000200') end
		enemy = PSTF_MakeEnemyNearest()
		if enemy == -1 then return fail('no creature to make hostile') end
		return
	end
	if f < 3 then return end
	if f % 20 == 3 and enemy ~= -1 then PSTF_SetHp(enemy, 400) end
	local s = state()
	local now = Infinity_GetClockTicks()
	-- it stops right as the attack resolves: roll -> settled within the settle (240 ms) + a tick
	if s.rolls ~= lastRolls then lastRolls, rollAt = s.rolls, now end
	if rollAt and s.settled then
		local gap = now - rollAt
		PSTF_Note(string.format('attack_die: roll %d settled %d ms after it resolved', s.rolls, gap))
		if gap > worstStop then worstStop = gap end
		if gap > 300 then return fail('die still turning ' .. gap .. ' ms after the roll') end
		rollAt = nil
	end
	-- it spins only from the attack animation's start: never while the attacker still walks or runs up
	local cur = PSTF_TbcCurrent()
	if s.phase == 'spin' and cur ~= -1 then
		local x, y = PSTF_SpritePos(cur, 1)
		if spinPos and spinPos[1] == cur and (math.abs(x - spinPos[2]) > 4 or math.abs(y - spinPos[3]) > 4) then
			return fail(string.format('die spins while %d moves (%d,%d -> %d,%d)', cur, spinPos[2], spinPos[3], x, y))
		end
		spinPos = {cur, x, y}
	else
		spinPos = nil
	end
	-- no spin goes on without a roll
	if s.phase == 'spin' then
		spinAt = spinAt or now
		if now - spinAt > worstSpin then worstSpin = now - spinAt end
		if now - spinAt > 2900 then return fail('spun ' .. (now - spinAt) .. ' ms with no roll') end
	else
		spinAt = nil
	end
	if probe == 0 then
		if s.rolls >= WANT then
			PSTF_Note(string.format('attack_die: %d rolls, %d spins, slowest stop %d ms, longest spin %d ms', s.rolls, s.spins,
				worstStop, worstSpin))
			if s.spins < 1 then return fail('rolls came but the die never spun during a swing') end
			if s.draws < 1 then return fail('die not drawn by GL (fails ' .. s.fails .. ')') end
			if s.fails > 0 then return fail(s.fails .. ' GL draws failed (BAM fallback shown)') end
			-- the panel: right of the 8-portrait column and its status icons, above the bar
			local sw, sh = Infinity_GetScreenSize()
			local px, py, pg = pstfPortRect(7)
			local colRight = px + pg + 4 + 4 * (PSTF_ST_PX + 3) - 3
			PSTF_Note(string.format('attack_die: panel %d,%d %dx%d, screen %dx%d, portrait column right %d, last portrait %d,%d size %d',
				s.x, s.y, s.w, s.h, sw, sh, colRight, px, py, pg))
			if s.x <= colRight then return fail('panel overlaps the portrait column') end
			if s.y + s.h > sh - 85 then return fail('panel overlaps the bottom bar') end
			probe = f + 60
		elseif f > 7000 then
			return fail('no attack roll in ' .. f .. ' ticks')
		end
		return
	end
	-- probe rolls (crit colours); a real roll landing in between spoils one: it is repeated
	if f == probe then
		probeStep = probeStep or 1
		probeRolls = s.rolls
		if probeStep == 1 then PSTF_RollProbe(0, 1, 20, 1) else PSTF_RollProbe(0, 0, 1) end
	end
	if f == probe + 12 then
		if s.rolls ~= probeRolls + 1 then probe = f + 3 return end  -- a real roll came too
		if probeStep == 1 then
			if not (s.settled and s.roll == 20 and s.look == 'crit') then return fail('nat 20 not gold: ' .. PSTF_AttackDie()) end
			probeStep, probe = 2, f + 3
		else
			if not (s.settled and s.roll == 1 and s.look == 'fumble') then return fail('nat 1 not red: ' .. PSTF_AttackDie()) end
			PSTF_Note('attack_die: ok')
			pstfTestTick = nil
		end
	end
end
