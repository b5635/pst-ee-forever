-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test: the classic bottom bar ([tbc] bg3_layout=0, or turn-based combat off) with an 9-member party shows all
-- nine portraits (ui_layout.h ClassicBarBig), and the last three work: a real click on the 7th, 8th and 9th portrait selects
-- that member. Shot: the PSTF_SHOT_DIR frames.
-- Run: tools\with_ini.ps1 -Set 'tbc.bg3_layout=0' -Run { tools\launch.ps1 -Save 000000201 -Lua tests\ingame\party8_bar.lua
--      -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'; PSTF_SHOT_DIR='<dir>'; PSTF_SHOT_EVERY_MS='700'}
--      -Until 'party8_bar: ok|TEST FAIL' -Close }
-- Then the wheel on the right (inventory, map, spells, record) and the way back to the game: these have click shapes of
-- their own (boundingPoints), which the engine leaves behind when an item moves (PSTF_MoveItem moves them).
-- With bg3_layout=1 it fails at once (the left column has the portraits): the toggle check.
local n, order, slot, at, clicked = 0, {}, 8, 0, nil

local btn, logOn, sw0, sh0 = 0, nil, 0, 0

-- name, a point inside the button's shape (bar px), side it moves to, the screen that must be up after the click
local wheel = {
	{'inventory', 897, 32, 1, function() return e:GetEngineInventory() end},
	{'map', 921, 22, 1, function() return e:GetEngineMap() end},
	{'mage spells', 947, 22, 1, function() return e:GetEngineWizSpell() end},
	{'priest spells', 947, 61, 1, function() return e:GetEnginePriestSpell() end},
	{'record', 896, 54, 1, function() return e:GetEngineCharacter() end},
	{'return to game', 43, 64, -1, function() return worldScreen end},
}
local w, wat = 0, 0

local function fail(msg)
	PSTF_Note('TEST FAIL: party8_bar: ' .. msg)
	pstfDlgTest = nil
end

function pstfDlgTest()
	n = n + 1
	if n == 60 then
		for v in PSTF_Party():match('order=([^ ]+)'):gmatch('[^,]+') do order[#order + 1] = tonumber(v) end
		if #order ~= 9 then return fail('party is not 9: ' .. PSTF_Party()) end
		if not pstfBarSlot then return fail('the bottom bar has no 9-slot layout') end
		local x, y, g = pstfBarSlot(8)
		PSTF_Note(string.format('party8_bar: buttons %d px out, portraits %.1f px apart', pstfBarShift(), g))
		if x + g > 848 + pstfBarShift() then return fail('the 9th portrait reaches past the bar\'s portraits: ' .. x + g) end
	end
	if n == 100 then
		sw0, sh0 = Infinity_GetScreenSize()
		at = n
		local orig = Infinity_OnPortraitLClick
		Infinity_OnPortraitLClick = function(k) clicked = k return orig(k) end
	end
	if at > 0 and n == at then
		local sw, sh = Infinity_GetScreenSize()
		local x, y, g = pstfBarSlot(slot)
		PSTF_UnselectAll()
		PSTF_Input(string.format('move %d %d; wait 100; click 1', math.floor((sw - 1024) / 2 + x + g / 2), math.floor(sh - 85 + y + g / 3)))
	end
	if at > 0 and n == at + 90 then
		local ids = tostring(PSTF_Formation(0, 0)):match('ids=([%d,%-]+)') or '?'
		PSTF_Note('party8_bar: slot ' .. slot .. ' clicked: portrait ' .. tostring(clicked) .. ', selected ' .. ids)
		if clicked ~= slot then return fail('the click reached portrait ' .. tostring(clicked) .. ', not ' .. slot) end
		slot = slot - 1
		if slot == 5 then
			at, btn = 0, n
			-- the buttons that moved: the combat log (right end), formations (left end)
			local x0 = math.floor((sw0 - 1024) / 2)
			logOn = Infinity_IsMenuOnStack('WORLD_COMBATLOG')
			PSTF_Input(string.format('move %d %d; wait 100; click 1', x0 + 994 + pstfBarShift() + 12, sh0 - 85 + 14))
		else
			at = n + 10
		end
	end
	if btn > 0 and n == btn + 90 then
		if Infinity_IsMenuOnStack('WORLD_COMBATLOG') == logOn then return fail('the combat log button does not answer where it is drawn') end
		PSTF_Input(string.format('move %d %d; wait 100; click 1', math.floor((sw0 - 1024) / 2) + 84 - pstfBarShift() + 12, sh0 - 85 + 14))
	end
	if btn > 0 and n == btn + 180 then
		if not Infinity_IsMenuOnStack('WORLD_FORMATION') then return fail('the formations button does not answer where it is drawn') end
		w, wat = 1, n
	end
	if w > 0 and n == wat + 1 then
		local b = wheel[w]
		PSTF_Input(string.format('move %d %d; wait 100; click 1', math.floor((sw0 - 1024) / 2) + b[2] + b[4] * pstfBarShift(), sh0 - 85 + b[3]))
	end
	if w > 0 and n == wat + 90 then
		if e:GetActiveEngine() ~= wheel[w][5]() then return fail('a click on ' .. wheel[w][1] .. ' did not open it') end
		PSTF_Note('party8_bar: ' .. wheel[w][1] .. ' answers')
		w, wat = w + 1, n
		if w > #wheel then
			PSTF_Note('party8_bar: ok')
			pstfDlgTest = nil
		end
	end
end
