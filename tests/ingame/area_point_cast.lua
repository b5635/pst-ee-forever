-- SPDX-License-Identifier: GPL-2.0-or-later
-- A lingering area spell cast the way a player casts it: picked on the hotbar and clicked on the ground, so it has no
-- target creature (duration audit, decision D2). Four foes stand round the point. Every hit must land on its own
-- victim at the start of that victim's turn, never in the caster's turn; each victim gets the same number of hits; the
-- spell's object is gone afterwards. All-spells save 000000990. Default spell Swarm Curse; for another one a copy with
-- a prefix line: pstfPoint = {name = 'Acid Storm', rounds = 4, hits = 0}   (hits 0 = any number from 1 up)
-- Every other spell aimed at a spot: res = 'SPWI502' (tools\area_spots.ps1 runs them all). Then a hit in the cast turn is
-- right too, and the spell's icon on anybody in the fight must lose one round at each of its owner's turn starts (none at
-- the first one if it landed in another's turn, D1), none in between. caster = 'Grace', own = true (cast at the
-- caster's own side), brawl = true (they hit each other: Confusion, or run past a foe: Terror), quiet = true (it may leave
-- no mark: Hold Undead with no undead there, Pacify picks 2 to 8 of the whole street), give = 7 (a level 7 spell not
-- memorised in that save: put into the spell book in place of another one, then the party rests, before the fight), two = true (a second effect
-- goes on after the first: the ice storm holds for a round and confuses for some more, so its icon jumps up once).
-- A scripted cast at a creature is not the same test: it gives the projectile a target.
--   tools\itest.ps1 -Save 000000990 -Lua tests\ingame\area_point_cast.lua -Env @{PSTF_TEST_TICK='1'}
--     -Until 'area_point_cast: ok|TEST FAIL' -Timeout 200
local P = pstfPoint or {name = 'Swarm Curse', rounds = 4, hits = 3}
local foes = {0x180018, 0x1C001C, 0x290029, 0x1B001B}
local off = {{-70, 0}, {70, 0}, {0, 60}, {0, -60}}
local f, at, step, tno, cx, cy = 0, 0, 'start', nil, 0, 0
local cur, turnAt, endAt, casterTurns = -1, 0, -100, 0
local casts = 0
local icons, marks, before = {}, {}, {}  -- icons[id] = {rounds, own turn starts seen}; marks = what the spell did, in words
local last, hits, bad, turns = {}, {}, {}, {}
local function note(m) PSTF_Note('area_point_cast: ' .. m) end
local function fail(m) PSTF_Note('TEST FAIL: area_point_cast: ' .. step .. ': ' .. m) pstfTestTick = nil end
local function go(s) step, at = s, f end
local function hp(id) local _, _, h = PSTF_SpritePos(id, 1) return h or -1 end
local function icon(id)
	local _, list = PSTF_Status(id, 1)
	for e in (list or ''):gmatch('[^;]+') do
		local r, n = e:match('^(%S+) %S+ %S+ r(%d+)')
		if r == P.res then return tonumber(n) end
	end
