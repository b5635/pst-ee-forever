-- scenario: save=000000126 env=PSTF_DLG_TEST=1 timeout=900
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S161-S167 (coverage plan G19): player input during turns, as real SDL keys and clicks (PSTF_Input). A Hive thug
-- fights the party (party AI off: the suite ends the party turns it does not test). Each test waits for an enemy or a
-- party turn, presses its keys, then checks: screens open and close, the fight keeps its current creature and round,
-- the world clock stands while a screen or the pause is up, and nobody acts out of turn (lib's held invariant plus
-- explicit position/HP checks). Default key bindings (BGEE.LUA keybindings): i j m o s g, a e t h, 1-6 =, q x c r.
-- Spell hotkeys (S166) are all unbound by default (key 0): n/a.
local H = 0x180018
S.maxFrames = 9000
S.steps[10] = function()
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
	S.near(H, 80, 40)
	PSTF_SetHp(H, 3000, 3000)
	PSTF_MakeEnemy(H)
end
local function hp(id) local _, _, h = PSTF_SpritePos(id, 1) return h or -1 end
local function partyPos()
	local t = {}
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then t[p] = {S.pos(p)} end end
	return t
end
local function moved(before, except)
	for id, p in pairs(before) do
		local x, y = S.pos(id)
		if id ~= except and x and math.abs(x - p[1]) + math.abs(y - p[2]) > 6 then return id, x, y end
	end
end
local function world() return PSTF_Screen() == 'world' end

-- a screen key: opens a screen (other than the world), the world clock stands, closeKey brings the world back with
-- the same creature's turn in the same round
local function screenKey(name, when, key, closeKey, runs)
	return {name = name, when = when,
		go = function(d) S.key(key) end,
		step = function(d, ms)
			if not d.opened then
				if not world() then d.opened, d.c1 = ms, PSTF_Clocks() return end
				if ms > 2500 then S.issue(name .. ': key ' .. key .. ' opened no screen') return true end
				return
			end
			if not d.closing and ms - d.opened > 900 then
				d.c2 = PSTF_Clocks()
				d.closing = ms
				S.key(closeKey)
				return
			end
			if d.closing then
				if world() then
					local cur, round = PSTF_TbcCurrent()
					S.note(string.format('%s (%s turn): screen open %d ms, world clock +%d while open; back: current %s round %d (was %s round %d)',
						name, when, d.closing - d.opened, d.c2 - d.c1, S.hx(cur), round, S.hx(d.cur), d.round))
					if d.c2 - d.c1 > 2 and not runs then S.issue(name .. ': the world ran while the screen was open (+' .. (d.c2 - d.c1) .. ')') end
					if cur ~= d.cur or round ~= d.round then S.issue(name .. ': the turn changed across the screen') end
					return true
				end
				if ms - d.closing > 2500 then S.issue(name .. ': ' .. closeKey .. ' did not close the screen') return true end
			end
		end}
end

