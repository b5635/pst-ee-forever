-- SPDX-License-Identifier: GPL-2.0-or-later
-- Walking through a crowd in a turn-based fight ([tbc] smart_paths; src/modules/tbc/walk_watch.h). The 8-member party
-- (save 000000200) fights one Hive creature whose HP is refilled; party AI plays every member, so seven of them try to
-- reach a foe the first ones already surround. The engine's path for a party walker ignores the other party members
-- (in real time it would push them aside; in a fight nobody is pushed, [tbc] no_push), so without smart paths walkers
-- stand or step back and forth with a path ("stuck walking" reports: the reported bug).
--   phase off (rounds 1-2): smart paths off: the wiggle (at least one stuck report): the bug reproduced, the toggle check.
--   phase on  (rounds 3-5): smart paths on: no stuck report, at least one walk re-routed round the crowd and arrived.
--   phase far (one turn): a party member not yet beside the foe is ordered onto the foe's own spot (a cell it can never
--     enter): whatever the walk does (the engine's own target adjustment, a re-route, the nearest cell), it is never
--     reported stuck.
--   tools\launch.ps1 -Save 000000200 -Lua tests\ingame\tbc_crowd.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'} -Until 'tbc_crowd: ok|TEST FAIL' -Close -Timeout 600
local f, foe, phase = 0, -1, 'off'
local base = {}
local farId, farTicks, farSkip, farLooked = -1, 0, -1, 0
local function note(t) PSTF_Note('tbc_crowd: ' .. t) end
local function fail(msg) PSTF_Note('TEST FAIL: tbc_crowd: ' .. msg) pstfTestTick = nil end
local function counts()
	local _, stuck = PSTF_WalkStuck()
	local _, rr, ends, arrived = PSTF_SmartPath()
	return {stuck = stuck, rr = rr, ends = ends, arrived = arrived}
end
local function diff(a, b) return string.format('stuck %d, re-routes %d, walks ended %d, arrived %d', b.stuck - a.stuck, b.rr - a.rr, b.ends - a.ends, b.arrived - a.arrived) end
function pstfTestTick()
	f = f + 1
	if f == 2 then
		for i = 0, 7 do if PSTF_PartyId(i) == -1 then return fail('party slot ' .. i .. ' empty') end end
		foe = PSTF_MakeEnemyNearest()
		if foe == -1 then return fail('no creature to make hostile') end
		PSTF_SmartPath(0)
		base = counts()
		return
	end
	if f < 3 then return end
	if f % 10 == 3 then PSTF_SetHp(foe, 400, 400) end
	if f > 20000 then return fail('timeout in phase ' .. phase) end
	local cur, round = PSTF_TbcCurrent()
	if cur == -1 then return end
	local party = false
	for i = 0, 7 do if PSTF_PartyId(i) == cur then party = true end end
	if phase == 'off' and round >= 3 then
		local c = counts()
		note('phase off: ' .. diff(base, c))
		if c.stuck <= base.stuck then return fail('smart paths off: no stuck walk (the crowd test does not reproduce the bug)') end
		if c.rr ~= base.rr then return fail('smart paths off: it still re-routed') end
		PSTF_SmartPath(1)
		phase, base = 'on', c
	elseif phase == 'on' and round >= 6 then
		local c = counts()
		note('phase on: ' .. diff(base, c))
		if c.stuck > base.stuck then return fail('smart paths on: ' .. (c.stuck - base.stuck) .. ' stuck walk(s)') end
		if c.arrived <= base.arrived then return fail('smart paths on: no walk went round the crowd') end
		phase, base = 'far', c
	elseif phase == 'far' then
		if farId == -1 then
			if not party or cur == farSkip then return end
			local x, y = PSTF_SpritePos(foe, 1)
			local mx, my = PSTF_SpritePos(cur, 1)
			if math.abs(mx - x) <= 48 and math.abs(my - y) <= 36 then
				farSkip, farLooked = cur, farLooked + 1  -- already beside the foe: the next one
				if farLooked > 16 then note('phase far: everyone beside the foe; ok') note('ok') pstfTestTick = nil end
				return
			end
			farId = cur
			PSTF_EvalAs(cur, 'MoveToPoint([' .. x .. '.' .. y .. '])', 1)  -- onto the foe's own spot
			note(string.format('phase far: %X at %d,%d ordered onto the foe at %d,%d', cur, mx, my, x, y))
			return
		end
		farTicks = farTicks + 1
		local c = counts()
		if c.stuck > base.stuck then return fail('ordered onto the foe: stuck walking (' .. diff(base, c) .. ')') end
		if cur ~= farId or farTicks > 300 then
			note('phase far: ' .. diff(base, c))
			note('ok')
			pstfTestTick = nil
		end
	end
end
