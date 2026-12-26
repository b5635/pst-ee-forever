-- SPDX-License-Identifier: GPL-2.0-or-later
-- The hotbar's keys (Hive save 000000126, party AI off). Every row used to name its keys from F1 again and no F-key did
-- anything in the BG3 layout; the engine's own item popup was overwritten with the abilities row by our bar's refresh.
--   1. no key is named twice on a page, and button k says F<k> (Ctrl+F<k-12> from the 13th on), out of a fight;
--      the button's corner shows the same key, short (F<k>, C-F<k-12>; [tbc] bar_keys), and none with the switch off;
--      picture logs\bar_keys.bmp with -Env PSTF_CMD_DIR = any empty folder;
--   2. out of a fight Ctrl+F7.. (quick items, real key events; Ctrl itself is faked, an injected one is not seen) heals;
--   3. the engine's popup (its Items hotkey) still shows the items 90 ticks later, and F1 in it uses the first one;
--   4. in a fight, on a party member's turn, the key of a healing charm uses it and takes the turn's action.
--   tools\itest.ps1 -Save 000000126 -Lua tests\ingame\bar_items.lua -Env @{PSTF_TEST_TICK='1'} -Until 'bar_items: ok|TEST FAIL|test tick error'
-- With [tbc] bg3_layout=0 (with_ini.ps1) the hotbar exists in fights only: steps 1 and 2 are left out, step 3 runs in the
-- fight. Prefix `pstfSkipLabels = true` = go past step 1 with a build from before the fix.
local thug = 0x180018
local n, step, at, who, classic = 0, 0, 0, nil, not pstfBg3
local mods = {0, 0, 0}
local function say(m) PSTF_Note('bar_items: ' .. m) end
local function fail(m) PSTF_Note('TEST FAIL: bar_items: ' .. m) pstfTestTick = nil end
local function go(s) step, at = s, n end
local function hp(i) return select(3, PSTF_SpritePos(i, 1)) or -1 end
local function heal(what)  -- the page button of a healing item, by its icon (Clot Charm, Heart / Blood Charm, Bandages)
	for i, e in ipairs(pstfBar) do
		if e.row == 3 and e.on and e.icon == what then
			if pstfBg3 then pstfBarPage = math.floor((i - 1) / pstfBarPerPage()) + 1 end
			return pstfBg3 and i - (pstfBarPage - 1) * pstfBarPerPage() or i
		end
	end
end
local function press(k)
	mods[2] = k > 12 and 1 or 0
	PSTF_Input('key F' .. (k > 12 and k - 12 or k))
end
local function target(i) local x, y = PSTF_ObjectPoint(i) PSTF_Input('world ' .. x .. ' ' .. y .. '; wait 250; click 1') end
local function labels()
	if pstfSkipLabels then return true end
	local seen, c = {}, 0
	for k = 1, pstfBarPerPage() do
		local t = pstfBarTip(k)
		if t then
			c = c + 1
			local key = t:match('^(.-) : ')
			local want = k > 12 and pstfTx('key.ctrl', 'F' .. (k - 12)) or 'F' .. k
			if k <= 24 and key ~= want then return fail('button ' .. k .. ' says "' .. t .. '", want ' .. want) end
			if key and seen[key] then return fail(key .. ' is named twice: ' .. seen[key] .. ' and ' .. t) end
			if key then seen[key] = t end
			local tag = k > 12 and pstfTx('key.ctrl_short', 'F' .. (k - 12)) or 'F' .. k
			if not pstfBarKeyTagOn(k) or pstfBarKeyTag(k) ~= tag then return fail('button ' .. k .. ' shows ' .. tostring(pstfBarKeyTagOn(k)) .. ' "' .. pstfBarKeyTag(k) .. '" in its corner, want ' .. tag) end
		end
	end
	PSTF_OptSet('tbc.bar_keys', 0)
	local off = pstfBarKeyTagOn(1)
	PSTF_OptSet('tbc.bar_keys', 1)
	if off or not pstfBarKeyTagOn(1) then return fail('the bar_keys switch does nothing') end
	if PSTF_Shot then PSTF_Shot('pst_forever/logs/bar_keys.bmp', 1) end
	say('labels ok, ' .. c .. ' buttons: ' .. tostring(pstfBarTip(1)) .. ' | ' .. tostring(pstfBarTip(math.min(c, 19))))
	return true
