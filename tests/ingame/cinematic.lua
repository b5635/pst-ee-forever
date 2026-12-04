-- SPDX-License-Identifier: GPL-2.0-or-later
-- Spell cinematics ([cinematic]): the Nameless One casts Ax of Torment (SPWI310, freeze + solid blue flashes) and then
-- Rune of Torment (SPWI914, freeze + camera zoom) at a Hive thug in the all-spells save. Asserts: the spell freeze
-- happened with the engine's UI hidden byte set and we drew the menus anyway (keep_ui), the flashes were taken over and
-- drawn see-through (soft_flash), the Rune's zoom calls went through and the zoom is the old one after it (fit_zoom), and the freeze ends with the UI byte
-- cleared. Last Celestial Host (SPWI901): it drives the camera itself (CInfinity +0x45C) and hides creatures (sprite
-- +0x3910): the log says for how long, and both are back to normal when it is over. Shots with PSTF_SHOT_DIR (menus included): look for the action bar during the axes and a blue veil, not a
-- solid blue frame.
--   tools\launch.ps1 -Save 000000990 -Lua tests\ingame\cinematic.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'} -Until 'cinematic: ok|TEST FAIL' -Close -Timeout 300
-- Toggle check: [cinematic] keep_ui=0 / soft_flash=0 / no_zoom=1 fail it at the matching assert.
local f, tno, foe = 0, nil, 0x180018
local stage, t0 = 'setup', 0
local seen = {frozen = 0, hiddenUi = 0}
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) pstfDlgTest = nil end
local function stats()
	local k, z, s, frozen, hidden, fr, ui, zs, zp, fl, dr, last = PSTF_Cinematic()
	return {keep = k, zoom = z, strength = s, frozen = frozen, hidden = hidden, freezes = fr, ui = ui,
		zskip = zs, zpass = zp, flashes = fl, drawn = dr, last = last}
end
local function cast(res)
	PSTF_SetHp(foe, 1000, 1000)
	PSTF_EvalAs(tno, 'SpellNoDec(NearestEnemyOf(Myself),' .. res .. ')', 1)
end
function pstfDlgTest()
	f = f + 1
	if not PSTF_Cinematic then return fail('PSTF_Cinematic missing: [cinematic] off?') end
	if stage == 'setup' then
		if f == 20 then
			tno = PSTF_PartyId(0)
			PSTF_MakeEnemy(foe)
			for _, st in ipairs({'LEVEL', 'LEVEL2', 'LEVEL3'}) do C:Eval('ChangeStat(Myself,' .. st .. ',20,SET)', 0) end
			local fx, fy = PSTF_SpritePos(foe, 1)
			PSTF_EvalAs(tno, string.format('JumpToPoint([%d.%d])', fx - 160, fy + 30), 1)
		elseif f == 80 then
			local s = stats()
			if s.keep ~= 1 or s.zoom ~= 0 or s.strength <= 0 or s.strength >= 100 then
				return fail(string.format('toggles keep_ui %d no_zoom %d strength %d', s.keep, s.zoom, s.strength))
			end
			cast(2310)
			stage, t0 = 'ax', f
			PSTF_Note('cinematic: Ax of Torment cast')
		end
		return
	end
	local s = stats()
	if s.frozen == 1 then
		seen.frozen = seen.frozen + 1
		if s.hidden == 1 then seen.hiddenUi = seen.hiddenUi + 1 end
	end
	if stage == 'ax' or stage == 'rune' then
		if s.frozen == 1 then seen.inFreeze = true end
		local over = seen.inFreeze and s.frozen == 0
		if over or f - t0 > 30000 then  -- the Rune's movie counts too
			if not seen.inFreeze then return fail(stage .. ': no spell freeze in ' .. (f - t0) .. ' frames') end
			PSTF_Note(string.format('cinematic: %s over after %d frames: freezes %d ui %d flashes %d drawn %d last %06X zoom skipped %d passed %d hidden now %d',
				stage, f - t0, s.freezes, s.ui, s.flashes, s.drawn, s.last, s.zskip, s.zpass, s.hidden))
			if s.hidden ~= 0 then return fail(stage .. ': the UI stays hidden after the freeze') end
			if s.ui <= 0 or seen.hiddenUi <= 0 then return fail(stage .. ': the menus were not drawn while the freeze hid them') end
			if stage == 'ax' then
				if s.flashes <= 0 then return fail('ax: no screen flash taken over') end
				if s.drawn ~= s.flashes then return fail(string.format('ax: %d flashes, %d drawn', s.flashes, s.drawn)) end
				-- Ax of Torment's blue: R 0..20, G 100..140, B 170..240 (0x00BBGGRR)
				local r, g, b = s.last % 256, math.floor(s.last / 256) % 256, math.floor(s.last / 65536) % 256
				if r > 20 or g < 100 or g > 140 or b < 170 or b > 240 then return fail(string.format('ax: flash colour %06X is not the axe blue', s.last)) end
				seen.inFreeze = false
				stage, t0 = 'wait', f
			else
				if s.zpass <= 0 then return fail('rune: no spell zoom') end
				seen.inFreeze = false
				stage, t0 = 'wait2', f
			end
		end
	elseif stage == 'wait2' and f - t0 > 240 then
		if math.abs(PSTF_Zoom() - seen.zoom) > 0.005 then return fail('rune: the zoom is not the old one') end
		cast(2901)
		seen.cam, seen.hid = 0, 0
		stage, t0 = 'host', f
		PSTF_Note('cinematic: Celestial Host cast')
	elseif stage == 'host' then
		local r, _, cam = PSTF_Renderable(foe, 1)
		local r0 = PSTF_Renderable(tno, 1)
		if cam == 1 then seen.cam = seen.cam + 1 end
		if r == 0 or r0 == 0 then seen.hid = seen.hid + 1 end
		if s.frozen == 1 then seen.inFreeze = true end
		if f - t0 > 60000 or (seen.inFreeze and s.frozen == 0 and f - t0 > 600) then
			PSTF_Note(string.format('cinematic: Celestial Host over after %d frames: camera driven %d frames, a creature hidden %d frames; now camera %d, foe shown %d, caster shown %d',
				f - t0, seen.cam, seen.hid, cam, r, r0))
			if not seen.inFreeze then return fail('host: no spell freeze') end
			if cam ~= 0 then return fail('host: the camera flag stays set') end
			if r0 == 0 or r == 0 then return fail('host: a creature stays hidden') end
			PSTF_Note('cinematic: ok')
			pstfDlgTest = nil
		end
	elseif stage == 'wait' and f - t0 > 120 then
		seen.zoom = PSTF_Zoom()
		cast(2914)
		stage, t0 = 'rune', f
		PSTF_Note('cinematic: Rune of Torment cast')
	end
end
