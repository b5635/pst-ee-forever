-- SPDX-License-Identifier: GPL-2.0-or-later
-- Confusion in turn-based fights ([tbc] confusion_turns), Hive save 000000126, party AI off (the player's own turns):
--   the Nameless One, a companion and two hostile thugs are confused (op 128) for the whole run. In every confused turn
--   1. nobody commands it: a confused party member's turn is not a player turn and he is not selected;
--   2. the engine's own confusion die (CGameSprite::SpecialStateProcessing, once per 75 AI updates in real time) is
--      rolled exactly once, and what it picked is what the creature does;
--   3. the turn ends by itself.
-- Over the run the picks are mixed: not everyone attacks every turn.
--   tools\launch.ps1 -Save 000000126 -Lua tests\ingame\tbc_confusion.lua -Env @{PSTF_TEST_TICK='1'}
--     -Until 'tbc_confusion: ok|TEST FAIL' -Close -Timeout 500
-- `tools\with_ini.ps1 -Set 'tbc.confusion_turns=0'` must fail it: the toggle check.
local thugs = {0x180018, 0x220022}  -- not 0x140014: its AI never runs
local WANT = 16  -- confused turns to watch
local mate = nil
local f, tno, cur, began, turns, attacks = 0, nil, -1, 0, 0, 0
local tnoTurns, seen, swings, wasConfused, rolls0 = 0, {}, 0, false, 0
local function fail(m) PSTF_Note('TEST FAIL: tbc_confusion: ' .. m) pstfTestTick = nil end
local function confused(id) return math.floor((PSTF_State(id, 1) or 0) / 0x80000000) % 2 == 1 end
local function rolls() return PSTF_Confusion and (PSTF_Confusion(1)) or 0 end
local function keep(id)
	local _, _, h = PSTF_SpritePos(id, 1)
	if h and h > 0 and h < 300 then PSTF_SetHp(id, 600, 600) end
	-- the die's 1 in 10 ends the confusion: put it back between its turns
	if id ~= cur and h and h > 0 and f % 15 == 0 and not confused(id) then PSTF_StatusFxApply(id, 128, 0, 0, 600) end
end
function pstfTestTick()
	f = f + 1
	if f == 2 then
		PSTF_SharedTurns(0)  -- one turn at a time: this test follows a single creature's
		tno, mate = PSTF_PartyId(0), PSTF_PartyId(1)
		for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 600, 600) end end
		local x, y = PSTF_SpritePos(tno, 1)
		for i, id in ipairs(thugs) do
			PSTF_SetHp(id, 600, 600)
			PSTF_EvalAs(id, string.format('JumpToPoint([%d.%d])', math.floor(x + 70 * i - 140), math.floor(y + 60)), 1)
		end
		return
	end
	if f == 6 then for _, id in ipairs(thugs) do PSTF_MakeEnemy(id) end return end
	if f < 8 then return end
	local now, _, party = PSTF_TbcCurrent()
	if now ~= cur then
		if cur ~= -1 and wasConfused then
			turns = turns + 1
			local acts = {}
			for a in pairs(seen) do acts[#acts + 1] = a end
			table.sort(acts)
			local r = rolls() - rolls0
			local hit = seen[3] or seen[94] or seen[400]
			if hit then attacks = attacks + 1 end
			PSTF_Note(string.format('tbc_confusion: turn %d: %X%s, %d ticks, %d rolls, %d swings, actions %s', turns, cur,
				cur == tno and ' (the Nameless One)' or '', f - began, r, swings, table.concat(acts, ' ')))
			if cur == tno then tnoTurns = tnoTurns + 1 end
			if r ~= 1 then return fail(r .. ' confusion rolls in one turn') end
		end
		cur, began, seen, swings = now, f, {}, 0
		rolls0 = rolls()
		wasConfused = now ~= -1 and confused(now)
	end
	keep(tno)
	keep(mate)
	for _, id in ipairs(thugs) do keep(id) end
	if cur == -1 then
		if f > 600 and turns == 0 then return fail('no fight') end
		return
	end
	if party and not wasConfused then PSTF_EndTurn() return end
	if not wasConfused then return end
	local a = PSTF_Action(cur, 1)
	if a and a ~= 0 then seen[a] = true end
	local _, sw = PSTF_TbcAttacks()
	if sw and sw > swings then swings = sw end
	if f - began > 4 and party then return fail("a confused party member's turn is the player's to command") end
	if f - began > 700 then return fail('a confused turn never ended') end
	if turns >= WANT then
		if tnoTurns < 2 then return fail('the Nameless One had ' .. tnoTurns .. ' confused turns') end
		if attacks == turns then return fail('every confused creature attacked every turn') end
		PSTF_Note(string.format('tbc_confusion: ok (%d confused turns, %d with an attack, %d of the Nameless One)', turns, attacks, tnoTurns))
		pstfTestTick = nil
	end
end
