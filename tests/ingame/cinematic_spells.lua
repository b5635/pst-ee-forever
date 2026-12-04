-- SPDX-License-Identifier: GPL-2.0-or-later
-- The big screen spells, one after another (all-spells save 000000990, night): each is cast by the Nameless One at a Hive thug. When
-- it is over, the view's zoom is the one from before ([cinematic] fit_zoom) and the screen tint has faded out (tint_end: Infernal Orb
-- stayed orange for good), else the test fails. Shots every pstfBigEvery ms: pst_forever\logs\big_<RES>_<NNN>.bmp; look at them with
-- `python -I tools/big_sheet.py OUT.png [RES[:every[:from-to]] ..]`.
--   tools\launch.ps1 -Save 000000990 -Lua tests\ingame\cinematic_spells.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'} -Until 'cinematic_spells: ok|TEST FAIL' -Close -Timeout 500
-- The five spell movies (CANNON, METEOR, CONFLAG, RUNE, DRAGON) play with Baldur.lua 'Disable Movies' = 0 (log `movie: RES asked for`). Toggle check: cinematic.tint_end=0 fails it at SPWI218.
-- A prefix line picks spells: pstfBig = {{'SPWI803', 2803, 5}} (resref, SPELL.IDS number, seconds it lasts at least, 'live' = it does not stop the world)
local list = pstfBig or {
	{'SPWI218', 2218, 9, 'live'},    -- Infernal Orb
	{'SPWI803', 2803, 5},    -- Deathbolt
	{'SPWI705', 2705, 9},    -- Stygian Ice Storm
	{'SPWI807', 2807, 7},    -- Mechanus Cannon
	{'SPWI802', 2802, 16},   -- Meteor Storm Bombardment
	{'SPWI902', 2902, 10},   -- Conflagration
	{'SPWI912', 2912, 8},    -- Abyssal Fury
	{'SPWI914', 2914, 6},    -- Rune of Torment
	{'SPWI901', 2901, 5},    -- Celestial Host
}
local every = pstfBigEvery or 300
local f, i, st, t0, cur, tno, foe, shots, zoom, froze, tries = 0, 0, 'setup', 0, nil, nil, 0x180018, 0, 0, false, 1
local function now() return Infinity_GetClockTicks() end
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) pstfDlgTest = nil end
local function cast() PSTF_EvalAs(tno, 'SpellNoDec(NearestEnemyOf(Myself),' .. cur[2] .. ')', 1) end
function pstfDlgTest()
	f = f + 1
	if not PSTF_Zoom then return fail('PSTF_Zoom missing: [cinematic] fit_zoom off?') end
	if f == 20 then
		tno = PSTF_PartyId(0)
		for _, l in ipairs({'LEVEL', 'LEVEL2', 'LEVEL3'}) do C:Eval('ChangeStat(Myself,' .. l .. ',25,SET)', 0) end
		C:Eval('ChangeStat(Myself,THAC0,-10,SET)', 0)
		PSTF_MakeEnemy(foe)
	elseif f == 60 then
		st, t0 = 'next', now()
	end
	local t = now() - t0
	if st == 'next' and t > 1500 then
		i = i + 1
		cur = list[i]
		if not cur then
			PSTF_Note('cinematic_spells: ok')
			pstfDlgTest = nil
			return
		end
		local _, _, h = PSTF_SpritePos(foe, 1)
		if not h or h <= 0 then foe = PSTF_MakeEnemyNearest() end
		PSTF_SetHp(foe, 3000, 3000)
		PSTF_SetHp(tno, 2000, 2000)
		local x, y = PSTF_SpritePos(foe, 1)
		PSTF_EvalAs(tno, string.format('JumpToPoint([%d.%d])', x - 160, y + 30), 1)
		st, t0 = 'stand', now()
	elseif st == 'stand' and t > 700 then
		PSTF_CenterOn(tno)
		zoom = PSTF_Zoom()
		cast()
		PSTF_Note('cinematic_spells: cast ' .. cur[1])
		st, t0, shots, froze, tries = 'cast', now(), 0, false, 1
	elseif st == 'cast' then
		if t >= shots * every + 600 then
			PSTF_LightShot(string.format('pst_forever/logs/big_%s_%03d.bmp', cur[1], shots))
			shots = shots + 1
		end
		local _, _, _, frozen = PSTF_Cinematic()
		if frozen == 1 then froze = true end
		if not froze and cur[4] ~= 'live' and t > 10000 * tries then  -- a hit broke the cast
			tries = tries + 1
			PSTF_Note('cinematic_spells: cast again ' .. cur[1] .. ' ' .. tostring(PSTF_Action(tno, 1)))
			cast()
		end
		if t > 200000 then return fail(cur[1] .. ': the world stays frozen') end
		if t > cur[3] * 1000 and frozen == 0 and (froze or cur[4] == 'live' or t > 40000) then
			if not froze and cur[4] ~= 'live' then return fail(cur[1] .. ': never began') end
			 st, t0 = 'after', now()
		end
	elseif st == 'after' and t > 2500 then
		local tod, applied = PSTF_LightGlobal()
		local z = PSTF_Zoom()
		PSTF_Note(string.format('cinematic_spells: %s over: zoom %.2f (was %.2f), tint %06X (light %06X)', cur[1], z, zoom, applied, tod))
		if math.abs(z - zoom) > 0.005 then return fail(string.format('%s: zoom %.2f, was %.2f', cur[1], z, zoom)) end
		if applied ~= tod then return fail(string.format('%s: the screen tint %06X stays (light %06X)', cur[1], applied, tod)) end
		st, t0 = 'next', now()
	end
end
