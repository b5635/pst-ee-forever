-- SPDX-License-Identifier: GPL-2.0-or-later
-- Footage of the spell area preview for the options window's clip (tools\record_config_media.ps1 -Only spell_area): a wide foes-only
-- spell swept over a group of thugs, then a splash spell on a thug and on Dak'kon. The notes `cfg_spell_area: wide|splash|end` give the cut
-- points (<clip>.events.txt). It waits 15 s first: overlay popups after the launch.
local foes = {0x180018, 0x1C001C, 0x290029, 0x1B001B}
local f, at, step, tno, friend = 0, 0, 'start', nil, nil
local cx, cy = 0, 0
local function go(s) step, at = s, f PSTF_Note('cfg_spell_area: ' .. s) end
local function pick(...)
	for _, want in ipairs({...}) do
		for i, b in ipairs(pstfBar) do
			if type(b.tip) == 'string' and b.tip:find(want, 1, true) and b.on then  -- greyed out: nothing left to cast
				local per = pstfBarPerPage()
				if pstfBg3 then pstfBarPage = math.floor((i - 1) / per) + 1 end
				pstfBarClick(pstfBg3 and (i - 1) % per + 1 or i)
				return want
			end
		end
	end
end
local function mouse(x, y) PSTF_Input(string.format('world %d %d', math.floor(x), math.floor(y))) end
-- the mouse from a to b over n ticks, eased
local function glide(a, b, t, n)
	local k = math.min(1, t / n) k = k * k * (3 - 2 * k)
	mouse(a[1] + (b[1] - a[1]) * k, a[2] + (b[2] - a[2]) * k)
end


function pstfTestTick()
	f = f + 1
	local t = f - at
	if f == 3 then
		tno, friend = PSTF_PartyId(0), PSTF_PartyId(1)
		local x, y = PSTF_SpritePos(tno, 1)
		cx, cy = x + 330, y + 40
		for i, o in ipairs({{0, 0}, {80, 45}, {-60, 60}, {60, -50}}) do
			PSTF_EvalAs(foes[i], string.format('JumpToPoint([%d.%d])', cx + o[1], cy + o[2]), 1)
		end
	end
	if f == 12 then for _, id in ipairs(foes) do PSTF_MakeEnemy(id) PSTF_SetHp(id, 1000, 1000) end end
	if f < 20 then return end
	local cur = PSTF_TbcCurrent()
	if cur == -1 then return end
	if step == 'start' then
		if cur ~= tno then if f % 10 == 0 then PSTF_EndTurn() end return end
		if at == 0 then at = f PSTF_CenterAt(cx - 100, cy + 40) mouse(cx - 330, cy + 130) return end
		if f < 620 then return end
		if not pick('Acid Storm', 'Stygian Ice Storm', 'Horror') then PSTF_Note('TEST FAIL: cfg_spell_area: no wide spell') pstfTestTick = nil return end
		go('wide')
	elseif step == 'wide' then
		if t <= 110 then glide({cx - 330, cy + 130}, {cx + 10, cy + 10}, t, 110)
		elseif t > 140 and t <= 200 then glide({cx + 10, cy + 10}, {cx + 110, cy - 60}, t - 140, 60) end
		if t == 215 then PSTF_Input('click 3') end
		if t == 225 then
			if not pick('Ice Knife', 'Elemental Strike', 'Force Missiles') then PSTF_Note('TEST FAIL: cfg_spell_area: no splash spell') pstfTestTick = nil return end
			mouse(PSTF_ObjectPoint(foes[2]))
			go('splash')
		end
	elseif step == 'splash' then
		if t == 60 then mouse(PSTF_ObjectPoint(foes[1])) end
		if t == 110 then mouse(PSTF_ObjectPoint(friend)) end
		if t == 200 then PSTF_Input('click 3') go('end') end
	elseif t > 40 then
		PSTF_Note('cfg_spell_area: ok')
		pstfTestTick = nil
	end
end
