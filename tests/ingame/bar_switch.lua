-- SPDX-License-Identifier: GPL-2.0-or-later
-- The hotbar follows a switch to another character at once, and its buttons say how often they can be used ([tbc] bar_uses).
--   1. out of a fight: portraits clicked one after the other; the bar must be the new one's within 150 ms (it was read once a
--      second only);
--   2. the numbers: a spell shows how often it is memorised, one that is all cast 0, a stack its size; what has no limit none;
--   3. bar_uses 0, switched live: no number on any button; on again: back;
--   4. in a turn-based fight with shared turns: a click on the other's portrait, the same 150 ms.
--   tools\launch.ps1 -Save 000000990 -Lua tests\ingame\bar_switch.lua -Env @{PSTF_TEST_TICK='1'} -Until 'bar_switch: ok|TEST FAIL'
--     -Close -Timeout 120
local foe, LIMIT = 0x180018, 150
local tries, who = 0, nil
local f, step, at, want, t0, before, worst, slot, n = 0, 'out', 0, nil, 0, '', 0, 0, 0
local function note(m) PSTF_Note('bar_switch: ' .. m) end
local bad = nil
local function fail(m) note('ISSUE ' .. step .. ': ' .. m) bad = bad or (step .. ': ' .. m) end
local function go(s) step, at, n, worst, want = s, f, 0, 0, nil note(s) end
local function sig() local s = {} for _, b in ipairs(pstfBar) do s[#s + 1] = tostring(b.icon) .. tostring(b.tip) end return table.concat(s, '|') end
local function name(b) return type(b.tip) == 'string' and b.tip:gsub('\n.*', '') or b.icon end
local function dump(who)
	local s = {}
	for i, b in ipairs(pstfBar) do if b.row > 0 then s[#s + 1] = b.row .. ' ' .. name(b) .. (b.on and '' or ' (off)') .. ' = ' .. tostring(b.uses) end end
	note(who .. ': ' .. table.concat(s, '; '))
end
local function numbers() local c = 0 for k = 1, pstfBarPerPage() do if pstfBarUseOn(k) then c = c + 1 end end return c end
-- waits for the bar to be another one's after `click`; true when it is done
local function switched(click)
	if not want then before, t0, want, tries, who = sig(), Infinity_GetClockTicks(), true, 0, PSTF_BarWho and PSTF_BarWho() click() return false end
	if sig() == before then
		-- the game takes a portrait click with Shift held (somebody typing at this PC) for "add": nobody else is selected, click again
		if PSTF_BarWho and PSTF_BarWho() == who and Infinity_GetClockTicks() - t0 > 300 and tries < 10 then
			tries, t0 = tries + 1, Infinity_GetClockTicks()
			click()
			return false
		end
		if Infinity_GetClockTicks() - t0 > 4000 then fail(string.format('the bar never changed (cursor state %s, world screen %s, bar open %s, read %s ms ago, selected %s)', tostring(game:GetState()),
			tostring(e:GetActiveEngine() == e:GetEngineWorld()), tostring(pstfBarOpen), tostring(Infinity_GetClockTicks() - pstfBarT),
			PSTF_BarWho and PSTF_BarWho() or '?')) want = nil return true end
		return false
	end
	local ms = Infinity_GetClockTicks() - t0
	worst, want = math.max(worst, ms), nil
	note(string.format('the new bar after %d ms', ms))
	return true
end
local order, k, hold = {0, 1, 2, 3, 4, 5}, 0, 0
function pstfTestTick()
	f = f + 1
	if f == 2 then
		if game and game:GetPartyAI() then game:ToggleAI() end
		PSTF_EvalAs(PSTF_PartyId(1), 'GiveItemCreate("BANDAGE",Myself,7,0,0)', 1)
	end
	if f < 30 then return end
	if step == 'out' then
		if not want and f < hold then return end
		if switched(function() if tries == 0 then k = k % 5 + 1 end Infinity_OnPortraitLClick(k) end) then
			dump('portrait ' .. k)
			n, hold = n + 1, f + 7
			if n == 5 then if worst > LIMIT then fail('up to ' .. worst .. ' ms') end return go('numbers') end
		end
	elseif step == 'numbers' and f == at + 5 then
		if not PSTF_BarUses then fail('no numbers in this build') return go('fight') end
		if numbers() == 0 then fail('no number on any button') end
		for _, b in ipairs(pstfBar) do
			if name(b):find('Guard', 1, true) and b.row ~= 2 then fail('the Guard button is on the bar') end
			if b.row == 2 and (b.uses or -1) < 0 then fail('no number for the spell ' .. name(b)) end
			if b.row == 2 and b.uses == 0 and b.on then fail('0 on a spell that can be cast: ' .. name(b)) end
		end
		PSTF_OptSet('tbc.bar_uses', 0)
	elseif step == 'numbers' and f == at + 10 then
		if numbers() ~= 0 then fail('switched off, still ' .. numbers() .. ' numbers') end
		PSTF_OptSet('tbc.bar_uses', 1)
	elseif step == 'numbers' and f == at + 15 then
		if numbers() == 0 then fail('not back when switched on') end
		return go('fight')
	elseif step == 'fight' then
		if f == at + 1 then
			for i = 0, 5 do PSTF_SetInitiative(PSTF_PartyId(i), 1) end
			PSTF_SetInitiative(foe, 10)
			local x, y = PSTF_SpritePos(PSTF_PartyId(0), 1)
			PSTF_EvalAs(foe, string.format('JumpToPoint([%d.%d])', x + 200, y + 40), 1)
			PSTF_SetHp(foe, 3000, 3000)
		elseif f == at + 6 then PSTF_MakeEnemy(foe) end
		if f < at + 20 then return end
		if f > at + 900 then fail('no shared turn') PSTF_Note('TEST FAIL: ' .. bad) pstfTestTick = nil return end
		local group = PSTF_SharedTurns()
		local ids = {}
		for id in tostring(group):gmatch('%d+') do ids[#ids + 1] = tonumber(id) end
		if #ids < 2 then if f % 20 == 0 then PSTF_EndTurn() end return end
		return go('switch')
	elseif step == 'switch' then
		if f < at + 40 or (not want and f < hold) then return end
		if switched(function()
			local cur = PSTF_TbcCurrent()
			for id in tostring((PSTF_SharedTurns())):gmatch('%d+') do
				id = tonumber(id)
				if id ~= cur then
					for i = 0, 5 do if PSTF_PartyId(i) == id then note('click on portrait ' .. i) Infinity_OnPortraitLClick(i) return end end
				end
			end
		end) then
			n, hold = n + 1, f + 7
			if n == 4 then
				if worst > LIMIT then fail('up to ' .. worst .. ' ms') end
				PSTF_Note(bad and 'TEST FAIL: bar_switch: ' .. bad or 'bar_switch: ok')
				pstfTestTick = nil
			end
		end
	end
end
