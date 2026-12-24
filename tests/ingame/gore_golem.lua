-- SPDX-License-Identifier: GPL-2.0-or-later
-- What is not alive does not bleed: the Modron Maze's constructs give sparks and metal bits (METAL), no blood and no drips when
-- badly hurt; a living armoured guard beside them still bleeds. Materials: data/hitmat.2da, all creatures: `tools/hitmat.py audit`.
--   tools\itest.ps1 -Save 000000126 -Lua tests\ingame\gore_golem.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'gore_golem: ok|TEST FAIL'
local want = {{'CHIGH', 'METAL'}, {'CMED', 'METAL'}, {'CLOW', 'METAL'}, {'CBOSS', 'METAL'}, {'CRSTGRD', 'ARMORED'}}
local f, i, before, id, base, bad, at = 0, 1, nil, nil, 0, {}, 0
local function done()
	if #bad > 0 then PSTF_Note('TEST FAIL: gore_golem: ' .. table.concat(bad, '; ')) else PSTF_Note('gore_golem: ok') end
	pstfTestTick = nil
end
local function ids() local t = {} for s in PSTF_ActorRefs():gmatch('(%-?%d+),%-?%d+;') do t[tonumber(s)] = true end return t end
function pstfTestTick()
	f = f + 1
	if f < 10 then return end
	if f == 10 then
		for s = 0, 7 do local p = PSTF_PartyId(s) if p ~= -1 then PSTF_SetHp(p, 500, 500) end end   -- the party does not drip
		return
	end
	if not before then
		if not want[i] then return done() end
		before, at = ids(), f
		local x, y = PSTF_SpritePos(PSTF_PartyId(0), 1)
		PSTF_EvalAs(PSTF_PartyId(0), string.format('CreateCreature("%s",[%d.%d],0)', want[i][1], x + 70, y + 40), 1)
	elseif not id then
		for k in pairs(ids()) do if not before[k] and PSTF_SpritePos(k, 1) then id = k end end
		if not id then
			if f - at > 60 then PSTF_Note('gore_golem: no creature file ' .. want[i][1]) i, before = i + 1, nil end
			return
		end
		at, base = f, (PSTF_GoreDrips())
	elseif f - at == 10 then
		PSTF_SetHp(id, 20, 100)
		local m = PSTF_GoreHit(id, 3)
		if m ~= want[i][2] then bad[#bad + 1] = want[i][1] .. ' is ' .. m .. ', want ' .. want[i][2] end
	elseif f - at == 25 then
		if i == 1 then PSTF_LightShot('pst_forever/logs/gore_golem.bmp') end
		local n = PSTF_GoreDrips() - base
		local drips = want[i][2] == 'ARMORED' and 1 or 0
		PSTF_Note(string.format('gore_golem: %s: %d dripping', want[i][1], n))
		if n ~= drips then bad[#bad + 1] = string.format('%s: %d dripping, want %d', want[i][1], n, drips) end
		PSTF_EvalAs(id, 'DestroySelf()', 1)
	elseif f - at > 35 then i, id, before = i + 1, nil, nil end
end
