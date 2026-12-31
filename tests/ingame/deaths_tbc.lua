-- SPDX-License-Identifier: GPL-2.0-or-later
-- The looks of the dead ([deaths]) in a real turn-based fight: the party kills weak foes by itself, one dies of cold. Every
-- killing blow that has a look must show it on a dead body, nobody alive may have one, and the fight must end by itself.
--   tools\itest.ps1 -Save 000000990 -Lua tests\ingame\deaths_tbc.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'} -Until 'deaths_tbc: ok|TEST FAIL' -Timeout 300
local f, foes, before, seen, bad, over = 0, {}, nil, {}, {}, 0
local function ids() local t = {} for s in PSTF_ActorRefs():gmatch('(%-?%d+),%-?%d+;') do t[tonumber(s)] = true end return t end
function pstfTestTick()
	f = f + 1
	if f == 10 then
		before = ids()
		local x, y = PSTF_SpritePos(PSTF_PartyId(0), 1)
		for i = 1, 3 do PSTF_EvalAs(PSTF_PartyId(i - 1), string.format('CreateCreature("ATHUG",[%d.%d],0)', x + 40 + 40 * i, y + 30 * i), 1) end
	elseif f == 30 then
		for n in pairs(ids()) do if not before[n] and PSTF_SpritePos(n, 1) then foes[#foes + 1] = n end end
		if #foes == 0 then PSTF_Note('TEST FAIL: deaths_tbc: no foes') pstfTestTick = nil return end
		for _, n in ipairs(foes) do PSTF_SetHp(n, 6, 6) PSTF_MakeEnemy(n) end
	elseif f > 40 then
		-- one of them by cold in the middle of the fight: weapons alone may kill all three without a look
		if f == 50 then PSTF_StatusFxApply(foes[1], 12, 60, 0x00020000, 0) end
		local alive = 0
		for _, n in ipairs(foes) do
			local dead = math.floor((tonumber((PSTF_State(n, 1))) or 0) / 2048) % 2 == 1
			local name = PSTF_DeathOf(n)
			if not dead then
				alive = alive + 1
				if name ~= 'none' then bad[#bad + 1] = 'alive and ' .. name end
			elseif name ~= 'none' and not seen[n] then
				seen[n] = name
				PSTF_Note(string.format('deaths_tbc: foe %X: %s', n, name))
			end
		end
		if alive == 0 then over = over + 1 end
		if over == 150 then
			pstfTestTick = nil
			if #bad > 0 then return PSTF_Note('TEST FAIL: deaths_tbc: ' .. bad[1]) end
			if seen[foes[1]] ~= 'ice' then return PSTF_Note('TEST FAIL: deaths_tbc: the cold does not show') end
			PSTF_Note('deaths_tbc: ok')
		end
	end
end
