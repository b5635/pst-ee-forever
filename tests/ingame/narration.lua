-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test of the read-aloud panel ([voice] narration, src/modules/voice/narration*).
-- Needs VT39735.WAV, VT39736.WAV, VT56754.WAV (journal entries), VT3526.WAV, VT3531.WAV (Morte's bestiary texts).
--
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\narration.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_AUTOPARTY='1';
--      PSTF_SHOT_DIR='<dir>'; PSTF_SHOT_EVERY_MS='1000'} -Until 'narration: ok|TEST FAIL' -Close -Timeout 300
-- (turn-based fights on, the party AI fights: step 9 starts one; nothing in the Hive is hostile before it)
-- 1. a script's AddJournalEntry is queued, nothing for 3 s, then the panel reads it (sound on the engine's source);
--    Morte's bestiary text changing (his variable) queues a second entry: "+1". A quest variable (onSetGlobal) is not read.
-- 2. Pause stops the voice and keeps the place; Play goes on from that offset (OpenAL offset, not from the start).
-- 3. an examine line: the panel makes way, then goes on where it was.
-- 4. the inventory screen holds it; back in the world it goes on.
-- 5. a dialogue holds it and hides the panel; after the dialogue it goes on.
-- 6. dragging moves the panel and the place is written to Baldur.lua (put back after).
-- 7. Skip -> Morte's entry, with his picture; Next lines moves its text window; Close -> nothing left.
-- 8. a line read to its end is over: it plays without a stop to the end (no stop / start again in its last moment).
-- 9. a new entry plays, a thug turns hostile: the (turn-based) fight holds it and hides the panel;
--    the thug dies, the fight and the battle music end, the panel is back with the same entry and the voice goes on
--    where it was.
-- 10. the party travels to AR0402 by a click on the Hive's travel region (as a player: PSTF_ClickObject runs the region's
--    own click): the voice reads on while they walk, holds while the area changes, goes on in AR0402 where it stopped.
-- Toggle check: with_ini.ps1 -Set 'voice.narration=0' fails at 1.
local function note(s) PSTF_Note(s) end
local function fail(msg) note('TEST FAIL: ' .. msg) pstfDlgTest = nil return false end
local function now() return Infinity_GetClockTicks() end
local function st()
	local s = PSTF_Narration(1)
	local r = {}
	for k, v in s:gmatch('(%w+)=(%-?%w+)') do r[k] = tonumber(v) or v end
	return r, s
end
local function tno() return PSTF_PartyId(0) end
local morte
local mark = {}
local step, t, waited = 1, now(), 0

