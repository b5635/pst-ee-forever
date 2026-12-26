-- SPDX-License-Identifier: GPL-2.0-or-later
-- HD art of a Diablo hero (character maker): makes one, checks that his sprite is drawn from the HD files and has a shadow, then
-- opens the record sheet and the inventory for the pictures <pstfShots>/hd_*.bmp.
-- With env PSTF_FILE_LOG=1 (test_heroes.ps1 sets it) the log names the HD portrait pages the engine loads: MOS9200..MOS9343.
-- Run: tools\mp\test_heroes.ps1 -Only barbarian -Tests hires_heroes
local H = ({ amazon = { 'A', 9, 1 }, assassin = { 'S', 10, 1 }, barbarian = { 'B', 11 }, druid = { 'D', 12 },
	necromancer = { 'N', 13 }, paladin = { 'P', 14 }, sorceress = { 'C', 15, 1 }, warlock = { 'W', 16 } })[pstfHero or 'barbarian']
local n, id, over, slot, lit = 0, nil, false, nil, 0
local function note(s) PSTF_Note('hires_heroes: ' .. s) end
local function fail(s) if not over then over = true note('TEST FAIL ' .. s) end end
local function shot(s) if pstfShots then PSTF_Shot(pstfShots .. '/hd_' .. s .. '.bmp', 1) end end
local function drawn()
	local all, files = 0, 0
	for res, c in string.gmatch(PSTF_HiresDrawn('D'), '([A-Z0-9]+)=(%d+)') do
		if #res == 8 and res:sub(5, 6) == H[1] .. 'L' then all, files = all + tonumber(c), files + 1 end
	end
	return all, files
end
function pstfDlgTest()
	if over then return end
	n = n + 1
	-- in the lighting's creature list = he has depth files (sprite_depth.py run), so he throws a shadow and is lit
	if n > 400 and n < 660 then
		for _, pose in ipairs({ 'WLK', 'STD', 'STC' }) do lit = math.max(lit, (PSTF_LightCreatures('D' .. pose .. H[1] .. 'L'))) end
	end
	if n == 40 then
		local why = PSTF_CgCreate(pstfHero or 'barbarian', 1, H[2], 'Bul-Kathos', 9, 3, 9, 0, 0, 0, 0, 6, 1, 2, 0, 2, 0, H[3] and 7 or 4)
		if why ~= '' then fail('refused: ' .. why) end
	elseif n == 300 then
		local how
		how, id = PSTF_CgState()
		if how ~= 'joined' then return fail(how) end
		for i = 0, 8 do if PSTF_PartyId(i) == id then slot = i end end
		if not slot then return fail('not in the party') end
		PSTF_CenterOn(id)
	elseif n == 400 then PSTF_EvalAs(id, 'RandomWalk()')
	elseif n == 560 then  -- out of the crowd, to see his shadow in the picture
		local x, y = PSTF_SpritePos(PSTF_PartyId(0), 1)
		PSTF_EvalAs(id, string.format('JumpToPoint([%d.%d])', math.floor(x) - 230, math.floor(y) + 110), 1)
	elseif n == 600 then PSTF_CenterOn(id)
	elseif n == 670 then shot('world')
	elseif n == 700 then
		local all, files = drawn()
		note('sprite: ' .. all .. ' HD draws from ' .. files .. ' files')
		if all < 100 then return fail('his sprite is not drawn from the HD files') end
		note('lighting: ' .. lit .. ' of him in the creature list')
		if lit < 1 then return fail('he has no shadow: no depth files (.DEP)') end
		note('sheet opens')
		e:GetActiveEngine():OnLeftPanelButtonClick(4)
	elseif n == 760 then Infinity_OnPortraitLClick(slot)
	elseif n == 900 then
		if currentID ~= id then return fail('the sheet shows ' .. tostring(currentID)) end
		shot('sheet')
	elseif n == 930 then note('inventory opens') e:GetActiveEngine():OnLeftPanelButtonClick(3)
	elseif n == 990 then Infinity_OnPortraitLClick(slot)
	elseif n == 1130 then shot('inventory')
	elseif n == 1160 then
		over = true
		note('ok')
	end
end
note('go')
