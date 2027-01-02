-- SPDX-License-Identifier: GPL-2.0-or-later
-- The sound of a body torn apart ([deaths] gibs) is heard: a party member really hits a creature with 1 hit point and the blow
-- is made big enough to tear it apart; PFGIB or PFGIB2 must start and be playing in the mixer for some ticks after it.
-- Every sound that starts round the blow is listed with it.
--   tools\itest.ps1 -Save 000000126 -Lua tests\ingame\gib_sound.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'gib_sound: ok|TEST FAIL' -Timeout 200
local f, round, before, id, at, hit, heard, base, bad = 0, 1, nil, nil, 0, nil, 0, {}, {}
local ROUNDS = pstfGibRounds or 6
local function note(s) PSTF_Note('gib_sound: ' .. s) end
local function ids() local t = {} for s in PSTF_ActorRefs():gmatch('(%-?%d+),%-?%d+;') do t[tonumber(s)] = true end return t end
local function starts() local t = {} for r, c in (PSTF_SoundStarts() .. ';'):gmatch('([%w_#%-]+):(%d+);') do t[r] = tonumber(c) end return t end
function pstfTestTick()
	f = f + 1
	if f < 10 then return end
	if round > ROUNDS then
		pstfTestTick = nil
		if #bad > 0 then return PSTF_Note('TEST FAIL: gib_sound: ' .. table.concat(bad, '; ')) end
		return note('ok')
	end
	if not before then
		before, at, hit, heard = ids(), f, nil, 0
		local x, y = PSTF_SpritePos(PSTF_PartyId(0), 1)
		PSTF_EvalAs(PSTF_PartyId(0), string.format('CreateCreature("CRSTGRD",[%d.%d],0)', x + 50, y + 20), 1)
	elseif not id then
		for n in pairs(ids()) do if not before[n] and PSTF_SpritePos(n, 1) then id = n end end
		if not id and f - at > 60 then bad[#bad + 1] = 'no creature' round = ROUNDS + 1 end
		at = f
	elseif f - at == 12 then
		PSTF_SetHp(id, 20, 20)
	elseif f - at == 14 then
		base = starts()
		PSTF_StatusFxApply(id, 12, 60, 0x01000000, 0)
	elseif f - at > 14 then
		local t = f - at - 14
		local n = PSTF_SoundCopies('PFGIB') + PSTF_SoundCopies('PFGIB2')
		if n > 0 then heard = heard + 1 hit = hit or t end
		if t == 40 then
			local new = {}
			for r, c in pairs(starts()) do if c > (base[r] or 0) then new[#new + 1] = r .. ' x' .. (c - (base[r] or 0)) end end
			local name, _, broken = PSTF_DeathOf(id)
			note(string.format('round %d: %s, broken %d, gib sound from tick %s for %d ticks; started: %s', round, name, broken, tostring(hit), heard, table.concat(new, ', ')))
			if name ~= 'gibs' or broken ~= 1 then bad[#bad + 1] = 'round ' .. round .. ' tore nobody apart'
			elseif heard < 4 then bad[#bad + 1] = 'round ' .. round .. ': no gib sound' end
			round, before, id = round + 1, nil, nil
		end
	end
end
