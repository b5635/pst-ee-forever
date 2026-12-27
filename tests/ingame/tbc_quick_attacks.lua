-- SPDX-License-Identifier: GPL-2.0-or-later
-- [tbc] quick_attacks and the voice line at a turn's start: one fight, the old way first, then ours.
-- Old way: swings wait for their weapon-speed slot (some over 20 ticks after the order), and the Nameless One's turn lines add up
-- as clicks until the engine plays the annoyed ones (counter stuck at 9). Ours: every swing rolls at most 18 world ticks after the
-- order, on both sides, and the counter never passes 1.
--   tools\itest.ps1 -Save 000000126 -Lua tests\ingame\tbc_quick_attacks.lua -Env @{PSTF_TEST_TICK='1'}
--     -Until 'tbc_quick_attacks: ok|TEST FAIL' -Timeout 300
local thug = 0x180018
local TURNS, HITS = 11, 5
local n, me, was, at, ordered, done = 0, -1, -1, 0, -1, false
local phase, turns, top, last, stuck, change = 0, 0, 0, -1, 0, false
local t = { [0] = { me = {}, foe = {} }, [1] = { me = {}, foe = {} } }
local function fail(m) PSTF_Note('TEST FAIL: tbc_quick_attacks: ' .. m) pstfTestTick = nil end
local function line(l) return table.concat(l, ' ') end
local function most(l) local m = 0 for _, v in ipairs(l) do m = math.max(m, v) end return m end
local function report()
	PSTF_Note(string.format('tbc_quick_attacks: %s: order to roll, world ticks: Nameless One [%s] thug [%s]; turn lines counted: top %d, annoyed turns %d',
		phase == 0 and 'old way' or 'quick', line(t[phase].me), line(t[phase].foe), top, stuck))
end
function pstfTestTick()
	n = n + 1
	if n == 2 then
		me = PSTF_PartyId(0)
		local x, y = PSTF_SpritePos(me, 1)
		PSTF_EvalAs(thug, string.format('JumpToPoint([%d.%d])', math.floor(x + 50), math.floor(y)), 1)
	elseif n == 4 then
		for l = 0, 7 do PSTF_EvalAs(thug, 'ChangeAIScript("",' .. l .. ')', 0) end
		PSTF_QuickAttacks(0)
		PSTF_TurnVoice(me, 0)
	elseif n == 12 then
		PSTF_MakeEnemy(thug)
		PSTF_SetHp(thug, 900, 900)
	end
	if n < 14 then return end
	if n > 5000 then return fail('took too long') end
	local cur, _, party, used = PSTF_TbcCurrent()
	if cur == -1 then
		if n > 400 then fail('no fight') end
		return
	end
	if cur ~= was then
		if was == thug and ordered > 0 and not done then t[phase].foe[#t[phase].foe + 1] = 99 end -- its attack never came
		was, at, ordered, done = cur, n, -1, false
		if cur == me then
			PSTF_SetHp(me, 400, 400)
			if turns == TURNS then
				report()
				if phase == 0 then
					if stuck == 0 then return fail('the annoyed lines never came the old way') end
					if math.max(most(t[0].me), most(t[0].foe)) <= 20 then return fail('no swing waited the old way') end
					phase, turns, top, stuck, last = 1, 0, 0, 0, -1
					PSTF_QuickAttacks(1)
					PSTF_TurnVoice(me, 1)
				else
					local _, skips = PSTF_QuickAttacks()
					if top > 1 then return fail('turn lines still count as clicks') end
					if #t[1].me < HITS or #t[1].foe < HITS then return fail('too few attacks measured') end
					if math.max(most(t[1].me), most(t[1].foe)) > 18 then return fail('a swing still waited') end
					if skips == 0 then return fail('nothing was left out') end
					PSTF_Note('tbc_quick_attacks: ok')
					pstfTestTick = nil
					return
				end
			end
			change = turns == 0 -- this turn's line was said before the switch
			turns = turns + 1
		end
		return
	end
	if n - at > 400 then return fail('a turn hangs') end
	if cur == me and n - at == 3 and not change then
		local c = PSTF_TurnVoice(me)
		top = math.max(top, c)
		if c == 9 and last == 9 then stuck = stuck + 1 end
		last = c
	end
	if (cur ~= me and cur ~= thug) or turns > HITS or done then
		-- his own attack ends as a player ends it: the button waits for the swing (PSTF_EndTurn would cut it off)
		if n - at > 5 and n % 5 == 0 then
			if cur == me and done then PSTF_PlayerEndTurn() else PSTF_EndTurn() end
		end
		return
	end
	if cur == me and ordered < 0 then
		if n - at == 10 then
			PSTF_EvalAs(me, 'Attack(NearestEnemyOf(Myself))')
			ordered = PSTF_WorldTicks()
		end
		return
	end
	if cur == thug and ordered < 0 and used then ordered = PSTF_WorldTicks() end
	local _, swung = PSTF_TbcAttacks()
	if ordered > 0 and swung > 0 then
		local l = cur == me and t[phase].me or t[phase].foe
		l[#l + 1], done = PSTF_WorldTicks() - ordered, true
	end
end
