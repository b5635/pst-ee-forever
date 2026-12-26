-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test: the BG3 layout with another mod's bottom bar (needs the mod Blizzard in Baator, whose abilities button is cut in two halves;
-- the second opens list 106, innate spells). Needs tbc.bg3_layout=1.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\mod_bar.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'}
--      -Until 'mod_bar: ok|TEST FAIL|test tick error' -Close -Timeout 60
--   1. the portraits stand in a column on the left edge and the hotbar is there (before the fix: the game's own bar);
--   2. an innate spell the Nameless One is given shows once on the hotbar, and a real click on its button arms it.
-- Prefix pstfInnate = 'RES' = another innate spell.
local res = pstfInnate or 'SPIN101'
local n, k = 0, nil
local function fail(m) PSTF_Note('TEST FAIL: mod_bar: ' .. m) pstfTestTick = nil end
function pstfTestTick()
	n = n + 1
	if n == 20 then
		if not pstfBg3 or not Infinity_IsMenuOnStack('PSTF_PORTRAITS') then return fail('the portraits are not on the left edge') end
		if #(pstfBarExtra or {}) ~= 1 or pstfBarExtra[1] ~= 106 then return fail('list 106 was not found in the bar: is Blizzard in Baator installed?') end
		local x, y = pstfPortRect(0)
		local x5, y5 = pstfPortRect(5)
		PSTF_Note(string.format('mod_bar: column: member 1 at %d,%d, member 6 at %d,%d', x, y, x5, y5))
		if x > 10 or x5 ~= x or y5 <= y then return fail('the portraits do not stand in a column') end
		Infinity_OnPortraitLClick(0)
		PSTF_EvalAs(PSTF_PartyId(0), 'AddSpecialAbility("' .. res .. '")')
	elseif n == 90 then
		local c, all = 0, {}
		for i, e in ipairs(pstfBar) do
			all[#all + 1] = (e.state or 'move') .. ':' .. e.icon .. ':' .. tostring(e.tip)
			if e.state == 106 then c, k = c + 1, i end
		end
		PSTF_Note('mod_bar: ' .. #pstfBar .. ' buttons: ' .. table.concat(all, ' | '))
		if c < 1 then return fail('no innate spell on the hotbar') end
		pstfBarPage = math.floor((k - 1) / pstfBarPerPage()) + 1
	elseif n == 100 then
		local x, y, w, h = Infinity_GetArea('pstfBarHit' .. (k - (pstfBarPage - 1) * pstfBarPerPage()))
		PSTF_Note(string.format('mod_bar: clicks button %d at %d,%d %dx%d', k, x, y, w, h))
		PSTF_Input('move ' .. math.floor(x + w / 2) .. ' ' .. math.floor(y + h / 2) .. '; wait 200; click 1')
	elseif n == 130 then
		local s = game:GetState()
		PSTF_Note('mod_bar: game state after the click ' .. s .. ', icon ' .. game:GetIconIndex())
		local q = PSTF_Queue and PSTF_Queue(PSTF_PartyId(0)) or ''
		if s == 0 and not string.find(tostring(q), '%d') then return fail('the click on the innate spell did nothing') end
		PSTF_Note('mod_bar: ok')
		pstfTestTick = nil
	end
end
