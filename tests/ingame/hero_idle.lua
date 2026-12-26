-- SPDX-License-Identifier: GPL-2.0-or-later
-- A Diablo hero left standing: his two standing fidgets (SF1, SF2) are longer than the 16 pictures the game's own people have
-- (docs/HERO_ART.md). The engine must play each one to its last picture, one after the other, and then go back to the stand.
-- The engine picks one of the two at random, so the test asks for the one that does not come up.
-- Run: tools\mp\test_heroes.ps1 -Only amazon -Tests hero_idle
local WANT = { amazon = { 32, 24 }, assassin = { 32, 30 }, barbarian = { 48, 25 }, druid = { 43, 24 }, necromancer = { 44, 24 },
	paladin = { 39, 26 }, sorceress = { 32, 24 }, warlock = { 44, 24 } }  -- pictures with bare fists
local H = ({ amazon = { 9, 1 }, assassin = { 10, 1 }, barbarian = { 11 }, druid = { 12 },
	necromancer = { 13 }, paladin = { 14 }, sorceress = { 15, 1 }, warlock = { 16 } })[pstfHero or 'barbarian']
local n, id, over, seq, from, last, top, jump, seen, logged = 0, nil, false, nil, 0, -1, 0, 0, {}, {}
local want = WANT[pstfHero or 'barbarian']
local function note(s) PSTF_Note('hero_idle: ' .. s) end
local function fail(s) if not over then over = true note('TEST FAIL ' .. s) end end
-- a sequence just ended: its first, last picture and largest step
local function ended()
	if not seq then return end
	local k = 'sequence ' .. seq .. ' ran from picture ' .. from .. ' to ' .. top .. ', largest step ' .. jump
	if not logged[k] then logged[k] = true note(k) end
	for i, w in ipairs(want) do if from <= 1 and top == w - 1 and jump <= 2 then seen[i] = seq end end
end
function pstfDlgTest()
	if over then return end
	n = n + 1
	if n == 40 then
		local why = PSTF_CgCreate(pstfHero or 'barbarian', 1, H[1], 'Bul-Kathos', 9, 3, 9, 0, 0, 0, 0, 6, 1, 2, 0, 2, 0, H[2] and 7 or 4)
		if why ~= '' then fail('refused: ' .. why) end
	elseif n == 300 then
		local how
		how, id = PSTF_CgState()
		if how ~= 'joined' then return fail(how) end
		PSTF_CenterOn(id)
	end
	if n == 330 then PSTF_EvalAs(id, 'SelectWeaponAbility(10,0)', 1) end  -- bare fists
	if n < 500 then return end
	if n == 500 then
		local _, set = PSTF_CgItems(id)
		note('set ' .. tostring(set))
		if string.sub(tostring(set), -1) ~= 'F' then return fail('he should have bare fists') end
	end
	-- the engine tosses a coin between the two (sequences 23 and 24): the one that did not come up by itself is asked for
	if n >= 5000 and n % 1000 == 0 then
		for i = 1, 2 do if not seen[i] then PSTF_EvalAs(id, 'PlaySequence(' .. 22 + i .. ')', 1) note('asked for sequence ' .. 22 + i) break end end
	end
	local _, _, frame, s = string.match(PSTF_AnimProbe(id), '(%-?%d+) (%-?%d+) (%-?%d+) (%-?%d+)')
	frame, s = tonumber(frame), tonumber(s)
	if s ~= seq then
		ended()
		seq, from, last, top, jump = s, frame, frame, frame, 0
	elseif frame ~= last then
		if frame > last then jump = math.max(jump, frame - last) end
		last, top = frame, math.max(top, frame)
	end
	if seen[1] and seen[2] then
		over = true
		note('ok, both fidgets ran whole: sequences ' .. seen[1] .. ' and ' .. seen[2])
	elseif n > 12000 then fail('not both fidgets in all this time: ' .. tostring(seen[1]) .. ' ' .. tostring(seen[2])) end
end
