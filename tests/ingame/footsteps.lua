-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test for [sound] footsteps (src/modules/sound/footsteps.cpp): every party member walks alone; whoever has feet is heard with
-- the right armour, whoever floats is not.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\footsteps.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'}
--      -Until 'footsteps: ok|TEST FAIL' -Close -Timeout 90
-- Toggle check: the same inside tools\with_ini.ps1 -Set 'sound.footsteps=0' -Run { .. }: then no step may be heard, and it says so.
local WANT = {Morte = '', Ignus = '', Dakkon = 'C', Vhailor = 'P', Nordom = 'P'}  -- script name -> armour letter, '' = silent; others: plain
local who, T, step, walk, asked, heard, last, walkers = 0, PSTF_WorldTicks(), 'pick', 0, 0, 0, '', 0
local kinds, names = {}, {}
for n in tostring(PSTF_PartyNames()):gmatch('[^,;%s]+') do names[#names + 1] = n end
local wal, chain, was, starts = {}, {}, {}, 0
for f in ('SWDGTA'):gmatch('.') do for i = 1, 6 do chain[#chain + 1] = 'PFS' .. f .. 'C' .. i end end
for f = 1, 6 do for _, v in ipairs({'', 'A', 'B', 'C', 'D'}) do wal[#wal + 1] = 'WAL_0' .. f .. v end end
local id
local function finish(err)
	PSTF_Note(err and ('TEST FAIL: footsteps: ' .. err) or 'footsteps: ok')
	pstfTestTick = nil
end

function pstfTestTick()
	local t = PSTF_WorldTicks() - T
	if step == 'pick' then
		if t < 15 then return end
		id = PSTF_PartyId(who)
		if not id or id <= 0 then
			if walkers < 3 then return finish('only ' .. walkers .. ' walked: proves nothing') end
			if PSTF_Footsteps() == 1 and not (kinds.silent and kinds.plain and kinds.C) then return finish('no silent, plain or chain walker: proves nothing') end
			return finish()
		end
		local x, y = PSTF_SpritePos(id, 1)
		for _, d in ipairs({{200, 0}, {-200, 0}, {0, 150}, {0, -150}, {140, 110}, {-140, -110}}) do
			local _, ok = PSTF_WalkCost(x + d[1], y + d[2])
			if ok == 1 then
				local _, n = PSTF_Footsteps(id)
				asked, heard, walk, last, starts = n, 0, 0, '', 0
				PSTF_EvalAs(id, string.format('MoveToPoint([%d.%d])', x + d[1], y + d[2]), 1)
				step, T = 'walk', PSTF_WorldTicks()
				return
			end
		end
		who = who + 1
		return
	end
	local _, _, _, _, _, path = PSTF_SpritePos(id, 1)
	if path == 1 then walk = walk + 1 end
	local on, n, s = PSTF_Footsteps(id)
	if s ~= '' and n > asked and PSTF_SoundCopies(s) > 0 then heard, last = heard + 1, s end
	for _, c in ipairs(chain) do
		local k = PSTF_SoundCopies(c)
		if k > (was[c] or 0) then starts = starts + k - (was[c] or 0) end
		was[c] = k
	end
	if t < 45 then return end
	local name = names[who + 1] or '?'
	PSTF_Note(string.format('footsteps: switch %d, %s: walked %d looks, %d cells, a step playing in %d, last %s, steps in chain heard anywhere %d', on, name, walk, n - asked, heard, s, starts))
	if walk >= 20 then
		walkers = walkers + 1
		if on == 0 then
			if n > 0 or heard > 0 then return finish('steps with the switch off') end
			for _, w in ipairs(wal) do if PSTF_SoundCopies(w) > 0 then return finish(w .. ' plays with the switch off') end end
		else
			local want
			for k, v in pairs(WANT) do if name:upper():find(k:upper()) then want = v end end
			if n - asked < 2 then return finish(name .. ' was never asked for a step') end
			if want == '' then
				if s ~= '' or heard > 0 then return finish(name .. ' floats and was heard') end
				kinds.silent = true
			else
				if heard == 0 then return finish(name .. ' was not heard') end
				if not s:match('^PFS[SWDGTA]' .. (want or '') .. '%d$') then return finish(name .. ' steps with ' .. s) end
				-- a step every 8 ticks of the walk (about 45 of them; without our interval there are 40 and more)
				if want == 'C' and (starts < 3 or starts > 8) then return finish(starts .. ' steps in one walk') end
				kinds[want or 'plain'] = true
			end
		end
	end
	who, step, T = who + 1, 'pick', PSTF_WorldTicks()
end