end
local function everybody()
	local out = {}
	for i = 1, 40 do
		local w = PSTF_FightId(i)
		if w == -1 then break end
		out[#out + 1] = w
	end
	return out
end
-- once per turn, 3 frames in: the icon of the spell on everybody
local function readIcons()
	for _, id in ipairs(everybody()) do
		local n, was = icon(id), icons[id]
		if n and not was then
			icons[id] = {n = n, own = cur == id and 1 or 0, late = id ~= tno}  -- the next in the order: its first turn already runs
			marks[#marks + 1] = string.format('%X r%d', id, n)
		elseif was then
			local want = was.n
			if cur == id then
				was.own = was.own + 1
				if not (was.late and was.own == 1) then want = want - 1 end
			end
			if (n or 0) ~= want and not (P.two and cur == id and was.n == 1 and n) then
				table.insert(bad, string.format('%X:icon r%d -> r%d, not r%d (turn of %X)', id, was.n, n or 0, want, cur))
			end
			if n then was.n = n else icons[id] = nil end
			if n ~= want + 0 or cur == id then marks[#marks + 1] = string.format('%X %s', id, n and 'r' .. n or 'gone') end
		end
	end
end
local function pick(want)
	for i, b in ipairs(pstfBar) do
		if type(b.tip) == 'string' and b.tip:find(want, 1, true) and b.on then
			local per = pstfBarPerPage()
			if pstfBg3 then pstfBarPage = math.floor((i - 1) / per) + 1 end
			pstfBarClick(pstfBg3 and (i - 1) % per + 1 or i)
			return true
		end
	end
end
local function place()
	for i, id in ipairs(foes) do
		PSTF_EvalAs(id, string.format('JumpToPoint([%d.%d])', cx + off[i][1], cy + off[i][2]), 1)
	end
end
local function report()
	local want, why = nil, nil
	for _, id in ipairs(foes) do
		local h = hits[id] or {}
		note(string.format('%X: %d turns, %d hits: %s', id, turns[id] or 0, #h, table.concat(h, ' ')))
		if P.res then
			if #h > 0 then marks[#marks + 1] = 'hit' end
		elseif #h == 0 then why = why or string.format('%X was never hit', id) end
		if P.hits > 0 and #h ~= P.hits then why = why or string.format('%X got %d hits, not %d', id, #h, P.hits) end
	end
	if P.res then
		note('icons: ' .. table.concat(marks, ', '))
		if #marks == 0 and not P.quiet then
			for id, b in pairs(before) do
				if PSTF_Effects(id) ~= b.fx or PSTF_State(id, 1) ~= b.state then marks[1] = 'effects' end
			end
			if #marks == 0 then why = why or 'it did nothing to anybody' end
		end
	end
	if #bad > 0 then why = why or (#bad .. ' hits outside the victim\'s turn start: ' .. table.concat(bad, ' ')) end
	local n = PSTF_Objects(tno, 1)
	note('objects of the caster left: ' .. tostring(n))
	if why then return fail(why) end
	if type(n) == 'number' and n > 0 then return fail('the spell object is still there') end
	PSTF_Note('area_point_cast: ok')
	pstfTestTick = nil
end
function pstfTestTick()
	f = f + 1
	local t = f - at
	if f == 1 then
		PSTF_CombatMode(1, 'area_point_cast')
		if game and game:GetPartyAI() then game:ToggleAI() end
	end
	if f == 3 then
		PSTF_SharedTurns(0) PSTF_Swarm(0)  -- one creature's turn at a time
		local slot, i = 0, 0
		for v in PSTF_PartyNames():gmatch('[^,]+') do
			if v == P.caster then slot = i end
			i = i + 1
		end
		tno = PSTF_PartyId(slot)
		for _, st in ipairs({'LEVEL', 'LEVEL2', 'LEVEL3'}) do
			C:Eval('ChangeStat(Myself,' .. st .. ',' .. (slot > 0 and 14 or 20) .. ',SET)', slot)
		end
		local x, y = PSTF_SpritePos(tno, 1)
		cx, cy = math.floor(x + 330), math.floor(y + 40)
		for _, id in ipairs(foes) do PSTF_EvalAs(id, 'ChangeAIScript("",OVERRIDE)', 1) end
		return
	end
	if f == 8 then place() end
	if f == 14 then
		for _, id in ipairs(foes) do
			PSTF_MakeEnemy(id) PSTF_SetHp(id, 1000, 1000)
			for i, st in ipairs({'SAVEVSDEATH', 'SAVEVSWANDS', 'SAVEVSPOLY', 'SAVEVSBREATH', 'SAVEVSSPELL'}) do
				PSTF_EvalAs(id, 'ChangeStat(Myself,' .. st .. ',30,SET)', i == 1 and 1 or 0)
			end
		end
	end
	if f < 24 then return end
	if f > 12000 then return fail('timed out') end
	local now = PSTF_TbcCurrent()
	if now == -1 then
		if step == 'watch' then return fail('the fight ended') end
		if f > 600 then fail('no fight') end
		return
	end
	if now ~= cur then
		cur, turnAt = now, f
		if step == 'watch' then
			turns[cur] = (turns[cur] or 0) + 1
			if cur == tno then
				casterTurns = casterTurns + 1
				if casterTurns > P.rounds then return report() end
			end
		end
	end
	if step == 'watch' then
		for _, id in ipairs(foes) do
			local h = hp(id)
			if h < last[id] then
				hits[id] = hits[id] or {}
				local s = string.format('-%d@%s+%d', last[id] - h, cur == id and 'own' or cur == tno and 'caster' or string.format('%X', cur), f - turnAt)
				table.insert(hits[id], s)
				if (cur ~= id or f - turnAt > 4) and not (P.res and casterTurns == 0 and cur == tno) and not P.brawl then table.insert(bad, string.format('%X:%s', id, s)) end
			end
			last[id] = h
		end
	end
	if P.res and step == 'watch' and f - turnAt == 3 and (casterTurns > 0 or cur ~= tno) then readIcons() end
	if cur ~= tno or (step == 'watch' and casterTurns > 0) then
		if f - turnAt >= 6 and f - endAt >= 10 then PSTF_EndTurn() endAt = f end  -- everybody just passes
		return
	end
	if step == 'start' then
		if P.own then
			local x, y = PSTF_SpritePos(tno, 1)
			cx, cy = math.floor(x + 30), math.floor(y + 30)
		else
			place()
		end
		PSTF_CenterAt(cx - 100, cy)
		return go('pick')
	elseif step == 'pick' then
		if t == 25 then if not pick(P.name) then 
			local has = {}
			for _, b in ipairs(pstfBar) do has[#has + 1] = tostring(b.tip) .. (b.on and '' or ' (off)') end
			for i = 1, #has, 25 do note('hotbar: ' .. table.concat(has, '; ', i, math.min(i + 24, #has))) end
			return fail('no ' .. P.name .. ' on the hotbar')
		end end
		if t == 35 then
			for _, id in ipairs(foes) do last[id] = hp(id) end
			for _, id in ipairs(everybody()) do before[id] = {fx = PSTF_Effects(id), state = PSTF_State(id, 1)} end
			casts = PSTF_Casts(tno)
			PSTF_Input(string.format('world %d %d; wait 250; click 1', cx, cy))
		end
		if t > 35 then
			if PSTF_Objects(tno, 1) > 0 or PSTF_Casts(tno) > casts then  -- on its way (a cone has no object of its own)
				note(P.name .. ' cast at ' .. cx .. ',' .. cy)
				return go('watch')
			end
			if t > 400 then return fail('the click cast nothing') end
		end
	elseif step == 'watch' and t > 60 and f - endAt >= 15 then
		PSTF_EndTurn() endAt = f
	end
end
if P.give then
	local main, g, had = pstfTestTick, 0, nil
	local function memorised()
		local out = {}
		for _, sp in ipairs((characters[id] or {}).mageSpells and characters[id].mageSpells[P.give] or {}) do
			out[#out + 1] = string.format('%s#%s %s/%s', Infinity_FetchString(sp.name), tostring(sp.index), tostring(sp.castableCount), tostring(sp.memorizedCount))
			if Infinity_FetchString(sp.name) == P.name then had = sp end
		end
		return table.concat(out, ', ')
	end
	function pstfTestTick()
		g = g + 1
		if g == 5 then
			Infinity_OnPortraitLClick(0)
			mageScreen:SetSpellLevel(P.give - 1)
			local un = mageScreen:UnmemorizeSpell(P.give - 1, 0)  -- the book counts levels from 0
			note('spell book, level ' .. P.give .. ' (' .. tostring(un) .. '): ' .. memorised())
			if not had then return fail('the spell is not in the book') end
			note('memorised: ' .. tostring(mageScreen:MemorizeSpell(P.give - 1, had.index)))
			C:Eval('RestPartyEx(0,10,FALSE)', 0)
		elseif g > 250 then
			note('after the rest: ' .. memorised() .. ', world time ' .. PSTF_WorldTime())
			pstfTestTick = main
		end
	end
end
