-- SPDX-License-Identifier: GPL-2.0-or-later
-- A buff through the main menu: Blessing (30 s) cast in a turn-based fight, the fight won, the game saved, quit to the main menu
-- and loaded again. It must have the ticks it was saved with (3 s less at most for the saving and the first frames, 1 s more: the engine saves
-- it with a clock a few ticks back).
-- Started by tools\tbc_mainmenu.ps1, which deletes the save it makes.
local tno, foe = PSTF_PartyId(0), 0x180018
local frames, step, at, had, folder = 0, 'start', 0, nil, nil
local function note(s) PSTF_Note('tbc_mainmenu: ' .. s) end
local function fail(s) PSTF_Note('TEST FAIL: tbc_mainmenu: ' .. s) pstfTestTick = nil end
local function go(s) step, at = s, frames note('step ' .. s) end
local function left(id)
	local best = -1
	for l in PSTF_Effects(id):gmatch('130:4096:(-?%d+)') do if tonumber(l) > best then best = tonumber(l) end end
	return best
end
function pstfTestTick()
	frames = frames + 1
	local since = frames - at
	if since > 1500 then return fail('stuck at step ' .. step) end
	if step == 'start' and frames == 5 then
		PSTF_SharedTurns(0)
		PSTF_MakeEnemy(foe)
		go('fight')
	elseif step == 'fight' then
		local id, _, party = PSTF_TbcCurrent()
		if id == tno then
			PSTF_EvalAs(tno, 'ApplySpellRES("SPPR101",Myself)')
			go('blessed')
		elseif party and since % 10 == 0 then PSTF_EndTurn() end
	elseif step == 'blessed' and since == 30 then
		note('saving in the fight: ' .. tostring(PSTF_CanSave()) .. ', buff ' .. left(tno))
		go('win')
	elseif step == 'win' then
		if PSTF_TbcCurrent() ~= -1 then
			-- a creature runs its orders in its own turn only; a dead thug's friends may join, they go the same way
			local id, _, party = PSTF_TbcCurrent()
			if since % 15 ~= 0 then return end
			if not party then PSTF_EvalAs(id, 'Kill(Myself)', 1) else PSTF_EndTurn() end
			return
		end
		if PSTF_CanSave() ~= 1 then return end
		if left(tno) < 200 then PSTF_EvalAs(tno, 'ApplySpellRES("SPPR101",Myself)') note('a fresh one: the fight took too long') end
		go('save')
	elseif step == 'save' then
		if since == 30 then e:GetActiveEngine():OnLeftPanelButtonClick(7)
		elseif since == 60 then optionsScreen:SaveGame(0)
		elseif since == 100 then
			had = left(tno)
			note('saving with ' .. had .. ' ticks left')
			saveScreen:SaveGame(#gameSaves.files, 'PSTF main menu')
		elseif since == 220 then
			if e:GetActiveEngine() ~= optionsScreen then e:GetActiveEngine():SelectEngine(optionsScreen) end
		elseif since == 240 then
			optionsScreen:QuitGame()
			go('main menu')
		end
	elseif step == 'main menu' and since == 90 then
		if e:GetActiveEngine() ~= startEngine then return fail('not at the main menu') end
		startEngine:OnLoadGameButtonClick()
		go('load')
	elseif step == 'load' and since == 60 then
		for _, r in ipairs(gameSaves.files) do
			if tostring(r.fileName):find('PSTF main menu', 1, true) then folder = r.fileName end
		end
		if not folder then return fail('the save is not in the list') end
		loadScreen:LoadGame(folder)
		go('loaded')
	elseif step == 'loaded' and e:GetActiveEngine() == worldScreen and PSTF_PartyId(0) ~= -1 then
		local now = left(PSTF_PartyId(0))
		note('loaded with ' .. now .. ' ticks left, saved with ' .. had)
		if now < had - 45 or now > had + 15 then return fail('buff ' .. had .. ' -> ' .. now) end
		note('ok') pstfTestTick = nil
	end
end