local T = {
	screenKey('S161 journal', 'enemy', 'j', 'g'),
	screenKey('S161 map', 'enemy', 'm', 'escape', true),  -- vanilla runs the world behind the map (+10 ticks/s, NOFIGHT A/B)
	screenKey('S161 character stats', 'enemy', 's', 'g'),
	screenKey('S161 inventory', 'party', 'i', 'i'),
	screenKey('S161 options', 'party', 'o', 'escape'),
	{name = 'S167 pause', when = 'enemy',
		go = function(d) S.key('space') end,
		step = function(d, ms)
			if ms > 300 and not d.p1 then d.p1 = PSTF_Clocks() return end
			if ms > 1300 and not d.p2 then d.p2 = PSTF_Clocks() S.key('space') return end
			if ms > 2300 and d.p2 then
				local c = PSTF_Clocks()
				S.note(string.format('S167 pause: world clock +%d while paused, +%d after unpause', d.p2 - d.p1, c - d.p2))
				if d.p2 - d.p1 > 1 then S.issue('S167: the world ran while paused') end
				if c - d.p2 < 3 then S.issue('S167: the world did not go on after unpause') end
				if PSTF_TbcCurrent() == -1 then S.issue('S167: the fight ended across the pause') end
				return true
			end
		end},
	{name = 'S163 select all + ground click in an enemy turn', when = 'enemy',
		go = function(d)
			d.pp = partyPos()
			local x, y = S.pos(S.tno())
			PSTF_Input(string.format('key =; wait 100; world %d %d; wait 80; click 1', x + 90, y + 60))
		end,
		step = function(d, ms)
			if ms < 1800 then return end
			local id, x, y = moved(d.pp)
			S.note('S163 select all + click in the enemy turn: ' .. (id and ('party member ' .. S.hx(id) .. ' moved to ' .. x .. ',' .. y) or 'nobody moved'))
			if id then S.issue('S163: a party member walked on a click during an enemy turn') end
			return true
		end},
	{name = 'S162 attack key + click on the foe in an enemy turn', when = 'enemy',
		go = function(d)
			d.h0 = hp(H)
			d.pp = partyPos()
			local x, y = S.pos(H)
			PSTF_Input(string.format('key a; wait 100; world %d %d; wait 80; click 1', x, y))
		end,
		step = function(d, ms)
			if ms < 2000 then return end
			local id = moved(d.pp)
			S.note(string.format('S162 attack order in the enemy turn: foe hp %d -> %d, %s', d.h0, hp(H), id and ('party member ' .. S.hx(id) .. ' moved') or 'no party member moved'))
			if id then S.issue('S162: a party member acted on an order given in an enemy turn') end
			PSTF_Input('click 3')  -- right-click drops the attack cursor (Escape in the world opens the game menu)
			return true
		end},
	{name = 'S163 select another member on a party turn', when = 'party',
		go = function(d)
			d.pp = partyPos()
			local x, y = S.pos(d.cur)
			-- key 2 = Select Character 2 (the second portrait), then a ground click
			PSTF_Input(string.format('key 2; wait 100; world %d %d; wait 80; click 1', x - 80, y + 50))
		end,
		step = function(d, ms)
			if ms < 1800 then return end
			local id, x, y = moved(d.pp, d.cur)
			local ax, ay = S.pos(d.cur)
			S.note(string.format('S163 key 2 + click on the turn of %s: it %s; %s', S.hx(d.cur),
				(math.abs(ax - d.pp[d.cur][1]) + math.abs(ay - d.pp[d.cur][2]) > 6) and 'walked' or 'stood',
				id and ('another member ' .. S.hx(id) .. ' moved') or 'no other member moved'))
			if id then S.issue('S163: a party member other than the active one walked on its turn') end
			return true
		end},
	{name = 'S165 misc keys on a party turn', when = 'party',
		go = function(d) PSTF_Input('key c; wait 150; key x; wait 150; key left; wait 80; key left; wait 150; key h; wait 300; key h; wait 150; key t; wait 150; key t') end,
		step = function(d, ms)
			if not S.inputIdle() or ms < 1500 then return end
			local cur, round = PSTF_TbcCurrent()
			S.note(string.format('S165 c x left left h h t t: screen %s, current %s round %d (was %s round %d)', PSTF_Screen(), S.hx(cur), round, S.hx(d.cur), d.round))
			if not world() then S.issue('S165: the misc keys left a screen open') end
			if cur ~= d.cur then S.issue('S165: the misc keys changed the turn') end
			return true
		end},
	{name = 'S165 always run toggle on a party turn', when = 'party',
		go = function(d)
			d.x0, d.y0 = S.pos(d.cur)
			PSTF_Input(string.format('key r; wait 150; world %d %d; wait 80; click 1', d.x0 + 100, d.y0))
		end,
		step = function(d, ms)
			if ms < 2500 then return end
			local _, _, _, _, _, ft = PSTF_TbcCurrent()
			local x, y = S.pos(d.cur)
			S.note(string.format('S165 Toggle Always Run (r) then a 100 px click: walked to %d,%d, %s ft left', x, y, tostring(ft)))
			PSTF_Input('key r')  -- back as it was
			return true
		end},
	{name = 'S165 quick save mid-fight', when = 'party',
		go = function(d) S.key('q') end,
		step = function(d, ms)
			if ms < 2500 then return end
			local cur, round = PSTF_TbcCurrent()
			S.note(string.format('S165 quick save (q) mid-fight: screen %s, current %s round %d (was %s)', PSTF_Screen(), S.hx(cur), round, S.hx(d.cur)))
			if not world() then S.key('escape') end
			if cur == -1 then S.issue('S165: the quick save ended the fight') end
			return true
		end},
	{name = 'S167 right-click and double-click on a party turn', when = 'party',
		go = function(d)
			d.x0, d.y0 = S.pos(d.cur)
			PSTF_Input(string.format('world %d %d; click 3; wait 200; world %d %d; click 1 2', d.x0 + 60, d.y0 + 40, d.x0 + 60, d.y0 + 40))
		end,
		step = function(d, ms)
			if ms < 2000 then return end
			local x, y = S.pos(d.cur)
			S.note(string.format('S167 right-click then double-click: the active member at %d,%d (from %d,%d)', x, y, d.x0, d.y0))
			return true
		end},
	{name = 'S162 equipment key in an enemy turn', when = 'enemy',  -- an action-bar key in PST:EE, no screen
		go = function(d) d.pp = partyPos() PSTF_Input('key e; wait 400; key e') end,
		step = function(d, ms)
			if not S.inputIdle() or ms < 1500 then return end
			local id = moved(d.pp)
			local cur = PSTF_TbcCurrent()
			S.note(string.format('S162 e e in the enemy turn: screen %s, %s, current %s', PSTF_Screen(), id and ('party member ' .. S.hx(id) .. ' moved') or 'no party member moved', S.hx(cur)))
			if id then S.issue('S162: a party member acted on the equipment key in an enemy turn') end
			if not world() then S.issue('S162: e left a screen open') S.key('e') end
			return true
		end},
}

