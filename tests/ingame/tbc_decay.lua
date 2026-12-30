-- SPDX-License-Identifier: GPL-2.0-or-later
-- Buffs and debuffs start in the cast turn and wear off at the right turn start (all-spells save 000000990).
-- Each tracked effect is read at the end of its caster's turn and at every turn start of its owner (the creature the
-- round clock steps it on), 3 frames in: the spell's status icon (rounds) and the real effect (a derived stat or a
-- STATE bit). It must:
--   * be on at the end of the cast turn, with the icon showing ceil(duration / 5 s) rounds;
--   * lose exactly one icon round per owner turn start, the effect on while the icon shows;
--   * be gone (icon and effect) at the owner turn start where the icon would reach 0, not a turn early or late.
-- Phase A: Blessing (Grace, 30 s: stat 151 HITBONUS +1), Vilquar's Eye (Nameless at the foe, 30 s: STATE_BLIND),
-- Curse (Grace at the foe, 30 s: HITBONUS -1). Phase B: Prayer (Grace at cleric level 5: 25 s; a persistent
-- aura that pulses a 6 s bless each of her turns: her bonus outlives the icon by two turns at most), Submerge the Will
-- (Nameless, an attached spell object: three turns of its countdown, it lasts 72 s).
-- Run: tools\launch.ps1 -Save 000000990 -Lua tests\ingame\tbc_decay.lua -Env @{PSTF_TEST_TICK='1'} -Until 'tbc_decay: ok|TEST FAIL' -Close -Timeout 500
local frames, cur, turnStart = 0, -1, 0
local tno, grace, foe = nil, nil, 0x180018
local turns = {}       -- turns started per creature
local tracks = {}
local pending = nil    -- {track(s), caster}
local phase = 'A'
local dot = nil        -- phase C: Adder's Kiss hits on the foe
local prayerFoe = nil  -- the foe's HITBONUS without Prayer's curse
local casts = {}       -- per caster: list of {track names}, issued in order on its turns
local function fail(msg) PSTF_Note('TEST FAIL: tbc_decay: ' .. msg) pstfTestTick = nil end
local function note(msg) PSTF_Note('tbc_decay: ' .. msg) end
local function hp(id) local _, _, h = PSTF_SpritePos(id, 1) return h or -1 end
local function slotOf(name)
	local i = 0
	for v in PSTF_PartyNames():gmatch('[^,]+') do
		if v == name then return i end
		i = i + 1
	end
	return -1
end
local function stat(id, st) return tonumber((PSTF_Stat(id, st) or ''):match('-?%d+')) or -32768 end
local function icon(id, res)
	local _, list = PSTF_Status(id, 1)
	for e in (list or ''):gmatch('[^;]+') do
		local r, rounds = e:match('^(%S+) %S+ %S+ r(%d+)')
		if r == res then return tonumber(rounds) end
	end
	return 0
