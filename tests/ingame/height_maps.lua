-- SPDX-License-Identifier: GPL-2.0-or-later
-- Pictures of an area's height, normal and lit views at one spot, to compare two sets of lighting maps (tools/make_heights.py).
-- Shots: pst_forever\logs\heights_<tag>_{off,lit,light,height,normal}.bmp. Prefix: pstfHeights = {tag='new', x=700, y=2250,
-- ignus={930, 2200}} (Ignus stands there: without a light close by both sets look the same); party=true looks at the first party member.
--   tools\launch.ps1 -Save 000000202 -Lua tests\ingame\height_maps.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'height_maps: ok|TEST FAIL' -Close
local o = pstfHeights or {}
local views = { { 'off', 4 }, { 'lit', 0 }, { 'light', 1 }, { 'height', 9 }, { 'normal', 10 } }
local f, i = 0, 1
function pstfTestTick()
	f = f + 1
	if f < 60 then return end
	if f == 60 and o.ignus then
		local id = PSTF_FindActor('Ignus')
		if not id or id <= 0 then  -- not in this save's party
			PSTF_EvalAs(PSTF_PartyId(0), string.format('CreateCreature("IGNUS",[%d.%d],0)', o.ignus[1], o.ignus[2]))
			id = 0
		end
		PSTF_Note('height_maps: area ' .. tostring(PSTF_AreaRes()) .. ', Ignus ' .. tostring(id))
		if id ~= 0 then PSTF_EvalAs(id, string.format('JumpToPoint([%d.%d])', o.ignus[1], o.ignus[2]), 1) end
	end
	if f == 60 and not o.ignus then PSTF_Note('height_maps: area ' .. tostring(PSTF_AreaRes())) end
	if f == 80 then
		local x, y = o.x or 700, o.y or 2250
		if o.party then x, y = PSTF_SpritePos(PSTF_PartyId(0)) end
		PSTF_CenterAt(x, y)
	end
	local t = (f - 120) % 12
	if f < 120 then return end
	if t == 0 then PSTF_LightDebug(views[i][2]) end
	if t == 6 then PSTF_LightShot(string.format('pst_forever\\logs\\heights_%s_%s.bmp', o.tag or 'now', views[i][1]), 1) end
	if t == 11 then
		i = i + 1
		if i > #views then
			PSTF_LightDebug(0)
			PSTF_Note('height_maps: ok')
			pstfTestTick = nil
		end
	end
end
