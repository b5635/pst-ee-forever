-- SPDX-License-Identifier: GPL-2.0-or-later
-- Turn order cards (card_fx.h, [tbc] card_death / card_grey / card_statuses), Hive save, party AI on:
--   1. a card goes grey once its creature had its turn this round, and back to colour at its next turn; at each turn
--      change the new turn's card grows (c.big seen between 0 and 1) and 250 ms on it is full size, every other card small;
--   2. a rat put to sleep (op 39) is grey ("cannot act") and shows a status icon under its card; a blessed
--      Nameless One shows one too;
--   3. a rat that dies: its card is still in the row, falls (a fall menu draws it, fading) and is gone after 1.2 s,
--      while the fight goes on;
--   4. card_death 0 (the toggle check, set live through the options panel): the next rat's card vanishes at once.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\card_fx.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1';
--      PSTF_SHOT_DIR='<dir>'; PSTF_SHOT_EVERY_MS='100'} -Until 'card_fx: ok|TEST FAIL' -Close -Timeout 500
-- Shots: the whole screen with the HUD every 100 ms in PSTF_SHOT_DIR (the fall is ~13 of them).
local f, phase, rats, before, t0 = 0, 'spawn', {}, {}, 0
local victim, victim2, sleeper, deaths0, fellAt, goneAt, fallSeen, minAlpha = -1, -1, -1, 0, nil, nil, false, 1
local greyDone, colourBack = {}, false
local lastCur, changedAt, growPartial, growChecked = -1, 0, 0, 0
local function note(t) PSTF_Note('card_fx: ' .. t) end
local function fail(t)
	if PSTF_OptSet then PSTF_OptSet('tbc.card_death', 1) end
	PSTF_Note('TEST FAIL: card_fx: ' .. t)
	pstfTestTick = nil
end
local function ms() return Infinity_GetClockTicks() end
local function ids()
	local t = {}
	for i in string.gmatch(PSTF_ActorRefs(), '(%-?%d+),%-?%d+;') do t[tonumber(i)] = true end
	return t
end
-- PSTF_Cards list -> {[id] = {look = 'colour'|'grey <why>'|'dying', icons = n}}
local function cards()
	local deaths, greys, dying, falls, list = PSTF_Cards(1)
	local t = {}
	for id, look, n in string.gmatch(list, '(%x+):([^:]+):(%d+);') do t[tonumber(id, 16)] = {look = look, icons = tonumber(n)} end
	return t, deaths, dying
end
local function shown(id)  -- the card in pstfTbc.cards: nil, or the Lua table
	for _, c in ipairs(pstfTbc.cards or {}) do if c.id == id then return c end end
	return nil