end
local function on(t)
	if t.bit then return math.floor((PSTF_State(t.owner, 1) or 0) / t.bit) % 2 == 1 end
	if not t.stat then return true end  -- followed another way (Adder's Kiss: `dot`)
	local v = stat(t.owner, t.stat)
	return (t.sign > 0 and v > t.base) or (t.sign < 0 and v < t.base)
end
local function track(name, owner, res, expect, how)
	local t = {name = name, owner = owner, res = res, expect = expect, seen = {}, done = false, lag = how.lag or 0,
		stat = how.stat, sign = how.sign, bit = how.bit, steps = how.steps,
		exact = how.exact, spare = how.spare}  -- exact = {{stat, delta}} on the owner; spare = an id it must not change
	tracks[name] = t
	return t
end
-- At an owner turn start: one reading; returns an error text or nil.
local function read(t)
	local r, o = icon(t.owner, t.res), on(t)
	local prev = t.seen[#t.seen]
	t.seen[#t.seen + 1] = {r = r, on = o}
	local i = #t.seen
	if not prev then return nil end
	if prev.r > 0 then
		-- landed outside its owner's turn: its first turn start takes nothing off (plan D1)
		local want = prev.r - ((t.late and i == 2) and 0 or 1)
		if r ~= want then return string.format('%s: icon %d -> %d at owner turn start %d (want %d)', t.name, prev.r, r, i, want) end
	end
	if r > 0 and not o then return t.name .. ': icon shows ' .. r .. ' rounds but the effect is off' end
	if r == 0 then
		t.off = t.off or i
		if o and i - t.off >= t.lag then return t.name .. ': the effect is still on ' .. (i - t.off) .. ' turns after its icon went' end
		if not o or i - t.off >= t.lag then t.done = true end
	end
	if t.steps and i > t.steps then t.done = true end
	return nil
end
local function rig(f)
	local first = 1
	for _, st in ipairs({'SAVEVSDEATH', 'SAVEVSWANDS', 'SAVEVSPOLY', 'SAVEVSBREATH', 'SAVEVSSPELL'}) do
		PSTF_EvalAs(f, 'ChangeStat(Myself,' .. st .. ',30,SET)', first)
		first = 0
	end
	PSTF_EvalAs(f, 'ChangeStat(Myself,RESISTMAGIC,0,SET)', 0)
	PSTF_SetHp(f, 1000, 1000)
end

function pstfTestTick()
	frames = frames + 1
	if frames == 3 then
		PSTF_SharedTurns(0)  -- one turn at a time: this test follows a single creature's
		tno, grace = PSTF_PartyId(0), PSTF_PartyId(slotOf('Grace'))
		if not grace or grace == -1 then return fail('no Grace: use the all-spells save (000000990)') end
		-- cleric level 5: Prayer lasts 25 s (5 rounds); Blessing and Curse do not depend on it
		C:Eval('ChangeStat(Myself,LEVEL,5,SET)', slotOf('Grace'))
		casts[grace] = {{'Blessing', 'SpellNoDec(Myself,1101)'}, {'Curse', 'SpellNoDec(NearestEnemyOf(Myself),1103)'}}
		casts[tno] = {{"Vilquar's Eye", 'SpellNoDec(NearestEnemyOf(Myself),2120)'}}
		-- Blessing (op 130, 30 s): to hit +1 (HITBONUS 151), saves +1 (death..spell 9-13 one lower), not on the foe
		track('Blessing', grace, 'SPPR101', 6, {stat = 151, sign = 1, spare = foe,
			exact = {{151, 1}, {9, -1}, {10, -1}, {11, -1}, {12, -1}, {13, -1}}})
		track("Vilquar's Eye", foe, 'SPWI120', 6, {bit = 0x40000})
		-- Curse (op 379, 30 s): to hit -1 (its save -1 sits at the rigged foe's cap of 30), not on Grace who cast it
		track('Curse', foe, 'SPPR103', 6, {stat = 151, sign = -1, spare = grace, exact = {{151, -1}}})
	end
	-- ChangeStat is queued: it must run before the fight (a turn start clears a party member's queue)
	if frames == 6 then
		rig(foe)  -- before it is hostile: a creature in a fight runs its queue only in its own turn
		-- in the Nameless One's sight, whoever has the first turn: NearestEnemyOf finds nobody else
		local x, y = PSTF_SpritePos(tno, 1)
		PSTF_EvalAs(foe, string.format('JumpToPoint([%d.%d])', x + 110, y + 15), 0)
		-- the other thugs join the fight too, and one of them was the nearest now and then: out of the way
		for _, w in ipairs({0x220022, 0x230023, 0x1F001F}) do
			PSTF_EvalAs(w, string.format('JumpToPoint([%d.%d])', x + 700, y + 15), 1)
		end
	end
	if frames == 30 then
		if stat(grace, 34) ~= 5 then return fail('Grace level ' .. stat(grace, 34) .. ', want 5') end
		PSTF_MakeEnemy(foe)
		rig(foe)
	end
	if frames < 33 then return end
	if hp(foe) > 0 and hp(foe) < 500 then PSTF_SetHp(foe, 1000, 1000) end
	for i = 0, 5 do
		local p = PSTF_PartyId(i)
		if p and p ~= -1 and hp(p) > 0 and hp(p) < 40 then PSTF_SetHp(p, 80) end
	end
	local id, round, _, used, acting = PSTF_TbcCurrent()
	if id == -1 then
		if frames > 600 then return fail('no fight') end
		return
	end
	if round > 40 then return fail('40 rounds and not every effect has run out') end
	if id ~= cur then
		-- the cast turn ended: the effect must be on, its icon full
		if pending and cur == pending.caster then
			for _, t in ipairs(pending.tracks) do
				local r = t.last and t.last.r or 0
				local o = t.last and t.last.on or false
				note(string.format('%s: end of the cast turn: icon %d, on %s', t.name, r, tostring(o)))
				if not o then return fail(t.name .. ' is not on at the end of its cast turn') end
				if t.expect and r ~= t.expect then return fail(string.format('%s: icon %d rounds after the cast, want %d', t.name, r, t.expect)) end
				for _, e in ipairs(t.exact or {}) do
					local d = stat(t.owner, e[1]) - t.before[e[1]]
					if d ~= e[2] then return fail(string.format('%s: stat %d changed %+d, want %+d', t.name, e[1], d, e[2])) end
				end
				if t.spare then
					local d = stat(t.spare, t.stat) - t.spareBase
					if d ~= 0 then return fail(string.format('%s: reached %X too (stat %d %+d)', t.name, t.spare, t.stat, d)) end
					note(string.format('%s: %X untouched (stat %d)', t.name, t.spare, t.stat))
				end
				t.seen[1] = {r = r, on = o}
				t.late = t.owner ~= pending.caster
			end
			pending = nil
		end
		cur, turnStart = id, frames
		turns[id] = (turns[id] or 0) + 1
	end
	-- Adder's Kiss hits: read the foe's HP at each of its turn starts (3 frames in) and at the end of the cast turn
	if dot and dot.h0 then
		if dot.castTurn and id ~= tno then
			dot.castTurn = false
			for w, h0 in pairs(dot.snap) do
				if hp(w) < h0 then dot.victim, dot.h0 = w, h0 end
			end
			if not dot.victim then return fail("Adder's Kiss: nobody lost HP in the cast turn") end
			local h = hp(dot.victim)
			dot.hits[1] = dot.h0 - h
			dot.last = h
			note(string.format("Adder's Kiss: cast turn hit %X for %d (%d -> %d), want 2-8", dot.victim, dot.hits[1], dot.h0, h))
			if dot.hits[1] < 2 or dot.hits[1] > 8 then return fail("Adder's Kiss: first hit " .. dot.hits[1] .. ', want 2-8') end
		elseif not dot.castTurn and not dot.over then
			local h = hp(dot.victim)
			if id == dot.victim and frames == turnStart + 3 then
				dot.foeTurns = dot.foeTurns + 1
				local d = dot.last - h
				dot.last = h
				note(string.format("Adder's Kiss: foe turn start %d: hit %d", dot.foeTurns, d))
				if d > 0 then
					if d < 2 or d > 8 then return fail("Adder's Kiss: hit " .. d .. ', want 2-8') end
					if #dot.hits ~= dot.foeTurns then return fail("Adder's Kiss: a hit after a turn without one") end
					dot.hits[#dot.hits + 1] = d
				end
				if dot.foeTurns >= dot.want + 2 then
					if #dot.hits ~= dot.want then
						return fail(string.format("Adder's Kiss: %d hits, want %d (caster level %d)", #dot.hits, dot.want, dot.level))
					end
					note(string.format("Adder's Kiss: ok, %d hits, one per foe turn", #dot.hits))
					dot.over = true
				end
			elseif h ~= dot.last and not (id == dot.victim and frames < turnStart + 3) then
				return fail(string.format("Adder's Kiss: foe HP %d -> %d outside its turn start", dot.last, h))
			end
		end
	end
	-- Prayer's aura curses the foe every round it lasts: at each foe turn start while Grace's Prayer icon shows, the
	-- foe's HITBONUS is one lower (the aura pulses once per owner round: StepEffectClock's extra 0-tick call)
	if phase == 'B' and id == foe and frames == turnStart + 3 and tracks.Prayer and #tracks.Prayer.seen > 0 then
		if icon(grace, 'SPPR303') > 0 then
			prayerFoe = prayerFoe or stat(foe, 151) + 1
			local v = stat(foe, 151)
			note(string.format('Prayer: foe turn start: HITBONUS %d (uncursed %d)', v, prayerFoe))
			if v ~= prayerFoe - 1 then return fail('Prayer: the foe is not cursed at its turn start while the aura lasts') end
		end
	end
	-- readings at owner turn starts
	if frames == turnStart + 3 then
		for _, t in pairs(tracks) do
			if t.owner == id and not t.done and #t.seen > 0 then
				local err = read(t)
				local s = t.seen[#t.seen]
				note(string.format('%s: owner turn start %d: icon %d, on %s', t.name, #t.seen, s.r, tostring(s.on)))
				if err then return fail(err) end
				if t.done then note(t.name .. ': ok, ' .. (#t.seen - 1) .. ' owner turn starts') end
			end
		end
	end
	-- the caster's turn: every frame after the cast, the last reading counts
	if pending and id == pending.caster then
		for _, t in ipairs(pending.tracks) do t.last = {r = icon(t.owner, t.res), on = on(t)} end
		if used then pending.used = true end
		if not acting and pending.used then pending.idle = pending.idle + 1 end
		if pending.idle > 30 or frames - pending.frame > 300 then
			if not pending.ended then pending.ended = true PSTF_EndTurn() end
		end
	end
	-- party turns: cast the next queued spell, else end the turn
	if frames == turnStart + 4 and casts[id] ~= nil then
		local q = casts[id]
		if #q > 0 and not pending then
			local c = table.remove(q, 1)
			local t = tracks[c[1]]
			if t.stat then t.base = stat(t.owner, t.stat) end  -- just before the cast (the foe's rigged saves are in)
			t.before = {}
			for _, e in ipairs(t.exact or {}) do t.before[e[1]] = stat(t.owner, e[1]) end
			if t.spare then t.spareBase = stat(t.spare, t.stat) end
			if dot and c[1] == "Adder's Kiss" then
				-- NearestEnemyOf picks any thug: the victim is the one that loses HP in the cast turn
				dot.castTurn, dot.snap = true, {}
				for i = 1, 40 do  -- PSTF_FightId is 1-based
					local w = PSTF_FightId(i)
					if not w or w == -1 then break end
					local member = false
					for k = 0, 7 do if PSTF_PartyId(k) == w then member = true end end
					if not member then
						PSTF_SetHp(w, 1000, 1000)  -- seven hits must not kill a 20 HP thug
						dot.snap[w] = 1000
					end
				end
				dot.h0 = 0
				dot.level = stat(id, 68)  -- the Nameless One's mage level (LEVEL2)
				dot.want = 1 + math.floor(dot.level / 3)
				note(string.format("Adder's Kiss: caster mage level %d: want %d hits", dot.level, dot.want))
			end
			pending = {caster = id, tracks = {t}, frame = frames, idle = 0}
			note(c[1] .. ': cast by ' .. string.format('%X', id) .. ' (LEVEL ' .. stat(id, 34) .. ', LEVEL2 ' .. stat(id, 68) .. ', LEVEL3 ' .. stat(id, 69) .. '): ' .. c[2])
			PSTF_EvalAs(id, c[2], 1)
		else
			PSTF_EndTurn()
		end
	elseif frames == turnStart + 10 and not pending and PSTF_PartyId(0) ~= -1 then
		for i = 0, 7 do if PSTF_PartyId(i) == id and id ~= tno and id ~= grace then PSTF_EndTurn() end end
	end
	-- phase A done: Prayer and Submerge the Will
	local all = true
	for _, t in pairs(tracks) do if not t.done then all = false end end
	if phase == 'A' and all and tracks.Curse and #(casts[grace]) == 0 and not pending then
		phase = 'B'
		note('phase A ok: ' .. turns[foe] .. ' foe turns')
		-- its last pulse (at the turn start its icon goes) gives a 6 s bless: 90 ticks = 2 more owner turns, as in real time
		-- the bless outlives the aura by up to 6 s
		track('Prayer', grace, 'SPPR303', 5, {stat = 151, sign = 1, lag = 2})
		track('Submerge the Will', tno, 'SPWI119', nil, {stat = 2, sign = -1, steps = 3})
		casts[grace] = {{'Prayer', 'SpellNoDec(Myself,1303)'}}
		casts[tno] = {{'Submerge the Will', 'SpellNoDec(Myself,2119)'}}
	elseif phase == 'B' and all and #(casts[grace]) == 0 and #(casts[tno]) == 0 and not pending then
		-- Phase C: Adder's Kiss (op 374, hardcoded): a 2-8 acid hit in the cast turn, then another 2-8 per 5 s for
		-- 5 s per 3 caster levels: one hit at each of the victim's turn starts, then nothing
		phase = 'C'
		note('phase B ok')
		dot = {hits = {}, foeTurns = 0}
		casts[tno] = {{"Adder's Kiss", 'SpellNoDec(NearestEnemyOf(Myself),2201)'}}
		track("Adder's Kiss", foe, 'SPWI201', nil, {steps = 0})
		tracks["Adder's Kiss"].done = true  -- followed by `dot`, not by an icon
	elseif phase == 'C' and dot and dot.over then
		note('ok')
		pstfTestTick = nil
	end
end
