-- SPDX-License-Identifier: GPL-2.0-or-later
-- The options window's clips of the deaths ([deaths]; tools/record_config_media.ps1): thugs in a row, killed one after the other.
-- Prefix: pstfShow = {{look, damage bits or 134, damage, wait in ticks before it}, ..}; pstfShowFor = ticks after the last one, pstfShowMs = that in ms;
-- a fifth value = only a hit that shows on it, nobody dies; pstfShowShots = 'NAME' = the picture of every tick goes to logs\frames_NAME.
local list = pstfShow or {{'ice', 0x00020000, 30, 0}, {'burnt', 0x00080000, 30, 8}, {'shocked', 0x00040000, 30, 8}, {'acid', 0x00010000, 30, 8}}
local cre, long = pstfShowCre or 'ATHUG', pstfShowFor or 220
local f, made, known, x0, y0, at, n, start, last = 0, {}, nil, nil, nil, 0, 0, nil, 0
local function ids() local t = {} for s in PSTF_ActorRefs():gmatch('(%-?%d+),%-?%d+;') do t[tonumber(s)] = true end return t end
function pstfTestTick()
	f = f + 1
	if f < 10 then return end
	if f == 10 then
		x0, y0 = PSTF_SpritePos(PSTF_PartyId(0), 1)
		x0, y0 = x0 + (pstfShowAt and pstfShowAt[1] or 0), y0 + (pstfShowAt and pstfShowAt[2] or 150)
		known = ids()
		PSTF_UnselectAll()
	elseif #made < #list then
		if (f - 11) % 6 == 0 then
			PSTF_EvalAs(PSTF_PartyId(0), string.format('CreateCreature("%s",[%d.%d],%d)', cre, x0 + 78 * (#made - (#list - 1) / 2), y0, 0), 1)
		elseif (f - 11) % 6 == 5 then
			for i in pairs(ids()) do if not known[i] and PSTF_SpritePos(i, 1) then made[#made + 1], known[i] = i, true end end
		end
		if f > 200 then PSTF_Note('TEST FAIL: deaths_show: no creatures') pstfTestTick = nil end
		at = f
	elseif n == 0 then
		if f == at + 1 then
			PSTF_CenterAt(x0, y0 - 30)
			for _, i in ipairs(made) do PSTF_EvalAs(i, 'ChangeAIScript("",0)', 1) PSTF_SetHp(i, 20, 20) end
		elseif f == at + 60 then n, at = 1, f PSTF_Note('title deaths') end
	end
	if n > 0 and pstfShowShots and pstfTestTick then
		start = start or Infinity_GetClockTicks()
		PSTF_LightShot(string.format('pst_forever/logs/frames_%s/%06d.bmp', pstfShowShots, Infinity_GetClockTicks() - start), 1)
	end
	if n == 0 or n == 1 and f == at then
	elseif n <= #list then
		local k = list[n]
		if f - at >= k[4] then
			if k[2] == 134 then PSTF_StatusFxApply(made[n], 134, 0, 0, 0) elseif k[5] then PSTF_StatusFxHit(made[n], k[2], k[3]) else PSTF_StatusFxApply(made[n], 12, k[3], k[2], 0) end
			n, at, last = n + 1, f, Infinity_GetClockTicks()
		end
	elseif f - at > long or pstfShowMs and Infinity_GetClockTicks() - last > pstfShowMs then
		pstfTestTick = nil
		PSTF_Note('deaths_show: ok')
	end
end
