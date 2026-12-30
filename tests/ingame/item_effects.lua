-- SPDX-License-Identifier: GPL-2.0-or-later
-- Duration audit, plan 4.7: the timed effects of items and creatures' attacks in a turn-based fight.
-- 1. Every effect type (opcode) that items, creature spells and EFF files give a time to (docs/duration_audit.tsv), put for
--    20 s = 4 rounds on a foe in the Nameless One's turn, as a weapon's hit does, and the harmless ones on himself. On the
--    foe: whole at its first turn start (D1), a round less at each later one, gone at the 5th. On himself: a round less at his
--    next turn start, gone at his 4th after the cast turn. Never a change in anybody else's turn.
--    Its poison (op 25, 1 HP a second) takes 20 HP in all, a round's worth at each of its turn starts (D6).
-- 2. The charms, used for real (UseItem), one a turn: they take the action, and lose 75 ticks at each of his turn starts.
--   tools\itest.ps1 -Save 000000990 -Lua tests\ingame\item_effects.lua -Env @{PSTF_TEST_TICK='1'}
--     -Until 'item_effects: ok|TEST FAIL' -Timeout 400
local foe = 0x180018
-- op, param1, param2
local onFoe = {{0,-2,0},{3,0,0},{6,-1,0},{10,-1,0},{15,-1,0},{19,-1,0},{20,0,0},{21,-1,0},{22,-1,0},{24,0,0},{25,1,2},{30,5,0},
	{33,-1,0},{38,0,0},{44,-1,0},{45,0,0},{49,-1,0},{54,-1,0},{59,5,0},{66,64,0},{73,-1,0},{74,0,0},{84,5,0},{86,5,0},{87,5,0},
	{88,5,0},{91,5,0},{92,5,0},{93,1,0},{94,5,0},{101,0,45},{109,0,0},{128,0,0},{325,-1,0}}
local onSelf = {{0,-2,0},{6,1,0},{10,1,0},{15,1,0},{19,1,0},{22,1,0},{30,5,0},{33,1,0},{44,1,0},{49,1,0},{54,1,0},{73,1,0},
	{84,5,0},{86,5,0},{87,5,0},{88,5,0},{98,1,3},{101,0,45},{325,1,0}}
-- item, the opcode followed, its seconds
local items = {{'LORE',21,15},{'CLIPCOP',22,120},{'EMBALM',380,200},{'MIRIMAG',159,120},{'BONECHRM',87,120},
	{'BLOODFLY',98,300},{'SPICE',44,60},{'HEARCHRM',93,300},{'CLOTCHRM',88,120},{'CRATCHRM',19,600},{'CHARCHRM',30,600},{'DRATCHRM',59,600}}
