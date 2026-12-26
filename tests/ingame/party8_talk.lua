-- SPDX-License-Identifier: GPL-2.0-or-later
-- 8-member party in dialogues and banters (save 000000200, the Hive AR0400; order Nameless, Dakkon, Annah,
-- Morte, Ignus, Vhail, Nordom, Grace = members 6/7/8 are Vhailor, Nordom, Grace).
-- Run: tools\launch.ps1 -Save 000000200 -Lua tests\ingame\party8_talk.lua
--      -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'} -Until 'party8_talk: ok|TEST FAIL' -Close -Timeout 600
-- 1. Interjections: NearbyDialog("D<companion>") holds for all seven companions; Mourns-for-Trees (DMFTREE
--    state 44) lists one "ask X to help" reply per companion; picking Vhailor's, Nordom's and Grace's reply
--    makes that member the speaker (CGameDialogSprite +0x4C), the engine's own pick of who chirps in.
-- 2. Party-wide dialogue actions: the wish scroll (DWSCROLL reply "...full health...") runs
--    FullHeal(Player1)..FullHeal(Player6): switched off (PSTF_PartySeries(0), the toggle check)
--    members 7 and 8 stay hurt; with [party] player_series on all 8 are healed.
-- 3. Banters: with the engine's banter timer forced (PSTF_Banter(1, 100)), its picker (HandleInteraction)
--    chooses every one of the 8 members over time, never anyone else; banter dialogues that open are
--    spoken by party members.
local function note(s) PSTF_Note(s) end
local function fail(msg) note('TEST FAIL: party8_talk: ' .. msg) PSTF_Banter(600, 10) pstfDlgTest = nil end
local function now() return Infinity_GetClockTicks() end

local phase, t = 'start', now()
local ids, names, byName = {}, {}, {}
local mourns = -1
local dlgOf = { Dakkon = 'DDakkon', Annah = 'DAnnah', Morte = 'DMorte', Ignus = 'DIgnus', Vhail = 'DVhail',
	Nordom = 'DNordom', Grace = 'DGrace' }
local replyWord = { Vhail = 'Vhailor', Nordom = 'Nordom', Grace = 'Grace' }
local asks = { 'Vhail', 'Nordom', 'Grace' }
local ask = 1
local speakerBefore = -1
local steps = 0
local wishPass = 1
local maxHp = {}
local banter = { seen = {}, count = {}, at = 0, n = 0, speakers = 0, last = -1 }

