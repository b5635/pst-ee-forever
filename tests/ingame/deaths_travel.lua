-- SPDX-License-Identifier: GPL-2.0-or-later
-- The looks of the dead ([deaths]) go by the engine's corpse rule. Four bodies in the Hive, the party walks into a house and comes back: whatever
-- body the area still has must be over with it (not happen again), and no pieces may lie about for a body that is gone.
-- (A save keeps no such corpse: the engine drops them when it loads one, with or without this mod's looks.)
--   tools\itest.ps1 -Save 000000126 -Lua tests\ingame\deaths_travel.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'deaths_travel: ok|TEST FAIL'
local kinds = {{'burnt', 0x00080000}, {'acid', 0x00010000}, {'ice', 0x00020000}, {'gibs', 0x01000000}}
local f, step, at, i, before, id, made, reg, home, out = 0, 1, 0, 1, nil, nil, {}, nil, nil, nil
local function ids() local t = {} for s in PSTF_ActorRefs():gmatch('(%-?%d+),%-?%d+;') do t[tonumber(s)] = true end return t end
local function fail(m) PSTF_Note('TEST FAIL: deaths_travel: ' .. m) pstfTestTick = nil end
local function go(n) step, at = n, f end
local function travel(want)
	local r
	for id, kind, name, x, y in PSTF_Regions():gmatch('(%-?%d+):(%a+):%-?%d+:%-?%d+:([^:]*):[^:]*:(%-?%d+),(%-?%d+);') do
		if name:lower():find(want) then r = {id = tonumber(id), x = tonumber(x), y = tonumber(y)} end
	end
	return r
end
local function gather(r, dx, dy)
	for p = 0, 7 do
		local c = PSTF_PartyId(p)
		if c and c ~= -1 then PSTF_EvalAs(c, ('JumpToPoint([%d.%d])'):format(r.x + dx + 30 * p, r.y + dy), 1) end
	end
end
local function click(r)
	game:SelectAll()
	local x, y = PSTF_ObjectPoint(r.id)
	PSTF_CenterAt(r.x, r.y)
	PSTF_ClickObject(r.id, x, y)
end
function pstfTestTick()
	f = f + 1
	if f < 10 then return end
	local t = f - at
	if step == 1 then
		home, reg = PSTF_AreaRes(), travel('to0402')
		if not reg then return fail('no way to AR0402') end
		gather(reg, -200, 140)
		go(2)
	elseif step == 2 and t > 20 then
		local k = kinds[i]
		if not k then return go(3) end
		if not before then
			before = ids()
			PSTF_EvalAs(PSTF_PartyId(0), string.format('CreateCreature("CRSTGRD",[%d.%d],0)', reg.x - 260 + 70 * i, reg.y + 210), 1)
		elseif not id then
			for n in pairs(ids()) do if not before[n] and PSTF_SpritePos(n, 1) then id = n end end
			out = f
		elseif f - out == 12 then PSTF_SetHp(id, 20, 20)
		elseif f - out == 14 then PSTF_StatusFxApply(id, 12, 60, k[2], 0) made[i] = id
		elseif f - out == 20 then i, id, before = i + 1, nil, nil end
	elseif step == 3 and t == 200 then
		PSTF_Note('deaths_travel: before: ' .. table.concat({PSTF_Deaths()}, ' '))
		click(reg)
		go(4)
	elseif step == 4 then
		if PSTF_AreaRes() ~= home then go(5) elseif t > 500 then fail('never left') end
	elseif step == 5 and t == 60 then
		PSTF_Note('deaths_travel: in ' .. PSTF_AreaRes() .. ': ' .. table.concat({PSTF_Deaths()}, ' '))
		reg = travel('0400')
		if not reg then return fail('no way back: ' .. PSTF_Regions()) end
		click(reg)
		go(6)
	elseif step == 6 then
		if PSTF_AreaRes() == home then go(7) elseif t > 500 then fail('never came back') end
	elseif step == 7 and t == 60 then
		local gibs, stone, el, bodies, pieces = PSTF_Deaths()
		local left = 0
		for n in pairs(ids()) do
			local name, age, broken = PSTF_DeathOf(n)
			if name ~= 'none' then
				left = left + 1
				PSTF_Note(string.format('deaths_travel: %s, broken %d', name, broken))
				if (name == 'ice' or name == 'gibs') and broken ~= 1 then return fail(name .. ' happens again') end
			end
		end
		PSTF_Note(string.format('deaths_travel: back: %d bodies with a look, %d kept, %d pieces', left, bodies, pieces))
		if left == 0 and pieces > 0 then return fail('pieces of bodies that are gone') end
		PSTF_CenterAt(reg.x, reg.y)
		PSTF_LightShot('pst_forever/logs/deaths_travel.bmp')
		pstfTestTick = nil
		PSTF_Note('deaths_travel: ok')
	end
end