end
pstfBarMods = function() return mods[1], mods[2], mods[3] end
function pstfTestTick()
	n = n + 1
	local tno, t = PSTF_PartyId(0), n - at
	if who then local _, _, h = PSTF_SpritePos(thug, 1) if h and h < 40 then PSTF_SetHp(thug, 90) end end
	if step == 0 then
		if n == 5 then PSTF_SetHp(tno, 50, 400) end
		if n == 60 then game:SelectAll() end
		if n == 110 then
			if classic then return go(6) end
			if labels() then go(1) end
		end
	elseif step == 1 then
		if t == 5 then PSTF_SetHp(tno, 50, 400) press(heal('II352') or 99) end
		if t == 20 then
			mods[2] = 0
			if game:GetState() == 0 then return fail('the key of the Clot Charm does nothing') end
			target(tno)
		end
		if t == 110 then
			say('Clot Charm by key: hp 50 -> ' .. hp(tno))
			if hp(tno) <= 50 then return fail('the Clot Charm healed nothing') end
			go(3)
		end
	elseif step == 3 or step == 9 then
		if t == 1 then showContextMenu(const.ACTIONBAR_STATE_ITEMS) mods.was = PSTF_BarSlots() end
		if t == 90 then
			if not Infinity_IsMenuOnStack('WORLD_CONTEXT_BAR') then return fail('the popup closed by itself') end
			if PSTF_BarSlots() ~= mods.was then return fail('the item popup shows ' .. PSTF_BarSlots() .. ' instead of ' .. mods.was) end
			if classic then PSTF_Input('move ' .. math.floor(Infinity_GetScreenSize() / 2) .. ' 300') end
			PSTF_SetHp(tno, 50, 400)
			PSTF_Input('key F1')
		end
		if t == 105 then
			local s = game:GetState()
			say('popup: F1 -> state ' .. s .. ', slots ' .. mods.was)
			if s == 0 then return fail('F1 in the item popup does nothing') end
			if step == 9 then target(who) return end
			game:SetState(0) game:SetIconIndex(0)
			Infinity_PopMenu('WORLD_CONTEXT_BAR')
			go(6)
		end
		if t == 260 then
			say('popup item in the fight: hp ' .. hp(who))
			if hp(who) <= 50 then return fail('the popup item did nothing in the fight') end
			say('ok') pstfTestTick = nil
		end
	elseif step == 6 then
		if t == 2 then
			local x, y = PSTF_SpritePos(tno, 1)
			PSTF_EvalAs(thug, string.format('JumpToPoint([%d.%d])', math.floor(x + 60), math.floor(y)), 1)
		elseif t == 6 then PSTF_MakeEnemy(thug)
		elseif t > 10 then
			local cur = PSTF_TbcCurrent()
			local ready = pstfTbc.on and pstfTbc.party and not pstfTbc.busy
			if cur == tno and ready and not pstfTbc.used and #pstfBar > 0 then who = cur go(7)
			elseif ready and t % 20 == 0 then PSTF_PlayerEndTurn() end  -- someone else, or the item of step 2 took this turn's action
			if t > 3000 then return fail('the Nameless One got no turn') end
		end
	elseif step == 7 then
		if t == 50 then
			say('used ' .. tostring(pstfTbc.used) .. ' busy ' .. tostring(pstfTbc.busy) .. ' usable5 ' .. tostring(pstfBarUsable(5)) .. ' usable17 ' .. tostring(pstfBarUsable(17)))
			if not labels() then return end
			PSTF_SetHp(who, 50, 400)
			if classic then return go(9) end
			press(heal('II352') or heal('II038') or 99)
		elseif t == 65 then
			mods[2] = 0
			if game:GetState() == 0 then return fail('in the fight the key of the charm does nothing') end
			target(who)
		elseif t == 200 then
			say('charm by key in the fight: hp 50 -> ' .. hp(who) .. ', action used ' .. tostring(pstfTbc.used))
			if hp(who) <= 50 then return fail('the charm healed nothing in the fight') end
			say('ok') pstfTestTick = nil
		end
	end
end
