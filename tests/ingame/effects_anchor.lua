-- SPDX-License-Identifier: GPL-2.0-or-later
-- What hits or tears apart a creature is drawn at that creature's place: over it, but behind whoever stands in front of it. The Nameless
-- One stands right in front of each victim: cold, fire and lightning hits, then a body torn to pieces, a frozen one that breaks. Also
-- once the body itself is no longer drawn it must keep its place behind him, and in front of the one behind (Annah): the engine draws a
-- creature under everybody from the moment it dies, also while it still stands.
--   tools\itest.ps1 -Save 000000126 -Lua tests\ingame\effects_anchor.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'effects_anchor: ok|TEST FAIL'
-- (no fight: both must stand still). Shots: logs\anchor_<what>_<tick>.bmp: nothing may lie over the Nameless One.
local kinds = {{'cold', 2, 0}, {'fire', 8, 0}, {'shock', 4, 0}, {'gibs', 0x01000000, 60}, {'ice', 0x00020000, 60}}
local f, i, before, id, at, px, py, bad = 0, 1, nil, nil, 0, nil, nil, {}
local shots = {[4] = 1, [8] = 1, [14] = 1, [96] = 1, [100] = 1}
local function ids() local t = {} for s in PSTF_ActorRefs():gmatch('(%-?%d+),%-?%d+;') do t[tonumber(s)] = true end return t end
function pstfTestTick()
	f = f + 1
	if f < 10 then return end
	local k, tno, back = kinds[i], PSTF_PartyId(0), PSTF_PartyId(2)
	if not k then
		pstfTestTick = nil
		if #bad > 0 then return PSTF_Note('TEST FAIL: effects_anchor: ' .. table.concat(bad, '; ')) end
		return PSTF_Note('effects_anchor: ok')
	end
	if not before then
		if not px then px, py = PSTF_SpritePos(tno, 1) px, py = px + 60, py + 100 end
		before, at = ids(), f
		PSTF_EvalAs(PSTF_PartyId(1), string.format('CreateCreature("CRSTGRD",[%d.%d],0)', px, py), 1)
	elseif not id then
		for n in pairs(ids()) do if not before[n] and PSTF_SpritePos(n, 1) then id = n end end
		at = f
		if id then
			local x, y = PSTF_SpritePos(id, 1)
			PSTF_EvalAs(tno, string.format('JumpToPoint([%d.%d])', x + 6, y + 22), 1)
			PSTF_EvalAs(back, string.format('JumpToPoint([%d.%d])', x - 14, y - 22), 1)
			PSTF_CenterAt(x, y - 20)
		end
	elseif f - at == 20 then
		PSTF_SetHp(id, 20, 20)
	elseif f - at == 22 then
		if k[3] > 0 then PSTF_StatusFxApply(id, 12, k[3], k[2], 0) else PSTF_StatusFxHit(id, k[2], 15) end
	elseif f - at > 22 then
		local t = f - at - 22
		if shots[t] then PSTF_LightShot(string.format('pst_forever/logs/anchor_%s_%03d.bmp', k[1], t), 1) end
		if t == 14 and (k[1] == 'fire' or k[1] == 'shock') then
			local style, _, _, _, _, _, _, anchored, _, gap, deferred = PSTF_StatusFxIwd()
			if style ~= 1 or not anchored or anchored < 1 or not deferred or deferred < 1 or gap ~= 1 then
				bad[#bad + 1] = k[1] .. ': Icewind hit VVC not over the victim (style ' .. tostring(style) .. ', anchored ' ..
					tostring(anchored) .. ', deferred ' .. tostring(deferred) .. ', gap ' .. tostring(gap) .. ')'
			end
		end
		if t == 10 or (t == 98 and k[1] == 'ice') then
			local his, mine, hers = PSTF_OcclusionSlot(tno), PSTF_OcclusionSlot(id), PSTF_OcclusionSlot(back)
			PSTF_Note(string.format('effects_anchor: %s at %d: behind %d, victim %d, in front %d', k[1], t, hers, mine, his))
			if mine < 0 or his <= mine or mine <= hers then bad[#bad + 1] = k[1] .. ': not in its place between the two' end
		end
		if t > (k[1] == 'ice' and 104 or 50) then
			PSTF_EvalAs(id, 'DestroySelf()', 1)
			i, before, id = i + 1, nil, nil
		end
	end
end
