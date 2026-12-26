-- SPDX-License-Identifier: GPL-2.0-or-later
-- Litany of Curses (SPIN101) in a turn-based fight (all-spells save 000000990): the taunted foe goes for Morte.
-- Op 358 (CGameEffectInciteRunningAttack) puts a persistent effect on the foe that queues RunningAttack(Morte) at the
-- head of its action list every AI update while Morte lives and the effect lasts; it sets no STATE bit. The foe
-- stands beside the Nameless One and Morte casts from well away, so "attack the nearest" would pick the Nameless One.
-- Pass: on every foe turn while the effect lasts, the foe's attack target is Morte, never another party member.
--   tools\launch.ps1 -Save 000000990 -Lua tests\ingame\tbc_litany.lua -Env @{PSTF_TEST_TICK='1'}
--     -Until 'tbc_litany: ok|TEST FAIL' -Close -Timeout 400
local foe = 0x180018
local frames, cur, turnStart = 0, -1, 0
local morte, tno = nil, nil
local cast, castAt, taunted = false, 0, false
local foeTurns, seenMorte, targets = 0, 0, {}
local function note(m) PSTF_Note('tbc_litany: ' .. m) end
local function fail(m) PSTF_Note('TEST FAIL: tbc_litany: ' .. m) pstfTestTick = nil end
local function slotOf(name)
	local i = 0
	for v in PSTF_PartyNames():gmatch('[^,]+') do
		if v == name then return i end
		i = i + 1
	end
	return -1
end
local function partySlot(id)
	for k = 0, 7 do if PSTF_PartyId(k) == id then return k end end
	return -1
end
local function dist(a, b)
	local ax, ay = PSTF_SpritePos(a, 1)
	local bx, by = PSTF_SpritePos(b, 1)
	if not ax or not bx then return -1 end
	return math.floor(math.sqrt((ax - bx) ^ 2 + (ay - by) ^ 2))
end

function pstfTestTick()
	frames = frames + 1
	if frames == 3 then
		local s = slotOf('Morte')
		if s < 0 then return fail('no Morte in the party (use save 000000990)') end
		morte, tno = PSTF_PartyId(s), PSTF_PartyId(0)
		PSTF_SetHp(morte, 1000, 1000)  -- he must live through the foe's swings
		local x, y = PSTF_SpritePos(tno, 1)
		PSTF_EvalAs(foe, string.format('JumpToPoint([%d.%d])', math.floor(x + 28), math.floor(y)), 1)
		-- east of them: the street's other thugs come from the west, and the curse takes the nearest enemy
		PSTF_EvalAs(morte, string.format('JumpToPoint([%d.%d])', math.floor(x + 190), math.floor(y + 60)), 1)
		return
	end
	if frames == 12 then
		PSTF_MakeEnemy(foe)
		local first = 1
		for _, st in ipairs({'SAVEVSDEATH', 'SAVEVSWANDS', 'SAVEVSPOLY', 'SAVEVSBREATH', 'SAVEVSSPELL'}) do
			PSTF_EvalAs(foe, 'ChangeStat(Myself,' .. st .. ',30,SET)', first)  -- never saves
			first = 0
		end
		PSTF_SetHp(foe, 1000, 1000)
		return
	end
	if frames < 14 then return end
	local id = PSTF_TbcCurrent()
	if id == -1 then
		if frames > 900 then return fail('no fight') end
		return
	end
	if id ~= cur then
		if cur == foe and taunted then
			foeTurns = foeTurns + 1
			local list = {}
			for t in pairs(targets) do list[#list + 1] = string.format('%X', t) end
			note(string.format('foe turn %d over: targets [%s], Morte %X, Nameless One %X, foe-TNO %d px, foe-Morte %d px',
				foeTurns, table.concat(list, ','), morte, tno, dist(foe, tno), dist(foe, morte)))
			if foeTurns >= 3 then
				if seenMorte == 0 then return fail('the taunted foe never targeted Morte in 3 turns') end
				note('ok') pstfTestTick = nil return
			end
		end
		cur, turnStart, targets = id, frames, {}
	end
	if not taunted and cast and PSTF_HasEffect(foe, 54, 1) > 0 then
		taunted = true
		note(string.format('Litany landed on the foe at frame %d (state %X)', frames, PSTF_State(foe, 1) or 0))
	end
	if id == foe then
		if taunted then
			local _, target = PSTF_Side(foe, 1)
			if target and target ~= -1 and target ~= 0 then
				if not targets[target] then
					targets[target] = true
					local _, action = PSTF_Side(foe, 1)
					note(string.format('foe turn %d targets %X (action %s)', foeTurns + 1, target, tostring(select(3, PSTF_Side(foe, 1)))))
				end
				if target == morte then seenMorte = seenMorte + 1
				elseif partySlot(target) >= 0 then
					return fail(string.format('the taunted foe targets party member %X, not Morte %X', target, morte))
				end
			end
		end
		return
	end
	if id == morte and not cast then
		if frames == turnStart + 4 then
			PSTF_EvalAs(morte, 'SpellNoDecRES("SPIN101",NearestEnemyOf(Myself))', 1)
			cast, castAt = true, frames
			note('Morte casts Litany of Curses from ' .. dist(morte, foe) .. ' px')
		end
		return
	end
	if id == morte and cast and frames - castAt < 300 and not taunted then return end  -- let the cast finish
	if partySlot(id) >= 0 and frames - turnStart >= 6 and (frames - turnStart) % 10 == 6 then PSTF_EndTurn() end
	if frames > 4000 then fail('timeout') end
end
