-- SPDX-License-Identifier: GPL-2.0-or-later
-- The uses of the weapon actions between fights, in two runs. The first: the Nameless One uses Lacerate on a thug
-- (pictures of the hotbar, of the armed button and of the thug's debuff icon), the thug dies, the game is saved as "PSTF weapon uses". The second, started
-- from that save, finds 1 use left, 4 hours later still 1, and 2 after a rest.
-- Run: tools\\weapon_uses.ps1 (it deletes the save it made). Pictures: pst_forever/logs/weapon_uses_{bar,armed,icon}.bmp.
local f, step, at, foe, before = 0, 0, 0, -1, nil
local LOGS = 'pst_forever/logs/weapon_uses_'
local function go(n) step, at = n, f end
local function finish(m) PSTF_Note('weapon_uses: ' .. m) pstfDlgTest = nil end
local function left() local on, what = PSTF_WeaponActs(PSTF_PartyId(0)) return tonumber(string.match(what, 'lacerate=(%d)') or -1), what, on end
local function kept() return PSTF_Trigger(PSTF_PartyId(0), 0x400F, 1, '', 'GLOBALPFUSESSEEN', 1) == 1 end
local function near() local x, y = PSTF_SpritePos(PSTF_PartyId(0), 1) return x, y end
local function newest()
	local _, list = PSTF_Actors(1200)
	local t = {}
	for id in string.gmatch(list, '(%-?%d+),%-?%d+,%-?%d+;') do
		if before and not before[tonumber(id)] then return tonumber(id) end
		t[tonumber(id)] = true
	end
	if not before then before = t end
end
function pstfDlgTest()
	f = f + 1
	if f < 60 then return end
	local tno, age = PSTF_PartyId(0), f - at
	if f - at > 3000 then return finish('TEST FAIL stuck in step ' .. step) end
	if step == 0 then
		if select(3, left()) ~= 1 then return finish('TEST FAIL gameplay.weapon_actions is off') end
		if kept() then
			local n, what = left()
			PSTF_Note('weapon_uses: loaded ' .. what)
			if n ~= 1 then return finish('TEST FAIL after the load: ' .. what) end
			PSTF_Note('weapon_uses: waited ' .. PSTF_Wait(4))
			return go(20)
		end
		-- no fight yet: the hotbar has them already, greyed out
		game:SelectAll() Infinity_OnPortraitLClick(0) pstfBarCollect()
		local seen, usable = 0, 0
		for k, e in ipairs(pstfBar) do if e.id == 'lacerate' or e.id == 'precise' then seen = seen + 1 if pstfMv[e.id] then usable = usable + 1 end end end
		PSTF_Note(string.format('weapon_uses: before the fight %d of 2 on the hotbar, %d usable', seen, usable))
		PSTF_Shot(LOGS .. 'nofight.bmp')
		if seen ~= 2 or usable ~= 0 then return finish('TEST FAIL the hotbar out of a fight') end
		PSTF_SharedTurns(0) PSTF_Swarm(0)
		PSTF_SetHp(tno, 400, 400)
		go(1)
	elseif step == 1 and age == 60 then
		PSTF_EvalAs(tno, 'SetGlobal("PFUSESSEEN","GLOBAL",1)', 0)
		newest()
	elseif step == 1 and age == 120 then
		local x, y = near()
		PSTF_EvalAs(tno, string.format('CreateCreature("ATHUG",[%d.%d],0)', math.floor(x + 60), math.floor(y + 10)), 0)
	elseif step == 1 and age == 200 then
		foe = newest() or -1
		if foe == -1 then return finish('TEST FAIL no thug') end
		PSTF_SetHp(foe, 3000, 3000)
		PSTF_EvalAs(foe, 'ChangeStat(Myself,SAVEVSDEATH,40,SET)', 1)
		PSTF_EvalAs(tno, 'ChangeStat(Myself,THAC0,-20,SET)', 1)
		go(2)
	elseif step == 2 and age == 60 then PSTF_MakeEnemy(foe) go(3)
	elseif step == 3 then
		local cur = PSTF_TbcCurrent()
		if cur ~= tno then
			mine = nil
			for i = 1, 7 do if cur == PSTF_PartyId(i) and age % 20 == 0 then PSTF_EndTurn() end end
			return
		end
		mine = (mine or 0) + 1
		if mine == 90 then PSTF_CenterOn(tno) PSTF_Shot(LOGS .. 'bar.bmp')
		elseif mine == 110 then
			if not PSTF_Maneuver('lacerate') then return finish('TEST FAIL lacerate was refused: ' .. select(2, left())) end
		elseif mine == 140 then PSTF_Shot(LOGS .. 'armed.bmp')
		elseif mine == 150 then PSTF_EvalAs(tno, 'Attack(NearestEnemyOf(Myself))', 1) go(4) end
	elseif step == 4 then
		local icons = PSTF_Conditions(foe)
		if string.find(icons, '#lacerate', 1, true) then
			local x, y = PSTF_SpritePos(foe, 1)
			PSTF_HoverAt(x, y)
			seen = (seen or 0) + 1
			if seen == 40 then PSTF_Shot(LOGS .. 'icon.bmp') PSTF_Note('weapon_uses: icons ' .. icons) end
			if seen == 60 then PSTF_HoverAt(-1, -1) PSTF_EvalAs(foe, 'Kill(Myself)', 1) PSTF_SetHp(foe, 1) go(5) end
		elseif left() == 1 and age > 600 and not seen then return finish('TEST FAIL Lacerate missed: run again') end
	elseif step == 5 then
		if PSTF_TbcCurrent() ~= -1 then
			if age % 120 == 0 then PSTF_EvalAs(foe, 'Kill(Myself)', 1) end
			if age % 50 == 0 then PSTF_EndTurn() end
			return
		end
		go(6)
	elseif step == 6 and age == 500 then
		if PSTF_CanSave() ~= 1 then return finish('TEST FAIL the game can not be saved now') end
		PSTF_Note('weapon_uses: saving ' .. select(2, left()))
		if left() ~= 1 then return finish('TEST FAIL one use should be gone') end
		e:GetActiveEngine():OnLeftPanelButtonClick(7)
		go(7)
	elseif step == 7 and age == 60 then optionsScreen:SaveGame(0) go(8)
	elseif step == 8 and age == 90 then saveScreen:SaveGame(#gameSaves.files, 'PSTF weapon uses') go(9)
	elseif step == 9 and age == 300 then finish('save ok')
	elseif step == 20 and age == 120 then
		if left() ~= 1 then return finish('TEST FAIL 4 hours gave uses back: ' .. select(2, left())) end
		C:Eval('RestPartyEx(0,10,FALSE)', 0)
		go(21)
	elseif step == 21 and age > 60 and left() == 2 then finish('rest ok: ' .. select(2, left())) end
end
