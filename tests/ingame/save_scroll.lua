-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test of the place in the list on the Save and Load screens ([menu] save_scroll, src/modules/menu/save_search.h).
-- The save list is moved down through its own scroll function, the screen closed and opened again: the engine must draw it
-- at that place, also when the place is read back from save_search.txt. With the option switched off in between it opens at
-- the top (the toggle check). The Load screen then opens at a place written to the file. Nothing is saved or loaded, and
-- the kept searches and places are put back. Needs a dozen saves.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\save_scroll.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'}
--      -Until 'save_scroll: ok|TEST FAIL' -Close -Timeout 90
local f, step, at = 0, 0, 0
local kept, tops = {}, {}
local PLACE = -430
local function note(m) PSTF_Note('save_scroll: ' .. m) end
local function restore() for m, k in pairs(kept) do PSTF_SaveSearch(m, k[1], k[2], k[3]) end end
local function fail(m)
	restore()
	PSTF_OptSet('menu.save_scroll', 1)
	PSTF_Note('TEST FAIL: save_scroll: ' .. m)
	pstfDlgTest = nil
end
if not pstfSaveScroll then PSTF_Note('TEST FAIL: save_scroll: no scroll function') return end
for _, m in ipairs({'SAVE', 'LOAD'}) do
	kept[m] = {PSTF_SaveSearch(m)}
	PSTF_SaveSearch(m, '', 0, 0)
	pstfSaves[m].loaded = nil
end

-- what the engine passes each drawn frame; move = a position to give it once
local move, frames, content, height = nil, 0, 0, 0
for _, m in ipairs({'SAVE', 'LOAD'}) do
	local orig = _G['pstfSaveScroll' .. m]
	_G['pstfSaveScroll' .. m] = function(top, h, c)
		frames, content, height, tops[m] = frames + 1, c, h, top
		if move then local t = move move = nil return t end
		return orig(top, h, c)
	end
end
local function openSave() frames, tops.SAVE = 0, nil optionsScreen:SaveGame(0) end
local function closeSave() saveScreen:OnMainCancelButtonClick() end
local function wait(n) return f - at == n end
local function go() step, at = step + 1, f end

function pstfDlgTest()
	f = f + 1
	if f < 40 then return end
	if step == 0 then e:GetActiveEngine():OnLeftPanelButtonClick(7) go()
	elseif step == 1 and wait(60) then openSave() go()
	elseif step == 2 and wait(60) then
		if frames == 0 then return fail('the engine never called the scroll function') end
		if height - content > PLACE then return fail('too few saves to scroll: ' .. content .. ' px') end
		if tops.SAVE ~= 0 then return fail('a first opening starts at ' .. tostring(tops.SAVE)) end
		move = PLACE
		go()
	elseif step == 3 and wait(45) then
		if tops.SAVE ~= PLACE then return fail('the list went to ' .. tostring(tops.SAVE)) end
		local _, _, top = PSTF_SaveSearch('SAVE')
		if top ~= PLACE then return fail('the file has ' .. tostring(top)) end
		closeSave() go()
	elseif step == 4 and wait(45) then openSave() go()
	elseif step == 5 and wait(45) then
		if tops.SAVE ~= PLACE then return fail('opened again at ' .. tostring(tops.SAVE)) end
		note('opened again at ' .. tops.SAVE .. ' of ' .. (height - content))
		closeSave() PSTF_OptSet('menu.save_scroll', 0) go()
	elseif step == 6 and wait(45) then openSave() go()
	elseif step == 7 and wait(45) then
		if tops.SAVE ~= 0 then return fail('switched off, opened at ' .. tostring(tops.SAVE)) end
		note('switched off: opened at the top')
		closeSave() PSTF_OptSet('menu.save_scroll', 1)
		pstfSaves.SAVE.loaded = nil  -- as after a start of the game: the file is read
		go()
	elseif step == 8 and wait(45) then openSave() go()
	elseif step == 9 and wait(45) then
		if tops.SAVE ~= PLACE then return fail('from the file, opened at ' .. tostring(tops.SAVE)) end
		closeSave()
		PSTF_SaveSearch('LOAD', '', 0, PLACE)
		pstfSaves.LOAD.loaded = nil
		go()
	elseif step == 10 and wait(45) then optionsScreen:LoadGame() go()
	elseif step == 11 and wait(60) then
		if tops.LOAD ~= PLACE then return fail('the load screen opened at ' .. tostring(tops.LOAD)) end
		if PSTF_Shot then PSTF_Shot('pst_forever/logs/save_scroll.bmp') end
		go()
	elseif step == 12 and wait(10) then
		restore()
		note('ok')
		pstfDlgTest = nil
	end
end
