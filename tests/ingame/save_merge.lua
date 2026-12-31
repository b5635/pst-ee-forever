-- SPDX-License-Identifier: GPL-2.0-or-later
-- [tbc] save_merge: Litany of Curses checks one d20 at -3 and at +0. Off: two banners a cast. On: one, and it says failed when either did.
--   tools\launch.ps1 -Save 000000990 -Lua tests\ingame\save_merge.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'save_merge: ok|TEST FAIL' -Close -Timeout 90
local foe, morte = 0x180018, nil
local f, casts, on, from = 0, 0, 0, {0, 0}
local EVERY = 150  -- ticks between casts (a round has to pass)
local bad = {}
local function counts() local _, g, b = PSTF_SaveBanner() return {g, b} end
local function note(m) PSTF_Note('save_merge: ' .. m) end
function pstfTestTick()
	f = f + 1
	if f == 3 then
		local i = 0
		for v in PSTF_PartyNames():gmatch('[^,]+') do if v == 'Morte' then morte = PSTF_PartyId(i) end i = i + 1 end
		local x, y = PSTF_SpritePos(morte, 1)
		if game:GetPartyAI() then game:ToggleAI() end
		PSTF_EvalAs(foe, string.format('JumpToPoint([%d.%d])', x + 60, y), 1)
		PSTF_EvalAs(foe, 'ChangeStat(Myself,SAVEVSDEATH,11,SET)')
		for _, s in ipairs({'SAVEVSWANDS', 'SAVEVSPOLY', 'SAVEVSBREATH', 'SAVEVSSPELL'}) do PSTF_EvalAs(foe, 'ChangeStat(Myself,' .. s .. ',11,SET)') end
		PSTF_SetHp(foe, 3000, 3000)
		PSTF_OptSet('tbc.save_merge', 0)
		PSTF_OptSet('tbc.hide_banner', 0)  -- Annah's tries to hide would count too
	end
	if f < 20 then return end
	local t = (f - 20) % EVERY
	if t == 0 then
		if casts == 3 then on = 1 PSTF_OptSet('tbc.save_merge', 1) end
		if casts == 8 then
			PSTF_OptSet('tbc.save_merge', 1)
			PSTF_OptSet('tbc.hide_banner', 1)
			PSTF_Note(#bad == 0 and 'save_merge: ok' or 'TEST FAIL: save_merge: ' .. table.concat(bad, ' | '))
			pstfTestTick = nil
			return
		end
		casts, from = casts + 1, counts()
		PSTF_EvalAs(morte, 'SpellNoDecRES("SPIN101",NearestEnemyOf(Myself))', 1)
		if casts == 1 then PSTF_MakeEnemy(foe) end
	elseif t == EVERY - 1 then
		local c = counts()
		local good, failed = c[1] - from[1], c[2] - from[2]
		note(string.format('cast %d, merge %d: %d saved, %d failed', casts, on, good, failed))
		if good + failed ~= (on == 1 and 1 or 2) then bad[#bad + 1] = string.format('cast %d, merge %d: %d banners', casts, on, good + failed) end
	end
end
