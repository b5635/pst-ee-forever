-- SPDX-License-Identifier: GPL-2.0-or-later
-- BG3 Short clip "ax" (all-spells save 000000990, the Hive at night), played with the real mouse: Dak'kon picks Ax of
-- Torment on the hotbar (a look at the tooltip) and clicks a thug, every one of his turns; the Nameless One casts it
-- once too; the rest attack. The thugs fight back (HP kept up for three rounds). Env PSTF_TEST_TICK=1, PSTF_FEEDBACK_LOG=1.
H.id = 'bg3_ax'
local AX, AXN = 'Ax of Torment', 2310
local plan = {dak = 3, nameless = 1}
local done = 0
local function caster(id)
	local n = H.nameOf(id)
	for k, left in pairs(plan) do if n:find(k, 1, true) and left > 0 then return k end end
end
local function axTurn(id, foe)
	local casts = PSTF_Casts(id)
	H.barClick(function() return H.barTip(AX) end, 900)
	H.waitMs(200)
	H.step(function()
		if H.barOk and game:GetState() ~= 0 then
			H.hoverCreature(foe)
			H.waitMs(math.floor(H.rnd(400, 700)))
			H.clickHere()
		else
			H.note(string.format('%s: %s %s: by script', H.nameOf(id), AX, H.barOk and 'gave no target cursor' or 'not on the hotbar'))
			if not H.barOk then H.note('bar: ' .. H.barList()) end
			H.hoverCreature(foe)
			H.step(function() PSTF_EvalAs(id, 'SpellNoDec(NearestEnemyOf(Myself),' .. AXN .. ')', 1) end)
		end
		H.step(function() H.note(string.format('%s casts %s', H.nameOf(id), AX)) done = done + 1 end)
	end)
	H.waitUntil(function() return PSTF_Casts(id) > casts or not H.myTurn(id) end, 15000)
	-- watch the axe fall
	H.lookAt(foe, H.rnd(-120, 120), H.rnd(80, 120))
	H.waitMs(1500)
	H.finishTurn(id, 25000)
end
H.run(function()
	H.waitMs(13000)
	H.calibrate()
	H.step(function()
		H.makeFoes({0x180018, 0x140014, 0x1C001C, 0x220022}, 150)
		H.foeFloor, H.foeRefill = 40, 120
		H.partyFloor = 60
		H.fight{
			turn = function(id, n, round)
				local foe = H.nearestFoe(id)
				if not foe then PSTF_EndTurn() return end
				if round >= 4 then H.foeFloor = nil end
				local k = caster(id)
				if k then plan[k] = plan[k] - 1 axTurn(id, foe)
				elseif n % 3 == 1 then H.scoutAttackTurn(id, foe) else H.attackTurn(id, foe) end
			end,
			enemy = function(id) if math.random() < 0.6 then H.lookAt(id) end end,
			stop = function() return H.foesLeft() == 0 or (plan.dak == 0 and plan.nameless == 0 and done >= 4 and H.foeFloor == nil) end,
			ms = 480000,
		}
		H.step(function() H.note(done .. ' axes cast') end)
		H.waitMs(4000)
	end)
end)