local k, ph, t0, d, ended = 1, 'wait', 0, {}, {}
function pstfDlgTest()
	if S.frame < 40 or S.finished then return end
	local test = T[k]
	local now = Infinity_GetClockTicks()
	local cur, round = PSTF_TbcCurrent()
	if not test then
		S.note('all ' .. #T .. ' input tests run')
		pstfDlgTest = nil
		return S.finish('input suite')
	end
	if ph == 'wait' then
		if cur == -1 or not world() or not S.inputIdle() then return end
		local party = S.isParty(cur)
		if party and test.when ~= 'party' then  -- the player's End Turn for the turns no test needs
			if not ended[cur .. ':' .. round] then ended[cur .. ':' .. round] = true PSTF_EndTurn() end
			return
		end
		if (test.when == 'party') ~= party then return end
		if test.when == 'enemy' and S.frame - (d.turnFrame or 0) < 0 then return end
		local _, _, _, _, acting = PSTF_TbcCurrent()
		d = {cur = cur, round = round}
		S.note(string.format('-- %s (turn of %s, round %d)', test.name, S.hx(cur), round))
		local ok, err = pcall(test.go, d)
		if not ok then return S.fail(test.name .. ': ' .. tostring(err)) end
		ph, t0 = 'run', now
	else
		local ok, r = pcall(test.step, d, now - t0)
		if not ok then return S.fail(test.name .. ': ' .. tostring(r)) end
		if r then
			k, ph = k + 1, 'wait'
			for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 and hp(p) < 150 then PSTF_SetHp(p, 400, 400) end end
		elseif now - t0 > 15000 then
			S.issue(test.name .. ': no result in 15 s')
			k, ph = k + 1, 'wait'
		end
	end
end
