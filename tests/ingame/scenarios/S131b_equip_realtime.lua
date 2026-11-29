-- scenario: save=000000126 env=PSTF_TBC_NOFIGHT=1 timeout=5400 list=wear
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S131b: the real-time A/B of S131 (no fight, no hostile). The same steps per item, by ticks instead of turns: the
-- party members in turn (slot = item number mod party size), 5 ticks, read the stats, GiveItemCreate + XEquipItem
-- into its slot, 25 ticks, read, XEquipItem off, 25 ticks, read, DestroyItem. One line per item as S131:
--   S131b: RES slot=N name on=<stat deltas> off=<deltas left>
-- A stat left changed after the item came off (off ~= '-') in real time too is the engine's, not the round clock's.
local list = {}
local only = {}
for r in (pstfCastOnly or ''):gmatch('[^,%s]+') do only[r:upper()] = true end
for _, s in ipairs(pstfItemList or {}) do if next(only) == nil or only[s[1]] then list[#list + 1] = s end end
if #list == 0 then error('pstfItemList missing or -Only matched nothing') end
S.maxFrames = 400000
local kStats = {1, 2, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 24, 32, 36, 37, 38, 39, 40, 41, 42, 50, 51, 52, 73, 117, 145, 146, 151}
local function snap(id)
	local v = {}
	for x in (PSTF_Stat(id, (table.unpack or unpack)(kStats)) or ''):gmatch('-?%d+') do v[#v + 1] = tonumber(x) end
	return v
end
local function delta(a, b)
	local out = {}
	for i, st in ipairs(kStats) do if a[i] and b[i] and a[i] ~= b[i] then out[#out + 1] = st .. ':' .. string.format('%+d', b[i] - a[i]) end end
	return #out > 0 and table.concat(out, ',') or '-'
end
local party = {}
S.steps[10] = function()
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then party[#party + 1] = p end end
	S.note(#list .. ' wearable items, ' .. #party .. ' party members')
end
local idx, p, left = 1, nil, 0
S.tick = function(frame)
	if frame < 40 or #party == 0 then return end
	if not p then
		if idx > #list then
			S.note(string.format('%d wearables, %d left a stat changed after coming off', #list, left))
			return S.finish('equip (real time)')
		end
		p = {s = list[idx], user = party[(idx - 1) % #party + 1], t = frame, phase = 'wait'}
	end
	if p.phase == 'wait' and frame - p.t >= 5 then
		p.base, p.phase, p.t = snap(p.user), 'on', frame
		PSTF_EvalAs(p.user, string.format('GiveItemCreate("%s",Myself,0,0,0)', p.s[1]), 1)
		PSTF_EvalAs(p.user, string.format('XEquipItem("%s",Myself,%d,TRUE)', p.s[1], p.s[2]), 0)
	elseif p.phase == 'on' and frame - p.t >= 25 then
		p.on = delta(p.base, snap(p.user))
		PSTF_EvalAs(p.user, string.format('XEquipItem("%s",Myself,%d,FALSE)', p.s[1], p.s[2]), 1)
		p.phase, p.t = 'off', frame
	elseif p.phase == 'off' and frame - p.t >= 25 then
		p.off = delta(p.base, snap(p.user))
		PSTF_EvalAs(p.user, string.format('DestroyItem("%s")', p.s[1]), 1)
		S.note(string.format('S131b: %s slot=%d %s on=%s off=%s', p.s[1], p.s[2], p.s[5] ~= '' and p.s[5] or '-', p.on, p.off))
		if p.off ~= '-' then left = left + 1 end
		p = nil
		idx = idx + 1
	end
end