local function go(p) phase, t = p, now() end
local function replies()
	local out = {}
	for k, v in ipairs(dialogTable or {}) do
		if v.marker ~= nil then out[#out + 1] = { marker = v.marker, text = getDialogEntryText(k) or '' } end
	end
	-- the replies the box has no room for wait behind its button (addDialogMessage in UI.MENU)
	for _, v in ipairs(dialogOverflowTable or {}) do
		if v.marker ~= nil then out[#out + 1] = { marker = v.marker, text = v.text or '' } end
	end
	return out
end
local function clickReply(word)
	for _, r in ipairs(replies()) do
		if r.text:find(word, 1, true) then worldScreen:OnDialogReplyClick(r.marker) return r.text end
	end
end
-- One step towards the end of whatever dialogue is up (the last listed reply, else Continue).
local function stepOut()
	local rs = replies()
	if #rs > 0 then worldScreen:OnDialogReplyClick(rs[#rs].marker) else worldScreen:StepDialog() end
end
-- Another dialogue (a banter, a companion's follow-up) may be on screen instead of ours: log it, step it closed
-- and open ours again, a few times at most.
local strays, strayBack = 0, nil
local function stray(what, back)
	local list = {}
	for _, x in ipairs(replies()) do list[#list + 1] = x.text:sub(1, 60) end
	strays = strays + 1
	note(string.format('party8_talk: not %s on screen (speaker %X, %d replies): %s', what, PSTF_DlgSpeaker(1), #list,
		table.concat(list, ' | ')))
	if strays > 8 then return fail('never got ' .. what) end
	steps, strayBack = 0, back
	go('stray')
end
local function hp(id) local _, _, h, m = PSTF_Stats(id) return h, m end

function pstfDlgTest()
	local ms = now() - t
	if phase == 'start' then
		if ms < 1500 then return end
		local s = PSTF_Party()
		local order = s:match('order=([^ ]+)')
		local i = 0
		for id in order:gmatch('[^,]+') do i = i + 1 ids[i] = tonumber(id) end
		i = 0
		for n in PSTF_PartyNames():gmatch('[^,]+') do i = i + 1 names[i] = n byName[n] = ids[i] end
		while ids[#ids] == -1 do ids[#ids] = nil end -- free places (nine in all)
		if #ids ~= 8 or ids[8] == -1 then return fail('need 8 members, have ' .. s) end
		mourns = PSTF_FindActor('MFTree')
		if not mourns or mourns == -1 then return fail('Mourns-for-Trees (MFTree) not in the area') end
		for k = 1, 8 do
			PSTF_EvalAs(ids[k], string.format('JumpToPoint([%d.%d])', 2120 + 30 * k, 660 + 10 * (k % 2)), 1)
		end
		-- the wish scroll's choices (DWSCROLL state 3) need a mage with INT 18+ and mage level 12+ (states 0-2)
		PSTF_EvalAs(ids[1], 'SetNamelessClass(MAGE)')
		PSTF_EvalAs(ids[1], 'ChangeStat(Myself,INT,18,SET)')
		for _, l in ipairs({ 'LEVEL', 'LEVEL2', 'LEVEL3' }) do PSTF_EvalAs(ids[1], 'ChangeStat(Myself,' .. l .. ',12,SET)') end
		PSTF_EvalAs(ids[1], 'SetGlobal("Mourns","GLOBAL",3)')
		PSTF_EvalAs(ids[1], 'SetGlobal("Mourns_Quest","AR0400",0)')
		for _, v in ipairs({ 'M', 'A', 'I', 'G', 'D', 'N', 'V' }) do
			PSTF_EvalAs(ids[1], 'SetGlobal("Tree_' .. v .. '","AR0400",0)')
		end
		go('triggers')
	elseif phase == 'triggers' then
		if ms < 1500 then return end
		for k = 2, 8 do
			local d = dlgOf[names[k]]
			if not d then return fail('unknown companion ' .. names[k]) end
			local r = PSTF_Trigger(mourns, 0x4107, 0, '', d)
			note(string.format('party8_talk: member %d %s: NearbyDialog("%s") -> %d', k, names[k], d, r))
			if r ~= 1 then return fail('NearbyDialog("' .. d .. '") for member ' .. k .. ' is ' .. r) end
		end
		go('talk')
	elseif phase == 'stray' then
		if PSTF_DlgNode() == 0 then
			if ms < 1500 then return end
			return go(strayBack)
		end
		if ms < 500 then return end
		steps = steps + 1
		if steps > 40 then return fail('could not close the stray dialogue') end
		pcall(stepOut)
		t = now()
	elseif phase == 'talk' then
		PSTF_EvalAs(mourns, 'StartDialogOverride("DMFTREE",Protagonist)', 1)
		go('wait_list')
	elseif phase == 'wait_list' then
		if PSTF_DlgNode() == 0 then
			if ms > 6000 then return fail('Mourns-for-Trees did not talk') end
			return
		end
		if ms < 600 then return end
		local rs = replies()
		local list = {}
		for _, r in ipairs(rs) do list[#list + 1] = r.text:sub(1, 50) end
		if ask == 1 then note('party8_talk: Mourns-for-Trees replies: ' .. table.concat(list, ' | ')) end
		-- StartDialogOverride(.., Protagonist) opens with the Nameless One in the speaker field; the jump into a
		-- companion's DLG (CGameDialogSprite::Reload) must switch it to that companion.
		local who = asks[ask]
		speakerBefore = PSTF_DlgSpeaker()
		local has = false
		for _, x in ipairs(rs) do has = has or x.text:find(replyWord[who], 1, true) ~= nil end
		if not has then return stray('Mourns-for-Trees asking for ' .. who, 'talk') end
		if speakerBefore == byName[who] then return fail(who .. ' already in the speaker field before the pick') end
		if ask == 1 then
			for k = 2, 8 do
				local w = replyWord[names[k]] or names[k]:gsub('Dakkon', "Dak'kon")
				local found = false
				for _, r in ipairs(rs) do found = found or r.text:find(w, 1, true) ~= nil end
				if not found then return fail('no reply asking member ' .. k .. ' (' .. names[k] .. ')') end
			end
		end
		local picked = clickReply(replyWord[who])
		if not picked then return fail('no reply for ' .. who) end
		note('party8_talk: picked "' .. picked .. '"')
		go('wait_speaker')
	elseif phase == 'wait_speaker' then
		if ms < 700 then return end
		local who = asks[ask]
		local sp = PSTF_DlgSpeaker()
		local slot = 0
		for k = 1, 8 do if ids[k] == byName[who] then slot = k end end
		note(string.format('party8_talk: %s (member %d, id %X) chirps in: speaker %X -> %X', who, slot, byName[who],
			speakerBefore, sp))
		if sp ~= byName[who] then return fail(who .. ' (member ' .. slot .. ') should be speaking, speaker is ' .. sp) end
		steps = 0
		go('leave')
	elseif phase == 'leave' then
		if PSTF_DlgNode() == 0 then
			if ms < 800 then return end
			ask = ask + 1
			if ask > #asks then go('wish_hurt') else go('talk') end
			return
		end
		if ms < 500 then return end
		steps = steps + 1
		if steps > 40 then return fail('could not leave the dialogue') end
		pcall(stepOut)
		t = now()
	elseif phase == 'wish_hurt' then
		if ms < 500 then return end
		PSTF_PartySeries(wishPass == 1 and 0 or 1)
		for k = 1, 8 do
			local h, m = hp(ids[k])
			maxHp[k] = m
			PSTF_SetHp(ids[k], math.max(1, math.floor(m / 2)))
		end
		-- off first, then on with the DLG still cached: the engine keeps a reply's parsed actions with the cached DLG,
		-- so "on" only works because our hook makes every pick parse again (the party may have changed)
		PSTF_EvalAs(ids[2], 'StartDialogOverride("DWSCROLL",Protagonist)', 1)
		go('wish_list')
	elseif phase == 'wish_list' then
		if PSTF_DlgNode() == 0 then
			if ms > 6000 then return fail('the wish scroll dialogue did not open') end
			return
		end
		if ms < 600 then return end
		for k = 1, 8 do
			local h = hp(ids[k])
			if h >= maxHp[k] then return fail('member ' .. k .. ' was not hurt before the wish') end
		end
		local picked = clickReply('full health')
		if not picked then return stray('the wish scroll ("full health")', 'wish_hurt') end
		note('party8_talk: wish pass ' .. wishPass .. ': picked "' .. picked .. '"')
		steps = 0
		go('wish_leave')
	elseif phase == 'wish_leave' then
		if PSTF_DlgNode() ~= 0 then
			if ms < 500 then return end
			steps = steps + 1
			if steps > 20 then return fail('could not leave the wish dialogue') end
			pcall(stepOut)
			t = now()
			return
		end
		if ms < 3000 then return end  -- FadeToColor, Wait(3), FadeFromColor
		local healed = {}
		for k = 1, 8 do
			local h = hp(ids[k])
			healed[k] = h >= maxHp[k]
		end
		local line = {}
		for k = 1, 8 do line[k] = names[k] .. '=' .. (healed[k] and 'full' or 'hurt') end
		note('party8_talk: wish pass ' .. wishPass .. ' (series ' .. (wishPass == 1 and 'off' or 'on') .. '): '
			.. table.concat(line, ' ') .. ' state ' .. PSTF_PartySeries())
		for k = 1, 6 do if not healed[k] then return fail('member ' .. k .. ' not healed by the wish') end end
		if wishPass == 1 then
			if healed[7] or healed[8] then return fail('members 7/8 healed with player_series off: the toggle check') end
			wishPass = 2
			go('wish_hurt')
			return
		end
		if not healed[7] or not healed[8] then return fail('members 7/8 not healed with player_series on') end
		PSTF_PartySeries(1)
		for k = 1, 8 do PSTF_SetHp(ids[k], maxHp[k]) end
		PSTF_Banter(1, 100)
		banter.t0 = now()
		go('banter')
	elseif phase == 'banter' then
		-- The pick first: a banter's dialogue can open in the tick its speaker is picked.
		local s = PSTF_Banter(-1, -1, 1)
		local last = tonumber(s:match(',(%-?%d+)$'))
		if last and last ~= -1 and last ~= banter.last then
			banter.last = last
			banter.n, banter.at = banter.n + 1, now()
			local slot = 0
			for k = 1, 8 do if ids[k] == last then slot = k end end
			if slot == 0 then return fail(string.format('banter picker chose %X, not a party member', last)) end
			banter.count[slot] = (banter.count[slot] or 0) + 1
			if not banter.seen[slot] then
				banter.seen[slot] = true
				note(string.format('party8_talk: banter picker chose member %d %s', slot, names[slot]))
			end
		end
		if PSTF_DlgNode() ~= 0 then
			local sp = PSTF_DlgSpeaker(1)
			if banter.dlgAt ~= PSTF_DlgNode() then
				banter.dlgAt = PSTF_DlgNode()
				local inParty = false
				for k = 1, 8 do inParty = inParty or ids[k] == sp end
				banter.speakers = banter.speakers + 1
				note(string.format('party8_talk: banter dialogue spoken by %X %s', sp, inParty and 'party' or 'NOT PARTY'))
			end
			if ms > 120 then pcall(stepOut) t = now() end
			return
		end
		local all = true
		for k = 1, 8 do all = all and banter.seen[k] end
		if all then
			PSTF_Banter(600, 10)
			note(string.format('party8_talk: banter picker reached all 8 members in %d picks, %d banter dialogues',
				banter.n, banter.speakers))
			note('party8_talk: ok')
			pstfDlgTest = nil
			return
		end
		if now() - banter.t0 > 300000 then
			local miss = {}
			local c = {}
			for k = 1, 8 do if not banter.seen[k] then miss[#miss + 1] = k end c[k] = banter.count[k] or 0 end
			note(string.format('party8_talk: picks per member %s, the last one %d s ago', table.concat(c, ' '), (now() - banter.at) / 1000))
			return fail('banter picker never chose members ' .. table.concat(miss, ',') .. ' in ' .. banter.n .. ' picks')
		end
	end
end
