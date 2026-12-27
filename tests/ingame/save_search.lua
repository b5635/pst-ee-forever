-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test of the search and sort on the Load and Save screens ([menu] save_search, src/modules/menu/save_search.h).
-- On each screen: the band is there (search box, sort switch), the list shows pstfSaves.<MENU>.shown, a word from one
-- save's name leaves only matching rows (any case), a click on our row 1 sets the game's currentSave to that save's own
-- row, A to Z and newest first order the rows, and the kept search comes back as it was. Nothing is saved or loaded.
-- The log line `menu: save search SAVE: ... text fields: ...` names the row fields the engine gives (where the area is).
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\save_search.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1';
--      PSTF_SHOT_DIR='<dir>'; PSTF_SHOT_EVERY_MS='700'} -Until 'save_search: ok|TEST FAIL' -Close
-- Toggle check: under tools\with_ini.ps1 -Set 'menu.save_search=0' it must fail with "no search box".
local f, step, at = 0, 0, 0
local kept = {}
local function note(m) PSTF_Note('save_search: ' .. m) end
local function fail(m) PSTF_Note('TEST FAIL: save_search: ' .. m) pstfDlgTest = nil end

local function check(menu)
	if not pstfSaves or not Infinity_GetArea('pstfSaveFind' .. menu) then return 'no search box on the ' .. menu .. ' screen' end
	local s, files = pstfSaves[menu], gameSaves and gameSaves.files
	if not files or #files < 2 then return 'fewer than two saves on the ' .. menu .. ' screen' end
	kept[menu] = {PSTF_SaveSearch(menu)}
	local function sync() pstfSaveSync(menu, 'currentSave') end
	_G['pstfSaveFind' .. menu] = ''
	s.sort = 0
	sync()
	if #s.shown ~= #files then return menu .. ': ' .. #s.shown .. ' rows shown of ' .. #files .. ' with no search' end
	-- a word of one save's name, in capitals: that save stays, rows without it go
	local pick, word
	for i, r in ipairs(files) do
		local w = tostring(r.fileName or ''):gsub('^%d+%-', ''):match('%a%a%a%a+')
		if w then pick, word = i, w break end
	end
	if not word then return menu .. ': no save name with a word of four letters' end
	_G['pstfSaveFind' .. menu] = string.upper(word)
	sync()
	local found = false
	for _, o in ipairs(s.shown) do
		if o == pick then found = true end
		if pstfSaveHay(files[o]) ~= '' and not pstfSaveHay(files[o]):find(pstfSaveFold(word), 1, true) then
			return menu .. ': row ' .. o .. ' shown without "' .. word .. '"'
		end
	end
	if not found then return menu .. ': the save named with "' .. word .. '" is not shown' end
	-- a click on our first row: the game's own row number goes into currentSave
	_G['pstfSaveRow' .. menu] = 1
	sync()
	if currentSave ~= s.shown[1] then return menu .. ': currentSave ' .. tostring(currentSave) .. ' after a click on row 1 (' .. tostring(s.shown[1]) .. ')' end
	-- A to Z, then newest first
	_G['pstfSaveFind' .. menu] = ''
	pstfSaveSortNext(menu)
	sync()
	for i = 2, #s.shown do
		local a, b = files[s.shown[i - 1]], files[s.shown[i]]
		if pstfSaveHay(a) ~= '' and pstfSaveHay(b) ~= '' and pstfSaveTitle(a) > pstfSaveTitle(b) then return menu .. ': A to Z has ' .. pstfSaveTitle(a) .. ' before ' .. pstfSaveTitle(b) end
	end
	pstfSaveSortNext(menu)
	sync()
	local newest = 0
	for i = 2, #s.shown do
		local a, b = files[s.shown[i - 1]], files[s.shown[i]]
		local ta, tb = PSTF_SaveTime(tostring(a.fileName)), PSTF_SaveTime(tostring(b.fileName))
		if pstfSaveHay(a) ~= '' and pstfSaveHay(b) ~= '' and ta < tb then return menu .. ': newest first has an older save first' end
		newest = math.max(newest, ta)
	end
	if newest == 0 then return menu .. ': PSTF_SaveTime found no save folder' end
	note(string.format('%s: %d rows, "%s" keeps row %d, row 1 click -> currentSave %d, sorts ok', menu, #files, word, pick, s.shown[1] or -1))
end

local function restore(menu)
	local k = kept[menu]
	if not k then return end
	_G['pstfSaveFind' .. menu], pstfSaves[menu].sort = k[1], k[2]
	pstfSaveSync(menu, 'currentSave')
	PSTF_SaveSearch(menu, k[1], k[2])
end

function pstfDlgTest()
	f = f + 1
	if f < 40 then return end
	if step == 0 then
		e:GetActiveEngine():OnLeftPanelButtonClick(7)
		step, at = 1, f
	elseif step == 1 and f - at == 60 then
		optionsScreen:SaveGame(0)
		step, at = 2, f
	elseif step == 2 and f - at == 90 then
		if not Infinity_IsMenuOnStack('SAVE') then return fail('the save screen did not open') end
		local why = check('SAVE')
		if why then return fail(why) end
		step, at = 3, f
	elseif step == 3 and f - at == 120 then  -- time for a shot of the sorted list
		restore('SAVE')
		saveScreen:OnMainCancelButtonClick()
		step, at = 4, f
	elseif step == 4 and f - at == 60 then
		optionsScreen:LoadGame()  -- last: its Back button ends the game
		step, at = 5, f
	elseif step == 5 and f - at == 90 then
		if not Infinity_IsMenuOnStack('LOAD') then return fail('the load screen did not open') end
		local why = check('LOAD')
		if why then return fail(why) end
		step, at = 6, f
	elseif step == 6 and f - at == 120 then
		restore('LOAD')
		note('ok')
		pstfDlgTest = nil
	end
end