end
local function hx(i) return string.format('%X', i) end
function pstfTestTick()
	f = f + 1
	if f == 2 then
		before = ids()
		if PSTF_Swarm then PSTF_Swarm(0) end  -- one rat at a time: plain turns
		local x, y = PSTF_SpritePos(PSTF_PartyId(0), 1)
		for i = 1, 4 do
			local a = i / 5 * 6.283
			PSTF_EvalAs(PSTF_PartyId(0), string.format('CreateCreature("RAT",[%d.%d],0)', math.floor(x + 150 * math.cos(a)), math.floor(y + 110 * math.sin(a))))
		end
		return
	end
	if f < 4 then return end
	if f > 9000 then return fail('timeout in phase ' .. phase) end
	if f < 300 and f % 5 == 0 then
		for id in pairs(ids()) do if not before[id] and not rats[id] then rats[id] = true end end
	end
	local cur = PSTF_TbcCurrent()
	if cur == -1 then
		if phase ~= 'spawn' then return fail('the fight ended in phase ' .. phase) end
		return
	end
	if phase == 'spawn' then
		phase, t0 = 'grey', f
		PSTF_EvalAs(PSTF_PartyId(0), 'ApplySpellRES("SPPR101",Myself)')  -- Bless: an icon under the Nameless One's card
		note('fight on with ' .. #pstfTbc.cards .. ' cards')
	end
	if f % 10 == 0 then
		for i = 0, 7 do local p = PSTF_PartyId(i) if p ~= -1 then PSTF_SetHp(p, 300, 300) end end
		for id in pairs(rats) do if id ~= victim and id ~= victim2 then PSTF_SetHp(id, 200, 200) end end
	end
	local c = cards()
	-- the active card's size (card_fx.h GrowStep): partway on some tick after a change, settled 250 ms on
	if cur ~= lastCur then lastCur, changedAt = cur, ms() end
	for _, k in ipairs(pstfTbc.cards or {}) do
		local b = k.big or -1
		if k.active and not k.dying and b > 0.05 and b < 0.95 then growPartial = growPartial + 1 end
		if not k.dying and ms() - changedAt > 250 and ms() - changedAt < 2000 then
			if k.active and b < 0.999 then return fail(string.format('active card %X not full size 250 ms on: %.2f', k.id, b)) end
			if not k.active and b > 0.001 then return fail(string.format('card %X still large after its turn: %.2f', k.id, b)) end
			growChecked = growChecked + 1
		end
	end
	if phase == 'grey' then
		-- 1. grey once its turn is done this round, colour again at its next turn
		for id, v in pairs(c) do
			if v.look == 'grey turn done' then greyDone[id] = true end
			if greyDone[id] and v.look == 'colour' and id == cur then colourBack = true end
		end
		if colourBack and f > t0 + 30 and growPartial > 0 then
			note(string.format('turn changes: the new card was seen partway grown %d times, sizes checked %d times', growPartial, growChecked))
			-- 2. a sleeping rat
			for id in pairs(rats) do if c[id] and sleeper == -1 then sleeper = id end end
			if sleeper == -1 then return fail('no rat card') end
			PSTF_StatusFxApply(sleeper, 39, 0, 0, 60)
			PSTF_EvalAs(PSTF_PartyId(0), 'ApplySpellRES("SPPR101",Myself)')  -- Bless now: the one at the start has run out
			phase, t0 = 'sleep', f
		elseif f > t0 + 3000 then
			return fail('no card went grey after its turn and back (grey ' .. tostring(next(greyDone)) .. ')')
		end
		return
	end
	if phase == 'sleep' then
		local v = c[sleeper]
		local tno = c[PSTF_PartyId(0)]
		if v and v.look == 'grey cannot act' and v.icons >= 1 and sleeper ~= cur and tno and tno.icons >= 1 then
			note('sleeping rat ' .. hx(sleeper) .. ': grey, ' .. v.icons .. ' icon(s); the Nameless One ' .. tno.icons .. ' icon(s)')
			for id in pairs(rats) do if id ~= sleeper and c[id] and victim == -1 then victim = id end end
			local _, d0 = cards()
			deaths0 = d0
			PSTF_EvalAs(victim, 'Kill(Myself)', 1)
			phase, t0 = 'death', ms()
		elseif f > t0 + 2400 then  -- the Nameless One casts it in his own turn, up to a round away
			return fail('sleeping rat card: ' .. (v and (v.look .. ' ' .. v.icons .. ' icons') or 'none') ..
				', the Nameless One (Bless) ' .. (tno and tno.icons or 0) .. ' icon(s)')
		end
		return
	end
	if phase == 'death' then
		-- 3. its card falls through a fall menu, fading, and is gone after 1.2 s; the row closes up
		local card = shown(victim)
		local now = ms() - t0
		if card and card.dying then
			if not fellAt then fellAt = now note(string.format('%X dies: its card is dying at +%d ms', victim, now)) end
			for k = 1, PSTF_FALLS do
				local fl = pstfFall(k)
				if fl and pstfTbc.cards[fl.i] and pstfTbc.cards[fl.i].id == victim then
					fallSeen = true
					minAlpha = math.min(minAlpha, fl.a)
					if not Infinity_IsMenuOnStack('PSTF_CFALL' .. k) then return fail('fall menu ' .. k .. ' not on the stack') end
				end
			end
		end
		if fellAt and not card and not goneAt then goneAt = now end
		if goneAt then
			local _, d1 = cards()
			if not fallSeen then return fail('no fall menu drew the dead card') end
			if minAlpha > 0.5 then return fail('the falling card never faded (alpha >= ' .. minAlpha .. ')') end
			if goneAt - fellAt < 1000 or goneAt - fellAt > 2000 then return fail('card gone after ' .. (goneAt - fellAt) .. ' ms, want ~1200') end
			if d1 ~= deaths0 + 1 then return fail('deaths ' .. d1 .. ', want ' .. deaths0 + 1) end
			note(string.format('the card fell (alpha down to %.2f) and was gone %d ms after it died', minAlpha, goneAt - fellAt))
			-- 4. toggle: no animation
			if PSTF_OptSet('tbc.card_death', 0) ~= 1 then return fail('tbc.card_death is not live') end
			for id in pairs(rats) do if id ~= sleeper and id ~= victim and c[id] and victim2 == -1 then victim2 = id end end
			if victim2 == -1 then return fail('no second rat to kill') end
			deaths0 = d1
			PSTF_EvalAs(victim2, 'Kill(Myself)', 1)
			phase, t0 = 'off', ms()
		elseif now > 20000 then
			return fail('dead rat card: ' .. (card and ('dying=' .. tostring(card.dying)) or 'never dying'))
		end
		return
	end
	if phase == 'off' then
		local card = shown(victim2)
		if card and card.dying then return fail('card_death 0 and the card still falls') end
		local _, d = cards()
		if d ~= deaths0 then return fail('card_death 0 and a death animation started') end
		-- (a held creature's scripted Kill waits for its turn: up to a round)
		if not card then
			PSTF_OptSet('tbc.card_death', 1)
			note(string.format('card_death 0: the second rat\'s card left at once (%d ms after the kill order)', ms() - t0))
			note('ok')
			pstfTestTick = nil
		elseif ms() - t0 > 40000 then
			return fail('the second rat never left the order')
		elseif f % 150 == 0 then
			PSTF_EvalAs(victim2, 'Kill(Myself)', 1)  -- a turn that ends at once may drop the queued Kill: order it again
		end
	end
end
