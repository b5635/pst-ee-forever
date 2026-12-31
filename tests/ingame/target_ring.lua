-- SPDX-License-Identifier: GPL-2.0-or-later
-- The ring under a single target ([spellarea] single), with the real mouse in a turn-based fight (all-spells save 000000990):
--   1. the plain attack cursor over a foe: amber ring; none over a friend or the bare ground;
--   2. Magic Missile picked: a ring under the foe pointed at, red under a friend, none over the ground, and never an area;
--   3. switched off in the options: none; on again: back;
--   4. the action used: no ring over a foe any more, except under the one the attack is still on its way to.
--   tools\launch.ps1 -Save 000000990 -Lua tests\ingame\target_ring.lua -Env @{PSTF_TEST_TICK='1'} -Until 'target_ring: ok|TEST FAIL'
--     -Close -Timeout 120
local foe = 0x180018
local f, at, step, tno, friend, bad = 0, 0, 'start', nil, nil, nil
local function note(m) PSTF_Note('target_ring: ' .. m) end
local function issue(m) note('ISSUE ' .. step .. ': ' .. m) bad = bad or (step .. ': ' .. m) end
local function go(s) step, at = s, f note(s) end
local function finish() PSTF_Note(bad and 'TEST FAIL: target_ring: ' .. bad or 'target_ring: ok') pstfTestTick = nil end
local function pick(want)
	for i, b in ipairs(pstfBar) do
		if type(b.tip) == 'string' and b.tip:find(want, 1, true) and b.on then
			local per = pstfBarPerPage()
			if pstfBg3 then pstfBarPage = math.floor((i - 1) / per) + 1 end
			pstfBarClick(pstfBg3 and (i - 1) % per + 1 or i)
			return true
		end
	end
end
local function point(id) local x, y = PSTF_ObjectPoint(id) PSTF_Input(string.format('world %d %d', x, y)) end
local gx, gy = 0, 0
local function ground() PSTF_Input(string.format('world %d %d', gx, gy)) end
local function want(id, tone, what)
	local got, t, res = PSTF_TargetRing()
	note(string.format('%s: ring under %s, colour %s, for "%s"', what, tostring(got), tostring(t), tostring(res)))
	if got ~= id then return issue(what .. ': the ring is under ' .. tostring(got) .. ', not ' .. id) end
	if id ~= -1 and t ~= tone then issue(what .. ': colour ' .. tostring(t)) end
	if PSTF_SpellArea() == 1 then issue(what .. ': an area too') end
end
local function shot(n) PSTF_LightShot('pst_forever/logs/target_ring_' .. n .. '.bmp', 1) end
function pstfTestTick()
	f = f + 1
	local t = f - at
	if f == 3 then
		tno, friend = PSTF_PartyId(0), PSTF_PartyId(1)
		if game and game:GetPartyAI() then game:ToggleAI() end
		PSTF_SharedTurns(0)
		for i = 0, 5 do PSTF_SetInitiative(PSTF_PartyId(i), i == 0 and 1 or 8) end
		PSTF_SetInitiative(foe, 9)
		local x, y = PSTF_SpritePos(tno, 1)
		PSTF_EvalAs(foe, string.format('JumpToPoint([%d.%d])', x + 230, y + 40), 1)
		PSTF_SetHp(foe, 3000, 3000)
	elseif f == 12 then PSTF_MakeEnemy(foe) end
	if f < 20 then return end
	local cur = PSTF_TbcCurrent()
	if step == 'start' then
		if cur ~= tno then
			if cur ~= -1 and f % 10 == 0 then PSTF_EndTurn() end
			if f > 1500 then issue('never his turn') finish() end
			return
		end
		if at == 0 then
			at = f
			local x, y = PSTF_SpritePos(tno, 1)
			PSTF_CenterAt(x + 80, y)
			gx, gy = x + 120, y + 90
			return
		end
		if t >= 30 then go('attack') point(foe) end
		return
	end
	if step == 'attack' then
		if t == 20 then want(foe, 0, 'attack') shot('attack') point(friend) end
		if t == 34 then want(-1, 0, 'a friend') ground() end
		if t == 48 then want(-1, 0, 'the ground') go('spell') end
	elseif step == 'spell' then
		if t == 2 and not pick('Magic Missile') then issue('no Magic Missile on the hotbar') return finish() end
		if t == 6 then point(foe) end
		if t == 22 then want(foe, 0, 'spell at a foe') shot('spell') point(friend) end
		if t == 38 then want(friend, 1, 'spell at a friend') shot('friend') ground() end
		if t == 52 then want(-1, 0, 'spell over the ground') point(foe) end
		if t == 64 then PSTF_OptSet('spellarea.single', 0) end
		if t == 70 then want(-1, 0, 'switched off') PSTF_OptSet('spellarea.single', 1) end
		if t == 76 then want(foe, 0, 'on again') PSTF_Input('click 3') end
		if t == 90 then go('used') PSTF_EvalAs(tno, 'Attack(NearestEnemyOf(Myself))', 1) ground() end
	elseif step == 'used' then
		local _, _, _, used = PSTF_TbcCurrent()
		if t == 8 then if select(2, PSTF_Side(tno, 1)) == -1 then issue('he attacks nobody') end
			want(select(2, PSTF_Side(tno, 1)), 0, 'on the way to the attack')  -- the nearest one: not always our foe
		 shot('way') end
		if cur ~= tno or t > 500 then
			if (select(4, PSTF_TargetRing()) or 0) < 30 then issue('hardly any ring was drawn') end
			return finish()
		end
	end
end