-- each step: {delay ms, fn}; fn returns true (next), false (failed), or 'wait' (ask again next frame, 15 s at most)
local steps = {
	{1500, function()
		if not pstfNqTick then return fail('the narration Lua is not there (no VT*.WAV, or voice.narration=0)') end
		morte = PSTF_FindActor('Morte')
		if not morte or morte < 0 then return fail('Morte is not in the party') end
		PSTF_EvalAs(tno(), 'SetGlobal("ULTHERA_QUEST","GLOBAL",3)')  -- a quest variable: the Quests tab, not read
		return true
	end},
	{600, function()
		PSTF_EvalAs(tno(), 'AddJournalEntry(39735,QUEST)')
		mark.added = now()
		return true
	end},
	{1200, function()
		local r = st()
		note('narration: after AddJournalEntry: ' .. select(2, st()))
		if r.cur ~= -1 then return fail('an entry plays before its 3 s') end
		PSTF_EvalAs(tno(), 'SetGlobal("Morte","GLOBAL",' .. (Infinity_GetScriptVarInt('Morte') == 1 and 0 or 1) .. ')')
		return true
	end},
	{0, function()
		local r = st()
		if r.cur ~= 39735 then
			if now() - mark.added > 8000 then return fail('the journal entry did not start: ' .. select(2, st())) end
			return 'wait'
		end
		local ms = now() - mark.added
		note(('narration: journal entry started %d ms after it was added: %s'):format(ms, select(2, st())))
		if ms < 2800 then return fail('started too early (' .. ms .. ' ms)') end
		if r.kind ~= 0 or r.wait ~= 1 then return fail('expected the journal first and Morte waiting (+1)') end
		return true
	end},
	{1500, function()
		local r = st()
		if r.audible ~= 1 or r.play ~= 1 then return fail('not audible: ' .. select(2, st())) end
		if not Infinity_IsMenuOnStack('PSTF_NARR') then return fail('the panel is not up') end
		if pstfNqKind() ~= 'Journal' or pstfNqTitle() == '' or pstfNqText() == '' then return fail('panel texts empty') end
		note(('narration: panel "%s" / "%s" / %d lines, first: %s'):format(pstfNqKind(), pstfNqTitle(), #pstfNqLines(), pstfNqLines()[1] or ''))
		PSTF_NarrControl('pause', 'test')
		return true
	end},
	{1500, function()
		local r = st()
		mark.paused = r.pos
		note('narration: paused: ' .. select(2, st()))
		if r.play ~= 0 or r.audible ~= 0 or r.paused ~= 1 then return fail('Pause did not stop it') end
		if pstfNqKind() ~= 'Journal - paused' then return fail('kind line: ' .. pstfNqKind()) end
		PSTF_NarrControl('pause', 'test')
		return true
	end},
	{250, function()
		local r = st()
		note('narration: goes on: ' .. select(2, st()))
		if r.play ~= 1 or r.audible ~= 1 then return fail('Play did not go on') end
		if math.abs(r.offset - mark.paused) > 450 then return fail('it went on at ' .. r.offset .. ' ms, paused at ' .. mark.paused) end
		PSTF_Examine(828)
		return true
	end},
	{300, function()
		local r = st()
		note('narration: examine line: ' .. select(2, st()) .. ', NARRATIO voices ' .. PSTF_VoiceCount(0))
		if r.play ~= 0 then return fail('the examine line did not hold it') end
		mark.examine = r.pos
		return true
	end},
	{0, function()
		local r = st()
		if r.play ~= 1 then
			if waited > 14000 then return fail('it did not go on after the examine line') end
			return 'wait'
		end
		note('narration: after the examine line: ' .. select(2, st()))
		if math.abs(r.offset - mark.examine) > 450 then return fail('went on at ' .. r.offset .. ', held at ' .. mark.examine) end
		e:GetActiveEngine():OnLeftPanelButtonClick(3)
		return true
	end},
	{800, function()
		local r = st()
		note('narration: inventory: ' .. select(2, st()))
		if r.play ~= 0 or bit32.band(r.holds, 16) == 0 then return fail('the inventory did not hold it') end
		if Infinity_IsMenuOnStack('PSTF_NARR') then return fail('the panel shows over the inventory') end
		e:GetActiveEngine():OnLeftPanelButtonClick(3)
		return true
	end},
	{0, function()
		if st().play ~= 1 then
			if waited > 6000 then return fail('it did not go on after the inventory: ' .. select(2, st())) end
			return 'wait'
		end
		note('narration: back in the world: ' .. select(2, st()))
		PSTF_EvalAs(morte, 'StartDialogOverride("DMORTE",Protagonist)', 1)
		return true
	end},
	{0, function()
		if PSTF_DlgNode() == 0 then
			if waited > 6000 then return fail('the dialogue did not open') end
			return 'wait'
		end
		return true
	end},
	{600, function()
		local r = st()
		note('narration: dialogue: ' .. select(2, st()))
		if r.play ~= 0 or bit32.band(r.holds, 2) == 0 then return fail('the dialogue did not hold it') end
		if Infinity_IsMenuOnStack('PSTF_NARR') then return fail('the panel shows in the dialogue') end
		return true
	end},
	{0, function()
		if PSTF_DlgNode() ~= 0 then
			if waited > 30000 then return fail('could not leave the dialogue') end
			if (mark.click or 0) + 400 < now() then
				mark.click = now()
				local last
				for _, v in ipairs(dialogTable or {}) do if v.marker ~= nil then last = v.marker end end
				if last and (mark.n or 0) % 2 == 0 then pstfDlgReplyClick(last) else worldScreen:StepDialog() end
				mark.n = (mark.n or 0) + 1
			end
			return 'wait'
		end
		return true
	end},
	{0, function()
		if st().play ~= 1 then
			if waited > 6000 then return fail('it did not go on after the dialogue: ' .. select(2, st())) end
			return 'wait'
		end
		note('narration: after the dialogue: ' .. select(2, st()))
		return true
	end},
	{200, function()
		mark.x, mark.y = pstfNqPos()
		mark.ix = tonumber(Infinity_GetINIValue('PST Forever', 'Narration X', -1))
		mark.iy = tonumber(Infinity_GetINIValue('PST Forever', 'Narration Y', -1))
		pstfNqDrag(-120, 90)
		return true
	end},
	{700, function()
		local x, y = pstfNqPos()
		local ix = tonumber(Infinity_GetINIValue('PST Forever', 'Narration X', -1))
		local iy = tonumber(Infinity_GetINIValue('PST Forever', 'Narration Y', -1))
		note(('narration: dragged %d,%d -> %d,%d, Baldur.lua %d,%d'):format(mark.x, mark.y, x, y, ix, iy))
		if math.floor(x) ~= ix or math.floor(y) ~= iy then return fail('the place was not kept') end
		if math.abs((x - mark.x) - (-120)) > 1 and x > 0 then return fail('the drag did not move it') end
		-- the player's place back (the test must not move the panel of the game on this machine)
		if mark.ix < 0 then
			Infinity_RemoveINIEntry('PST Forever', 'Narration X')
			Infinity_RemoveINIEntry('PST Forever', 'Narration Y')
		else
			Infinity_SetINIValue('PST Forever', 'Narration X', mark.ix)
			Infinity_SetINIValue('PST Forever', 'Narration Y', mark.iy)
		end
		pstfNq.x, pstfNq.y = nil, nil
		PSTF_NarrControl('skip', 'test')
		return true
	end},
	{0, function()
		local r = st()
		if r.kind ~= 1 or pstfNqS.text ~= r.cur then  -- the panel's Lua reads the state at the start of the next frame
			if waited > 4000 then return fail('Skip did not go to the bestiary entry: ' .. select(2, st())) end
			return 'wait'
		end
		note(('narration: bestiary: %s, picture %s, title %s'):format(select(2, st()), tostring(pstfNqS.image), pstfNqTitle()))
		if (pstfNqS.image or '') == '' then return fail('no bestiary picture') end
		if r.cur ~= 3526 and r.cur ~= 3531 then return fail('not Morte\'s text') end
		return true
	end},
	{200, function()
		mark.first = pstfNqFirst()
		if not pstfNqCanMore() then return fail("Morte's text should be longer than the panel (" .. #pstfNqLines() .. " lines)") end
		pstfNqMore()
		return true
	end},
	{1300, function()
		note(('narration: Next lines: first line %d -> %d of %d'):format(mark.first, pstfNqFirst(), #pstfNqLines()))
		if pstfNqFirst() <= mark.first then return fail('Next lines did not move the text') end
		if st().audible ~= 1 then return fail('the bestiary entry is not audible') end
		PSTF_NarrControl('close', 'test')
		return true
	end},
	{500, function()
		local r = st()
		note('narration: closed: ' .. select(2, st()))
		if r.cur ~= -1 or r.wait ~= 0 or r.audible ~= 0 then return fail('Close left something') end
		if Infinity_IsMenuOnStack('PSTF_NARR') then return fail('the panel is still up') end
		PSTF_EvalAs(tno(), 'AddJournalEntry(39736,QUEST_DONE)')
		return true
	end},
	{0, function()
		local r = st()
		if r.cur == 39736 then
			mark.seen = true
			if r.play ~= 1 then return fail('it stopped while it was read to the end: ' .. select(2, st())) end
		elseif mark.seen and r.cur == -1 then
			note('narration: read to the end: ' .. select(2, st()))
			if r.cuts ~= 0 then return fail('the end counted as a cut') end
			PSTF_EvalAs(tno(), 'AddJournalEntry(56754,QUEST)')
			return true
		end
		if waited > 25000 then return fail('the second journal entry did not play out: ' .. select(2, st())) end
		return 'wait'
	end},
	{0, function()
		if st().cur ~= 56754 then
			if waited > 9000 then return fail('the third journal entry did not start: ' .. select(2, st())) end
			return 'wait'
		end
		mark.foe = PSTF_MakeEnemyNearest()
		note('narration: a thug turns hostile: ' .. tostring(mark.foe))
		return true
	end},
	{0, function()
		local r = st()
		if bit32.band(r.holds, 4) == 0 then
			if waited > 15000 then return fail('the fight did not hold it: ' .. select(2, st())) end
			return 'wait'
		end
		if bit32.band(pstfNqS.holds or 0, 4) == 0 then return 'wait' end  -- the panel's Lua sees it a frame later
		note('narration: fight: ' .. select(2, st()))
		if r.play ~= 0 then return fail('it still reads in the fight') end
		if Infinity_IsMenuOnStack('PSTF_NARR') then return fail('the panel shows in the fight') end
		mark.fightPos, mark.fightText = r.pos, r.cur
		PSTF_SetHp(mark.foe, 1)  -- the party AI ends the fight with a hit (a held foe's queued Kill waits for its turn)
		return true
	end},
	{0, function()
		local r = st()
		if r.play ~= 1 then
			if waited > 90000 then return fail('it did not go on after the fight: ' .. select(2, st())) end
			return 'wait'
		end
		note(('narration: after the fight (%d ms): %s'):format(waited, select(2, st())))
		if not Infinity_IsMenuOnStack('PSTF_NARR') then return fail('the panel is not back after the fight') end
		if r.cur ~= mark.fightText then return fail('another entry after the fight: ' .. r.cur .. ', was ' .. mark.fightText) end
		if math.abs(r.offset - mark.fightPos) > 450 then return fail('went on at ' .. r.offset .. ', held at ' .. mark.fightPos) end
		-- area travel as a player does it: the party stands near the Hive's exit to AR0402, a click on the travel region
		local reg
		for id, kind, name, x, y in string.gmatch(PSTF_Regions(), '(%-?%d+):(%a+):%-?%d+:%-?%d+:([^:]*):[^:]*:(%-?%d+),(%-?%d+);') do
			if name:lower() == 'to0402' then reg = {id = tonumber(id), x = tonumber(x), y = tonumber(y)} end
		end
		if not reg then return fail('no travel region to0402 in ' .. PSTF_AreaRes()) end
		for i = 0, 5 do
			local p = PSTF_PartyId(i)
			if p and p ~= -1 then PSTF_EvalAs(p, ('JumpToPoint([%d.%d])'):format(reg.x - 200 + 30 * i, reg.y + 140), 1) end
		end
		mark.reg, mark.area = reg, PSTF_AreaRes()
		return true
	end},
	{1500, function()
		local x, y = PSTF_ObjectPoint(mark.reg.id)
		PSTF_CenterAt(x, y)
		PSTF_ClickObject(mark.reg.id, x, y)
		note(('narration: travel click on to0402 at %d,%d: %s'):format(x, y, select(2, st())))
		return true
	end},
	{0, function()
		local r = st()
		if PSTF_AreaRes() == mark.area then
			if bit32.band(r.holds, 32 + 16) ~= 0 then return fail('held before the area changed: ' .. select(2, st())) end
			mark.travelPos = r.pos
			if waited > 30000 then return fail('the party did not travel: ' .. select(2, st())) end
			return 'wait'
		end
		if r.cur ~= 56754 then return fail('the area change dropped the entry: ' .. select(2, st())) end
		if r.play ~= 0 or bit32.band(r.holds, 32) == 0 then
			if waited > 30000 then return fail('the area change did not hold it: ' .. select(2, st())) end
			return 'wait'
		end
		note(('narration: area changed %s -> %s: %s'):format(mark.area, PSTF_AreaRes(), select(2, st())))
		mark.heldPos = r.pos
		return true
	end},
	{0, function()
		local r = st()
		if r.play ~= 1 then
			if waited > 15000 then return fail('it did not go on in the new area: ' .. select(2, st())) end
			return 'wait'
		end
		note(('narration: goes on in %s after %d ms: %s'):format(PSTF_AreaRes(), waited, select(2, st())))
		if math.abs(r.offset - mark.heldPos) > 450 then return fail('went on at ' .. r.offset .. ', held at ' .. mark.heldPos) end
		if not Infinity_IsMenuOnStack('PSTF_NARR') then return fail('the panel is not up in the new area') end
		return true
	end},
}

function pstfDlgTest()
	local s = steps[step]
	if not s then
		note('narration: ok')
		pstfDlgTest = nil
		return
	end
	if now() - t < s[1] then return end
	local r = s[2]()
	if r == 'wait' then
		waited = now() - t - s[1]
		if waited > 100000 then fail('step ' .. step .. ' waited too long') end
		return
	end
	if not r then
		if pstfDlgTest then fail('step ' .. step) end
		return
	end
	step, t, waited = step + 1, now(), 0
end
