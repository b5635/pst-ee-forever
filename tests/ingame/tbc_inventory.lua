-- SPDX-License-Identifier: GPL-2.0-or-later
-- Potions drunk on the inventory screen in a turn-based fight ([tbc] inventory_items, Hive save 000000126, party AI off):
-- the engine applies a potion (item flag 0x4000, target 1/5: Bandages) straight from CScreenInventory::DrinkPotion with
-- no UseItem action, so it used to be free. Now:
--   1. another party member's inventory (not its turn): refused (PSTF_InventoryUse: refused 1);
--   2. the inventory of the one whose turn it is: Bandages heal and use the turn's action (used 1);
--   3. a second one in the same turn is refused (action used): no heal;
--   4. inventory_items=0 (the toggle check): it is drunk again for free;
--   5. back on the world screen the same turn goes on.
--   tools\launch.ps1 -Save 000000126 -Lua tests\ingame\tbc_inventory.lua -Env @{PSTF_TEST_TICK='1'} -Until 'tbc_inventory: ok|TEST FAIL' -Close -Timeout 300
local thug = 0x180018
local f, step, at, who, hp0 = 0, 0, 0, nil, 0
local function fail(m)
	PSTF_InventoryUse(1)
	PSTF_SharedTurns(1)
	PSTF_AttackEndsTurn(1)
	PSTF_Note('TEST FAIL: tbc_inventory: ' .. m)
	pstfTestTick = nil
end
local function hp(i) local _, _, h = PSTF_SpritePos(i, 1) return h or -1 end
local function counts() local u, r = PSTF_InventoryUse():match('^(%d+) (%d+)') return tonumber(u), tonumber(r) end
local function slotOf(i) for s = 0, 7 do if PSTF_PartyId(s) == i then return s end end return -1 end
-- the inventory character's Bandages: equipment entry with that item, its useMode
-- the inventory's character: global `id` once a portrait was clicked there; before that `characters` holds only it
local function invId() if id then return id end for k in pairs(characters or {}) do return k end return nil end
local function bandage()
	local c = characters and characters[invId()]
	if not c or not c.equipment then return nil end
	for _, e in pairs(c.equipment) do
		-- Bandages by its icon (the table has no resref; the tooltip is the player's language)
		if e.item and e.item.icon == 'II020' and (e.item.count or 0) > 0 and e.useMode and e.useMode ~= -1 then return e end
	end
	return nil
end
local function drink()
	local e = bandage()
	if not e then return false end
	Infinity_OnUseButtonClick(e.id, e.useMode)
	return true
end
local function openInventory() e:GetActiveEngine():SelectEngine(e:GetEngineInventory()) end
local function closeInventory() e:GetActiveEngine():SelectEngine(worldScreen) end
function pstfTestTick()
	f = f + 1
	if f == 2 then
		PSTF_SharedTurns(0)  -- one at a time: a member of the same group may use his own items
		PSTF_AttackEndsTurn(0)  -- else the first Bandages end the turn, the thug being near
		for s = 0, 7 do
			local p = PSTF_PartyId(s)
			if p and p ~= -1 then PSTF_EvalAs(p, 'GiveItemCreate("BANDAGE",Myself,5,0,0)', 0) end
		end
		local tno = PSTF_PartyId(0)
		local x, y = PSTF_SpritePos(tno, 1)
		PSTF_EvalAs(thug, string.format('JumpToPoint([%d.%d])', math.floor(x + 30), math.floor(y)), 1)
		return
	end
	if f == 6 then PSTF_MakeEnemy(thug) return end
	if f < 8 then return end
	local _, _, th = PSTF_SpritePos(thug, 1)
	if th and th > 0 and th < 40 then PSTF_SetHp(thug, 90) end
	local cur = PSTF_TbcCurrent()
	if step == 0 then  -- a party member's turn
		if cur ~= -1 and slotOf(cur) >= 0 then
			who = cur
			PSTF_SetHp(who, 10)
			PSTF_Note(string.format('tbc_inventory: party member %X (slot %d) has the turn', who, slotOf(who)))
			step, at = 1, f
		elseif f > 1500 then
			return fail('no party turn')
		end
		return
	end
	if step == 1 and f - at == 3 then openInventory() step, at = 2, f return end
	-- another party member's inventory first: not its turn
	if step == 2 and f - at == 30 then
		local other = -1
		for s = 0, 7 do local p = PSTF_PartyId(s) if p and p ~= -1 and p ~= who then other = s break end end
		(pstfOrigPortraitL or Infinity_OnPortraitLClick)(other)  -- past the fight's portrait lock (hud.cpp)
		step, at = 21, f
		return
	end
	if step == 21 and f - at == 10 then
		if invId() == who then return fail('the inventory did not change to another party member') end
		if not drink() then return fail('no Bandages in the inventory of ' .. tostring(invId())) end
		step, at = 22, f
		return
	end
	if step == 22 and f - at == 10 then
		local u, r = counts()
		PSTF_Note(string.format('tbc_inventory: %X (not its turn): used %d refused %d', invId(), u, r))
		if u ~= 0 or r ~= 1 then return fail("another member's Bandages on this turn was not refused") end
		(pstfOrigPortraitL or Infinity_OnPortraitLClick)(slotOf(who))
		step, at = 23, f
		return
	end
	if step == 23 and f - at == 10 then
		if invId() ~= who then return fail(string.format('the inventory shows %s, not %X', tostring(invId()), who)) end
		hp0 = hp(who)
		if not drink() then return fail('no Bandages in the inventory of ' .. tostring(invId())) end
		step, at = 3, f
		return
	end
	if step == 3 and f - at == 10 then
		local u, r = counts()
		PSTF_Note(string.format('tbc_inventory: first Bandages: hp %d -> %d, used %d refused %d', hp0, hp(who), u, r))
		if u ~= 1 or r ~= 1 then return fail('the first Bandages did not take the action') end
		if hp(who) <= hp0 then return fail('the first Bandages did not heal') end
		hp0 = hp(who)
		drink()
		step, at = 4, f
		return
	end
	if step == 4 and f - at == 10 then
		local u, r = counts()
		PSTF_Note(string.format('tbc_inventory: second Bandages: hp %d -> %d, used %d refused %d', hp0, hp(who), u, r))
		if u ~= 1 or r ~= 2 then return fail('the second Bandages in the same turn was not refused') end
		if hp(who) ~= hp0 then return fail('the refused Bandages healed anyway') end
		step, at = 6, f
		return
	end
	if step == 6 and f - at == 10 then  -- the toggle check
		PSTF_InventoryUse(0)
		hp0 = hp(who)
		drink()
		step, at = 7, f
		return
	end
	if step == 7 and f - at == 10 then
		local u = counts()
		PSTF_InventoryUse(1)
		PSTF_Note(string.format('tbc_inventory: inventory_items=0: hp %d -> %d, used %d', hp0, hp(who), u))
		if hp(who) <= hp0 then return fail('with inventory_items=0 the Bandages were not drunk') end
		closeInventory()
		step, at = 8, f
		return
	end
	if step == 8 and f - at == 10 then
		if PSTF_TbcCurrent() ~= who then return fail('the turn moved on while the inventory was open') end
		PSTF_Note('tbc_inventory: ok')
		pstfTestTick = nil
	end
end
