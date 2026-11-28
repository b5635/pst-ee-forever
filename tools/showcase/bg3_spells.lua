-- SPDX-License-Identifier: GPL-2.0-or-later
-- BG3 Short clip "spells" (all-spells save 000000990, the Hive at night), played with the real mouse: each caster's
-- turn opens with its spell picked on the hotbar (a look at the tooltip), then a click on the thug. Two rounds of
-- big spells; the rest attack. A spell the hotbar does not list (or that gives no target cursor) is cast by script
-- (logged with the bar's list) so the clip still has it. Env PSTF_TEST_TICK=1, PSTF_FEEDBACK_LOG=1.
H.id = 'bg3_spells'
-- party name -> spells in order {hotbar tooltip text, spell number}
local plan = {
	nameless = {{'Stygian Ice Storm', 2705}, {'Mechanus Cannon', 2807}},
	grace = {{'Spiritual Hammer', 1204}, {'Call Lightning', 1301}},
	["dak'kon"] = {{'Chain Lightning', 2604}, {'Ax of Torment', 2310}},
	ignus = {{'Fiery Rain', 2313}, {'Conflagration', 2902}},
}
local done = 0
local function castTurn(id, foe, sp)
	local casts = PSTF_Casts(id)
	H.barClick(function() return H.barTip(sp[1]) end, 800)
	H.waitMs(200)
	H.step(function()
		if H.barOk and game:GetState() ~= 0 then
			H.hoverCreature(foe)
			H.waitMs(math.floor(H.rnd(300, 600)))
			H.clickHere()
		else
			H.note(string.format('%s: %s %s: by script', H.nameOf(id), sp[1], H.barOk and 'gave no target cursor' or 'not on the hotbar'))
			if not H.barOk then H.note('bar: ' .. H.barList()) end
			H.hoverCreature(foe)
			H.step(function() PSTF_EvalAs(id, 'SpellNoDec(NearestEnemyOf(Myself),' .. sp[2] .. ')', 1) end)
		end
		H.step(function() H.note(string.format('%s casts %s', H.nameOf(id), sp[1])) done = done + 1 end)
	end)
	H.waitUntil(function() return PSTF_Casts(id) > casts or not H.myTurn(id) end, 15000)
	H.lookAt(foe, H.rnd(-160, 160), H.rnd(90, 140))
	H.finishTurn(id, 25000)
end
H.run(function()
	H.waitMs(13000)
	H.calibrate()
	H.step(function()
		local first = PSTF_MakeEnemyNearest()
		H.foes = {first}
		PSTF_SetHp(first, 150, 150)
		H.makeFoes({0x180018, 0x140014, 0x1C001C}, 150)
		H.foeFloor, H.foeRefill = 40, 120
		H.partyFloor = 60
		H.fight{
			turn = function(id, n, round)
				local foe = H.nearestFoe(id)
				if not foe then PSTF_EndTurn() return end
				local p = plan[H.nameOf(id)]
				if round >= 3 then H.foeFloor = nil end
				if p and #p > 0 then castTurn(id, foe, table.remove(p, 1)) else H.attackTurn(id, foe) end
			end,
			enemy = function(id) if math.random() < 0.5 then H.lookAt(id) end end,
			ms = 540000,
		}
		H.step(function() H.note(done .. ' spells cast') end)
		H.waitMs(3000)
	end)
end)
