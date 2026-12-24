-- SPDX-License-Identifier: GPL-2.0-or-later
-- Character maker: a thief, a mage and a priest, each made on the creation screen (by real clicks). Each must join with
-- the class's number, hit points (of level 3: made there), items and the appearance's own face, with the thieving points or spells picked on
-- the class's own screens. The mage and the priest cast a memorised spell; then each gets XP for the next level and goes through the record
-- screen's Level Up. Each leaves before the next one is made.
-- Run: tools\mp\test_heroes.ps1 -Only barbarian -Tests hero_class
local H = ({ amazon = { 'A', 'AMZ' }, assassin = { 'S', 'ASN' }, barbarian = { 'B', 'BRB' }, druid = { 'D', 'DRU' },
	necromancer = { 'N', 'NEC' }, paladin = { 'P', 'PAL' }, sorceress = { 'C', 'SOR' }, warlock = { 'W', 'WRL' } })[pstfHero or 'barbarian']
-- number in the list, CLASS.IDS, hit points at level 3 before constitution's bonus, points per ability, items, set, spell
local K = {
	{ name = 'thief', cls = 2, ids = 4, hp = 14, buy = { 3, 9, 9, 0, 0, 0 }, has = 'KNIFE CLUB', no = 'AX HAMMER', set = 'LD' },
	{ name = 'mage', cls = 3, ids = 1, hp = 10, buy = { 0, 9, 3, 9, 0, 0 }, has = 'KNIFE', no = 'AX CLUB', set = 'LD', spell = 'SPWI107', cast = 2107, at = 'Player1' },
	{ name = 'priest', cls = 4, ids = 3, hp = 18, buy = { 3, 0, 9, 0, 9, 0 }, has = 'HAMMER CLUB', no = 'AX KNIFE', set = 'LH', spell = 'SPPR102', cast = 1102, at = 'Myself' },
}
local k, step, t, bad, id, sw, sh, casts = 1, 1, 0, false, nil, nil, nil, 0
local function fail(s) if not bad then bad = true PSTF_Note('hero_class: TEST FAIL ' .. K[k].name .. ': ' .. s) end end
local function check(ok, s) if not ok then fail(s) end return ok end
local function click(x, y) PSTF_Input('move ' .. math.floor(x) .. ' ' .. math.floor(y) .. '; wait 60; click 1') end
-- the screens (chargen_screens.h), by real clicks: w, h = the screen's size
local function on(w, h, x, y) click((sw - w) / 2 + x, (sh - h) / 2 + y) end
local function hub(i) on(1024, 768, 213, 195 + (i - 1) * 42) end
local function list(i) on(860, 708, 196, 132 + (i - 1) * 40) end
local function listDone() on(860, 708, 543, 655) end
local function plus(i) on(860, 708, 344, 132 + (i - 1) * 50) end
local function accept() on(1024, 768, 633, 712) end
local function inParty(i) for n = 0, 7 do if PSTF_PartyId(n) == i then return true end end return false end
-- the class's own screens after the weapons: a thief's points, a mage's spells to know (the one it casts among them), a caster's to memorise
local function classScreen()
	local s = pstfCg.screen
	if s == 'thief' then for i = 1, 8 do pstfCgMore(i % 4 + 1) end
	elseif s == 'known' then pstfCg.known = { K[k].spell, 'SPWI101', 'SPWI102', 'SPWI103', 'SPWI201', 'SPWI202' }
	elseif s == 'memorise' and pstfCg.cls == 3 then pstfCg.mem = { K[k].spell, K[k].spell, 'SPWI201' }
	elseif s == 'memorise' then
		for lv = 1, 2 do pstfCgSp.level = lv for _ = 1, 6 do pstfCgSpellPick(lv == 1 and 2 or 1) end end -- the second first level one: Cure Light Wounds
	else return end
	check(pstfCgMayDone(), s .. ': Done can not be pressed')
	listDone()
