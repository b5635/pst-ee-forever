-- SPDX-License-Identifier: GPL-2.0-or-later
-- How a body looks as it dies ([deaths]): one creature per kind of death, killed the engine's way (op 12 with the type in param2's
-- high word, op 134), one after the other. Each must get its own look, the corpse must stay the engine's (dead, still there), a blow
-- that leaves -4 hit points tears nobody apart, and with the switches off nobody gets a look.
--   tools\itest.ps1 -Save 000000126 -Lua tests\ingame\deaths.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'deaths: ok|TEST FAIL'
-- (no turn-based fight: seven killing blows of seven kinds at known moments). Shots: logs\deaths_<look>_<tick>.bmp.
-- Prefix: pstfDeathsOnly = 'ice,acid' = only those; pstfDeathsCre = 'RES'; pstfDeathsAt = {x, y} = where the row stands.
local all = {
	{'gibs', 0x01000000, 60}, {'break', 0, 60, 'CMED'}, {'ice', 0x00020000, 30}, {'burnt', 0x00080000, 30}, {'shocked', 0x00040000, 30},
	{'acid', 0x00010000, 30}, {'stone', 134, 0}, {'none', 0x01000000, 24},
}
local kinds = {}
for _, k in ipairs(all) do
	if not pstfDeathsOnly or (',' .. pstfDeathsOnly .. ','):find(',' .. k[1] .. ',', 1, true) then kinds[#kinds + 1] = k end
end
local cre = pstfDeathsCre or 'CRSTGRD'
local f, i, before, id, at, bad, off = 0, 1, nil, nil, 0, {}, false
local hid0 = 0
local shots = {[2] = 1, [5] = 1, [10] = 1, [18] = 1, [30] = 1, [45] = 1, [58] = 1, [64] = 1, [75] = 1, [100] = 1, [140] = 1, [170] = 1, [200] = 1, [230] = 1, [260] = 1, [290] = 1}
local function ids() local t = {} for s in PSTF_ActorRefs():gmatch('(%-?%d+),%-?%d+;') do t[tonumber(s)] = true end return t end
local function note(s) PSTF_Note('deaths: ' .. s) end
function pstfTestTick()
	f = f + 1
	if f < 10 then return end
	local k = kinds[i]
	if not k then
		if not off then  -- once more with the switches off
			PSTF_Deaths(0, 0, 0)
			off, i, before, id = true, 1, nil, nil
			return
		end
		PSTF_Deaths(1, 1, 1)
		pstfTestTick = nil
		if #bad > 0 then PSTF_Note('TEST FAIL: deaths: ' .. table.concat(bad, '; ')) else note('ok') end
		return
	end
	if not before then
		before, at = ids(), f
		if not pstfDeathsAt then
			local x, y = PSTF_SpritePos(PSTF_PartyId(0), 1)
			pstfDeathsAt = {x + 90, y + 90}
		end
		local x, y = pstfDeathsAt[1], pstfDeathsAt[2]
		PSTF_EvalAs(PSTF_PartyId(0), string.format('CreateCreature("%s",[%d.%d],0)', k[4] or cre, x, y), 1)
	elseif not id then
		for n in pairs(ids()) do if not before[n] and PSTF_SpritePos(n, 1) then id = n end end
		if not id and f - at > 60 then bad[#bad + 1] = 'no ' .. (k[4] or cre) i, before = i + 1, nil end
		at = f
	elseif f - at == 12 then
		PSTF_SetHp(id, 20, 20)
	elseif f - at == 13 then
		local x, y = PSTF_SpritePos(id, 1)
		PSTF_CenterAt(x, y - 20)
	elseif f - at == 14 then
		if k[2] == 134 then PSTF_StatusFxApply(id, 134, 0, 0, 0) else PSTF_StatusFxApply(id, 12, k[3], k[2], 0) end
	elseif f - at > 14 then
		local t = f - at - 14
		if not off and shots[t] then PSTF_LightShot(string.format('pst_forever/logs/deaths_%s_%03d.bmp', k[1], t), 1) end
		if t == 8 then
			local name = PSTF_DeathOf(id)
			local want = off and 'none' or k[1]
			local hp = select(11, PSTF_Deaths())
			note(string.format('%s%s: look %s, %d hp left', off and 'off, ' or '', k[1], name, hp))
			if name ~= want then bad[#bad + 1] = (off and 'off, ' or '') .. k[1] .. ' looks ' .. name end
		end
		if t > (off and 12 or k[1] == 'stone' and 175 or k[1] == 'acid' and 335 or 125) then
			local name, age, broken, mark = PSTF_DeathOf(id)
			local state = PSTF_State(id, 1)
			note(string.format('%s: %s after %.1f s, broken %d, mark %d, state %s', k[1], name, age, broken, mark, tostring(state)))
			if not off then
				local gibs, stone, el, bodies, pieces, down, shaded, hidden, broke, unseen, hp, hd = PSTF_Deaths()
				note(string.format('bodies %d pieces %d down %d shaded %d hidden %d broke %d unseen %d hd %d', bodies, pieces, down, shaded, hidden, broke, unseen, hd))
				if k[1] == 'acid' and hidden == hid0 then bad[#bad + 1] = 'the acid left a body' end
				hid0 = hidden
				if (k[1] == 'ice' or k[1] == 'stone' or k[1] == 'gibs' or k[1] == 'break') and broken ~= 1 then bad[#bad + 1] = k[1] .. ' never broke up' end
			end
			PSTF_EvalAs(id, 'DestroySelf()', 1)
			i, before, id = i + 1, nil, nil
		end
	end
end
