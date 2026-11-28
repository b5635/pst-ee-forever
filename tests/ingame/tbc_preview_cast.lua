-- SPDX-License-Identifier: GPL-2.0-or-later
-- The hover move preview waits while a party member casts (Hive save 000000126): on Dak'kon's turn the preview shows,
-- then he casts Magic Missile (SPWI107) at Morte; from the order until the spell went off and its missiles landed
-- there is no preview line (pstfTbc.pathFt 0, pstfTbc.pv says why: cast order / acting / casting / projectile), then it comes
-- back (he has not walked: his movement is left).
--   tools\launch.ps1 -Save 000000126 -Lua tests\ingame\tbc_preview_cast.lua -Env @{PSTF_TEST_TICK='1'; PSTF_FEEDBACK_LOG='1'}
--     -Until 'tbc_preview_cast: ok|TEST FAIL' -Close -Timeout 300
local thug = 0x180018
local frames, dak, morte_slot, step, at = 0, -1, -1, 0, 0
local seen, casts0, cast_frame, bad = {}, 0, -1, 0
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) PSTF_PreviewAt(-1, -1) pstfTestTick = nil end
local function name(id)
	local _, _, _, _, ref = PSTF_SpritePos(id, 1)
	return ref and Infinity_FetchString(ref) or tostring(id)
end
local isCast = {[31] = true, [95] = true, [113] = true, [114] = true, [181] = true, [191] = true, [192] = true,
	[34] = true, [97] = true}

function pstfTestTick()
	frames = frames + 1
	if frames == 2 then
		for s = 0, 7 do
			local id = PSTF_PartyId(s)
			if id ~= -1 then
				local nm = name(id)
				if nm:find('Dak') then dak = id end
				if nm:find('Morte') then morte_slot = s end
			end
		end
		if dak == -1 or morte_slot == -1 then return fail("Dak'kon and Morte must be in the party") end
		PSTF_EvalAs(dak, 'AddXPObject(Myself,3000000)')
		local x, y = PSTF_SpritePos(dak, 1)
		PSTF_EvalAs(thug, string.format('JumpToPoint([%d.%d])', math.floor(x + 160), math.floor(y)), 1)
		return
	end
	if frames == 8 then PSTF_MakeEnemy(thug) return end
	if frames < 12 then return end
	local cur = PSTF_TbcCurrent()
	if cur == -1 then
		if frames > 600 then fail('no fight started') end
		return
	end
	if step == 0 then
		if cur ~= dak then
			if frames % 10 == 0 and PSTF_PartyId(0) ~= -1 then
				for i = 0, 7 do if PSTF_PartyId(i) == cur then PSTF_EndTurn() end end
			end
			return
		end
		local x, y = PSTF_SpritePos(dak, 1)
		PSTF_PreviewAt(math.floor(x - 60), math.floor(y + 20))
		step, at = 1, frames
		return
	end
	if cur ~= dak then return fail('Dak\'kon\'s turn ended during the test (pv ' .. tostring(pstfTbc.pv) .. ')') end
	if step == 1 and frames - at == 20 then
		PSTF_Note(string.format('tbc_preview_cast: before the cast -> %d ft, pv "%s"', pstfTbc.pathFt or 0, pstfTbc.pv or '?'))
		if (pstfTbc.pathFt or 0) <= 0 or pstfTbc.pv ~= '' then return fail('no move preview before the cast') end
		casts0 = PSTF_Casts(dak)
		PSTF_EvalAs(dak, 'SpellNoDec(Player' .. (morte_slot + 1) .. ',2107)')
		step, at = 2, frames
		return
	end
	if step == 2 then
		local act = PSTF_Action(dak, 1)
		local pv, ft = pstfTbc.pv or '?', pstfTbc.pathFt or 0
		seen[pv] = (seen[pv] or 0) + 1
		if cast_frame < 0 and PSTF_Casts(dak) > casts0 then
			cast_frame = frames
			PSTF_Note('tbc_preview_cast: cast went off ' .. (frames - at) .. ' frames after the order (pv "' .. pv .. '")')
		end
		-- the order is queued on the next tick: from then on, no line while the cast runs
		if frames - at >= 3 and cast_frame < 0 and ft > 0 then
			bad = bad + 1
			PSTF_Note(string.format('tbc_preview_cast: preview %d ft while casting (action %d, pv "%s")', ft, act, pv))
		end
		if frames - at >= 3 and isCast[act] and ft > 0 then bad = bad + 1 end
		if cast_frame > 0 and pv == '' and ft > 0 then
			local list = {}
			for k, v in pairs(seen) do list[#list + 1] = string.format('"%s" x%d', k, v) end
			table.sort(list)
			PSTF_Note(string.format('tbc_preview_cast: preview back %d frames after the cast, %d ft (states %s)',
				frames - cast_frame, ft, table.concat(list, ', ')))
			if bad > 0 then return fail(bad .. ' frames showed the preview while casting') end
			if not (seen['cast order'] or seen.acting or seen.casting) then return fail('the gate never said cast order/acting/casting') end
			if not seen.projectile then return fail('the preview did not wait for the missiles') end
			PSTF_PreviewAt(-1, -1)
			PSTF_Note('tbc_preview_cast: ok')
			pstfTestTick = nil
			return
		end
		if frames - at > 400 then
			return fail(string.format('no preview back (cast %s, pv "%s", %d ft)', tostring(cast_frame > 0), pv, ft))
		end
	end
end