local f, tno, cur, turnAt, endAt = 0, nil, -1, 0, -100
local tracks, bad, phase, item, itemAt, foeTurns, hp0, used0 = {}, {}, 'wait', 0, 0, 0, nil, false
local function note(m) PSTF_Note('item_effects: ' .. m) end
local function fail(m) PSTF_Note('TEST FAIL: item_effects: ' .. m) pstfTestTick = nil end
local function hp(id) local _, _, h = PSTF_SpritePos(id, 1) return h or -1 end
local function track(id, op, late, what)
	local n = PSTF_HasEffect(id, op, 1)
	if n <= 0 then return note(what .. ': op ' .. op .. ' leaves nothing timed on ' .. string.format('%X', id)) end
	tracks[#tracks + 1] = {id = id, op = op, n = n, late = late, what = what, own = 0}
end
-- once a turn, 3 frames in: the time left of everything followed
local function read()
	for i = #tracks, 1, -1 do
		local t = tracks[i]
		local n = math.max(PSTF_HasEffect(t.id, t.op, 1), 0)
		if cur == t.id then
			t.own = t.own + 1
			local want = t.n - ((t.late and t.own == 1) and 0 or 75)
			if want <= 3 then want = 0 end
			-- his own turn's ticks do not count, but the step may be a tick or two off
			if math.abs(n - want) > 3 then
				bad[#bad + 1] = string.format('%s on %X: op %d %d -> %d at its turn %d, want %d', t.what, t.id, t.op, t.n, n, t.own, want)
			end
			t.n = n
			if n == 0 then
				note(string.format('%s on %X: op %d gone at its turn %d', t.what, t.id, t.op, t.own))
				table.remove(tracks, i)
			end
		elseif math.abs(n - t.n) > 3 then
			bad[#bad + 1] = string.format('%s on %X: op %d %d -> %d in the turn of %X', t.what, t.id, t.op, t.n, n, cur)
			table.remove(tracks, i)
		end
	end
end
function pstfTestTick()
	f = f + 1
	if f == 1 then
		PSTF_CombatMode(1, 'item_effects')
		if game and game:GetPartyAI() then game:ToggleAI() end
	elseif f == 3 then
		PSTF_SharedTurns(0) PSTF_Swarm(0)
		tno = PSTF_PartyId(0)
		C:Eval('ChangeStat(Myself,LEVEL2,20,SET)', 0)
		local x, y = PSTF_SpritePos(tno, 1)
		PSTF_EvalAs(foe, 'ChangeAIScript("",OVERRIDE)', 1)
		PSTF_EvalAs(foe, string.format('JumpToPoint([%d.%d])', x + 200, y + 20), 0)
		for _, w in ipairs({0x220022, 0x230023, 0x1F001F, 0x1C001C, 0x290029, 0x1B001B}) do
			PSTF_EvalAs(w, string.format('JumpToPoint([%d.%d])', x + 800, y + 20), 1)
		end
	elseif f == 45 then
		PSTF_MakeEnemy(foe) PSTF_SetHp(foe, 1000, 1000) PSTF_SetHp(tno, 500, 500)
	end
	if f < 50 then return end
	if f > 20000 then return fail('timed out') end
	local id, _, _, used = PSTF_TbcCurrent()
	if id == -1 then
		if phase ~= 'wait' then return fail('the fight ended') end
		if f > 900 then fail('no fight') end
		return
	end
	if id ~= cur then
		cur, turnAt = id, f
		if cur == foe and hp0 then foeTurns = foeTurns + 1 end
	end
	local t = f - turnAt
	if t == 3 then
		read()
		if hp0 and foeTurns <= 5 and cur == foe then note(string.format('foe turn %d: %d HP lost to the poison so far', foeTurns, hp0 - hp(foe))) end
		-- D6: 1 a second for 20 s is 20 in real time, so 20 here
		if cur == foe and foeTurns == 5 and hp0 - hp(foe) ~= 20 then bad[#bad + 1] = 'the poison took ' .. (hp0 - hp(foe)) .. ' HP, not 20' end
	end
	if #bad > 0 and f % 50 == 0 then
		for _, b in ipairs(bad) do note('WRONG ' .. b) end
		return fail(#bad .. ' effects off the round clock: ' .. bad[1])
	end
	if cur == tno and phase == 'wait' and t == 5 then
		for _, e in ipairs(onFoe) do PSTF_StatusFxApply(foe, e[1], e[2], e[3], 20) end
		for _, e in ipairs(onSelf) do PSTF_StatusFxApply(tno, e[1], e[2], e[3], 20) end
		phase, hp0 = 'applied', hp(foe)
	elseif cur == tno and phase == 'applied' and t == 12 then
		for _, e in ipairs(onFoe) do track(foe, e[1], true, 'effect') end
		for _, e in ipairs(onSelf) do track(tno, e[1], false, 'effect') end
		note(#tracks .. ' effects followed')
		phase = 'run'
	elseif cur == tno and phase == 'run' and t == 6 and foeTurns >= 5 and item < #items then
		item, itemAt = item + 1, f
		PSTF_EvalAs(tno, 'GiveItemCreate("' .. items[item][1] .. '",Myself,1,0,0)', 1)  -- one by one: his bag is nearly full
		PSTF_EvalAs(tno, 'UseItem("' .. items[item][1] .. '",Myself)', 0)
		phase = 'item'
	elseif phase == 'item' and (f - itemAt >= 120 or cur ~= tno) then
		local it = items[item]
		if not used0 then bad[#bad + 1] = it[1] .. ' did not take the action' end
		local n = PSTF_HasEffect(tno, it[2], 1)
		if math.abs(n - it[3] * 15) > 60 then bad[#bad + 1] = string.format('%s: op %d has %d ticks, not about %d', it[1], it[2], n, it[3] * 15) end
		track(tno, it[2], false, it[1])
		used0, phase = false, 'run'
	end
	if phase == 'item' and used == 1 or phase == 'item' and used == true then used0 = true end
	if phase == 'run' and item == #items and cur ~= tno and t == 6 then
		itemAt = itemAt + 0
		if f - itemAt > 900 then  -- two more rounds of the last ones
			note(#tracks .. ' long ones still counting')
			PSTF_Note('item_effects: ok')
			pstfTestTick = nil
			return
		end
	end
	if phase ~= 'item' and phase ~= 'applied' and t >= 10 and f - endAt >= 10 then PSTF_EndTurn() endAt = f end
end