end
local steps = {
	{ 60, function()
		sw, sh = Infinity_GetScreenSize()
		pstfCgOpen()
	end },
	{ 50, function() hub(1) end },
	{ 50, function() list(K[k].cls) end },
	{ 50, function() if check(pstfCg.cls == K[k].cls, 'a click picked class ' .. pstfCg.cls) then listDone() end end },
	{ 50, function() hub(2) end },
	{ 50, function() list(5) end },
	{ 50, listDone },
	{ 50, function() hub(3) end },
	{ 50, function() for a, n in ipairs(K[k].buy) do for _ = 1, n do pstfCgMore(a) end end listDone() end },
	{ 50, function() hub(4) end },
	{ 50, function() for i = 1, 5 do pstfCgMore(i) end listDone() end },
	{ 50, classScreen },
	{ 50, classScreen },
	{ 50, function() hub(5) end },
	{ 50, function()
		for i, r in ipairs(pstfCgRaces) do if r.id == (pstfHero or 'barbarian') then for _ = 1, i - 1 do pstfCuTurn(1) end end end
		check(pstfCuLook().id == (pstfHero or 'barbarian'), 'the arrows show ' .. pstfCuLook().id)
		listDone()
	end },
	{ 50, function() hub(6) end },
	{ 50, function() pstfCgName = 'The ' .. K[k].name end },
	{ 50, function() on(460, 270, 328, 211) end },
	{ 60, function() check(pstfCgReady(), 'not ready: ' .. pstfCg.done .. ' ' .. pstfCgProblem()) accept() end },
	{ 200, function()
		local last, i, _, n, f = PSTF_CgState()
		id = i
		if not check(last == 'joined' and inParty(id) and n == 'The ' .. K[k].name and f == 'WMP' .. H[2], last .. ', ' .. tostring(n) .. ', ' .. tostring(f)) then return end
		check(PSTF_Class(id) == K[k].ids, 'CLASS.IDS ' .. tostring(PSTF_Class(id)))
		local items, set = PSTF_CgItems(id)
		PSTF_Note('hero_class: ' .. K[k].name .. ' set ' .. set .. ' ' .. items .. ' max hp ' .. PSTF_Stat(id, 1) .. ' saves ' .. PSTF_Stat(id, 9, 10, 11, 12, 13))
		for r in K[k].has:gmatch('%S+') do check(items:find(':' .. r .. ';', 1, true), 'has no ' .. r .. ': ' .. items) end
		for r in K[k].no:gmatch('%S+') do check(not items:find(':' .. r .. ';', 1, true), 'has ' .. r .. ': ' .. items) end
		check(set == H[1] .. K[k].set, 'set ' .. set)
		check(tonumber(PSTF_Stat(id, 1)) >= K[k].hp, 'max hp ' .. PSTF_Stat(id, 1))
		check(tonumber((PSTF_Stat(id, 34))) == 3, 'not made at level 3: level ' .. PSTF_Stat(id, 34))
		if K[k].name == 'thief' then check(PSTF_Stat(id, 26, 27, 28, 29) ~= '0,0,0,0', 'no thieving points at the join') end
		PSTF_CenterOn(id)
		casts = PSTF_Casts(id)
		if K[k].cast then PSTF_EvalAs(id, 'Spell(' .. K[k].at .. ',' .. K[k].cast .. ')', 1) end -- a memorised one: Spell needs it
	end },
	-- { frames at most, what, may it go on already? }
	{ 1200, function()
		if K[k].cast then check(PSTF_Casts(id) > casts, 'did not cast its memorised ' .. K[k].spell) end
		PSTF_EvalAs(id, 'AddXPObject(Myself,6000)')
	end, function()
		if t % 30 == 1 then -- why a cast does not come: action (31 = Spell), busy, walking, where both stand
			local a, b, p = PSTF_Action(id, 1)
			local x, y = PSTF_SpritePos(id)
			local px, py = PSTF_SpritePos(PSTF_PartyId(0))
			PSTF_Note('hero_class: ' .. K[k].name .. ' casting: frame ' .. t .. ' action ' .. a .. ' busy ' .. b .. ' path ' .. p .. ' at ' .. tostring(x) .. ',' .. tostring(y) .. ' Player1 at ' .. tostring(px) .. ',' .. tostring(py) .. ' hp ' .. PSTF_Stat(id, 0) .. ' queue ' .. tostring(PSTF_Queue(id)))
		end
		return t > 300 and (not K[k].cast or PSTF_Casts(id) > casts)
	end },
	{ 60, function() e:GetActiveEngine():OnLeftPanelButtonClick(4) end },
	{ 60, function() Infinity_OnPortraitLClick(5) end },
	{ 60, function()
		check(currentID == id, 'the record screen shows somebody else')
		check(characterScreen:IsLevelUpButtonClickable(), 'no Level Up with 6000 XP')
		characterScreen:OnLevelUpButtonClick()
	end },
	{ 90, function()
		if not check(Infinity_IsMenuOnStack('CHARGEN_PROFICIENCIES'), 'Level Up opened nothing') then return end
		local n = chargen.extraSkillPoints
		for i = 1, 200 do -- a thief's points, in turn over the four skills
			if not createCharScreen:IsThiefSkillPlusMinusButtonClickable() or chargen.extraSkillPoints == 0 then break end
			createCharScreen:OnThiefSkillPlusMinusButtonClick(chargen.thief_skill[i % 4 + 1].id, true)
		end
		PSTF_Note('hero_class: ' .. K[k].name .. ' skill points ' .. tostring(n) .. ', left ' .. tostring(chargen.extraSkillPoints))
		check(createCharScreen:IsDoneButtonClickable(), 'Level Up can not be accepted')
		createCharScreen:OnDoneButtonClick()
	end },
	{ 90, function()
		PSTF_Note('hero_class: ' .. K[k].name .. ' levels ' .. PSTF_Stat(id, 34, 68, 69) .. ' max hp ' .. PSTF_Stat(id, 1) .. ' thief skills ' .. PSTF_Stat(id, 26, 27, 28, 29))
		check(tonumber((PSTF_Stat(id, 34))) >= 3, 'level ' .. PSTF_Stat(id, 34) .. ' after Level Up')
		if K[k].name == 'thief' then check(PSTF_Stat(id, 26, 27, 28, 29) ~= '0,0,0,0', 'no thief skills after Level Up') end
		e:GetActiveEngine():OnLeftPanelButtonClick(K[k].name == 'priest' and 6 or 4)
	end },
	{ 90, function()
		if K[k].name ~= 'priest' then return end
		local n = {}
		for lv = 1, 2 do n[lv] = 0 for _ in pairs(characters[id] and characters[id].priestSpells and characters[id].priestSpells[lv] or {}) do n[lv] = n[lv] + 1 end end
		PSTF_Note('hero_class: priest knows ' .. n[1] .. ' first and ' .. n[2] .. ' second level spells')
		check(n[1] == 6 and n[2] > 0, 'spells known ' .. n[1] .. ', ' .. n[2])
		e:GetActiveEngine():OnLeftPanelButtonClick(6)
	end },
	-- a made character chants (cast_chant.h), a woman in a woman's voice: Cloak of Warding, casting time 3, needs a level 5 caster
	-- (casting times up to 2 have BG2's one chant for everybody, PFCHS..: they can't tell)
	{ 60, function() if K[k].name == 'mage' then PSTF_CenterOn(id) PSTF_EvalAs(id, 'ChangeStat(Myself,LEVEL,12,SET)') end end },
	{ 60, function() if K[k].name == 'mage' then PSTF_EvalAs(id, 'SpellNoDec(Myself,2304)', 1) end end },
	{ 900, function()
		if K[k].name ~= 'mage' then return end
		local v = { PSTF_CastChants(-1, 1) }
		local want = string.format('%X SPWI304 PFCH%sM02', id, ({ amazon = 1, assassin = 1, sorceress = 1 })[pstfHero or 'barbarian'] and 'F' or 'M')
		PSTF_Note('hero_class: chant ' .. tostring(v[#v]))
		check(tostring(v[#v]):find(want, 1, true), 'chant ' .. tostring(v[#v]) .. ', expected ' .. want)
	end, function()
		local v = { PSTF_CastChants(-1, 1) }
		return K[k].name ~= 'mage' or tostring(v[#v]):find('SPWI304', 1, true) ~= nil
	end },
	{ 90, function() PSTF_EvalAs(id, 'LeaveParty()') end },
	{ 90, function()
		check(not inParty(id), 'did not leave')
		PSTF_EvalAs(id, 'DestroySelf()')
		if bad then return end
		PSTF_Note('hero_class: ' .. K[k].name .. ' done')
		k, step = k + 1, 0
		if not K[k] then k = k - 1 step = #steps_ + 1 PSTF_Note('hero_class: ok') end
	end },
}
steps_ = steps
function pstfDlgTest()
	if bad or not steps[step] then return end
	t = t + 1
	if t < steps[step][1] and not (steps[step][3] and steps[step][3]()) then return end
	t = 0
	local now = step
	local ok, err = pcall(steps[now][2])
	if not ok then return fail('step ' .. now .. ': ' .. tostring(err)) end
	step = step == now and now + 1 or step == 0 and 1 or step
end
PSTF_Note('hero_class: go')
