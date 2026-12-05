-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test of the menu-screen voice-over ([voice] quests/journal/bestiary/items/spells, src/modules/voice/text_voice*).
-- Needs the sample files (VT59884, 59888, 39516, 39477, 3596, 3586, 64143, 66172, 67, 68, 50988 .WAV in override:
-- D:\pst-voiceover-engine, python pst_texts.py install).
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\text_voice.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1';
--      PSTF_SHOT_DIR='<dir>'; PSTF_SHOT_EVERY_MS='700'} -Until 'text_voice: ok|TEST FAIL' -Close -Timeout 240
-- 1. quest picked -> its newest entry plays; another quest -> that one, one voice only; other tab -> silence; back -> again.
-- 2. the quest moves on (its ending arrives while shown) -> the new entry's voice (here: silence, no file).
-- 3. journal: a real click on an entry's speaker plays it, a click on its text stops it, another entry replaces it.
-- 4. bestiary: a creature plays; Dak'kon's text follows his script variable.
-- 5. journal closed -> silence. 6. every item in the pack: our strref is the text the game shows; dagger and scalpel play;
-- 7. Magic Missile plays, closing it stops.
-- Toggle check: with_ini.ps1 -Set 'voice.quests=0' fails at 1.
local function note(s) PSTF_Note(s) end
local function fail(msg) note('TEST FAIL: ' .. msg) pstfDlgTest = nil end
local function now() return Infinity_GetClockTicks() end
local step, t = 1, now()
local function voices() return PSTF_VoiceCount(0) end
local function want(ref, what)
	local n = voices()
	note(('text_voice: %s -> strref %s, %d voice(s)'):format(what, tostring(pstfTv.ref), n))
	if pstfTv.ref ~= ref then return fail(what .. ': expected strref ' .. tostring(ref)) end
	if n ~= (ref and 1 or 0) then return fail(what .. ': ' .. n .. ' voices on NARRATIO') end
	return true
end
local function quest(entry) return entryToQuest[entry] end
local function beast(ref)
	for k, c in ipairs(bestiary) do
		for i = 0, 5 do if c['desc' .. i] == ref then return k, c end end
	end
end
local function journalClick(dx, dy)
	local sw, sh = Infinity_GetScreenSize()  -- the menu is 1024 x 768, centred
	PSTF_Input(('move %d %d; wait 60; click 1'):format((sw - 1024) / 2 + dx, (sh - 768) / 2 + dy))
end
local function slotOf(res)
	for k, v in pairs(characters[id].equipment) do
		if v.empty == 0 and v.item and v.item.res and v.item.res:upper() == res then return k, v end
	end
end

local dak, dakRow
local steps = {
	{1500, function()
		if not pstfTv or not pstfTvTick then return fail('the screen-text Lua is not there (no VT*.WAV, or off in the ini)') end
		for _, r in ipairs{59884, 59888, 39516, 39477, 3596, 3586, 64143, 66172, 68, 50988} do
			if not PSTF_TextVoiceHas(r) then return fail('VT' .. r .. '.WAV is not in override') end
		end
		PSTF_EvalAs(PSTF_PartyId(0), 'GiveItemCreate("DAG1",Myself,1,0,0)')
		return true
	end},
	{600, function() PSTF_EvalAs(PSTF_PartyId(0), 'GiveItemCreate("SCALPEL",Myself,1,0,0)') return true end},
	{600, function() e:GetActiveEngine():OnLeftPanelButtonClick(2) return true end},
	{1200, function()
		if not Infinity_IsMenuOnStack('JOURNAL') then return fail('the journal did not open') end
		updateJournalEntry(59884, 1, const.ENTRY_TYPE_INPROGRESS, 0, 'Day 1, Hour 1')
		updateJournalEntry(59888, 1, const.ENTRY_TYPE_INPROGRESS, 0, 'Day 1, Hour 1')
		updateJournalEntry(39516, 1, const.ENTRY_TYPE_INFO, 0, 'Day 0, Hour 7')
		updateJournalEntry(39477, 1, const.ENTRY_TYPE_INFO, 0, 'Day 0, Hour 7')
		journalMode, currentQuestType = const.JOURNAL_MODE_QUESTS, const.ENTRY_TYPE_INPROGRESS
		selectedQuest = quest(59884)
		return true
	end},
	{500, function() return want(59884, 'quest Soego') end},
	-- real clicks on the quest list: one plays, one on the same quest after the voice ended says it again
	{0, function() selectedQuest, journalSearchString = nil, 'Find Soego' return true end},
	{500, function() return want(nil, 'no quest picked') end},
	{0, function() journalClick(84 + 80, 54 + 10) return true end},
	{700, function() return want(59884, 'real click on a quest') end},
	{0, function() pstfTvStop('test') journalClick(84 + 80, 54 + 10) return true end},
	{700, function() journalSearchString = '' return want(59884, 'clicked again') end},
	{0, function() selectedQuest = quest(59888) return true end},
	{500, function() return want(59888, 'quest Reekwind') end},
	{0, function() journalMode = const.JOURNAL_MODE_JOURNAL return true end},
	{500, function() return want(nil, 'journal tab: nothing plays by itself') end},
	{0, function() journalMode = const.JOURNAL_MODE_QUESTS return true end},
	{500, function() return want(59888, 'back on the quest tab') end},
	{0, function() updateJournalEntry(59889, Infinity_GetGameTicks(), const.ENTRY_TYPE_COMPLETE, 0, '') currentQuestType = const.ENTRY_TYPE_COMPLETE return true end},
	{500, function()
		local q = quests[selectedQuest]
		local shown = q.entries[#q.entries].id
		note('text_voice: the finished quest shows entry ' .. shown)
		if shown ~= 59889 then return fail('the ending is not the newest entry') end
		return want(PSTF_TextVoiceHas(59889) and 59889 or nil, 'quest ending')
	end},
	{0, function()
		selectedQuest, journalMode, journalSearchString = nil, const.JOURNAL_MODE_JOURNAL, 'Rule of Threes'
		return true
	end},
	{900, function() journalClick(78 + 22, 54 + 20) return true end},
	{900, function() return want(39477, 'click on the speaker') end},
	{700, function() journalClick(78 + 200, 54 + 30) return true end},
	{700, function() return want(nil, 'click on the text: stops') end},
	{0, function() journalClick(78 + 200, 54 + 30) return true end},
	{700, function() return want(39477, 'click on the text: plays') end},
	{0, function() journalSearchString = 'original journal' return true end},
	{700, function() journalClick(78 + 22, 54 + 20) return true end},
	{700, function() return want(39516, 'another entry replaces it') end},
	{0, function() journalSearchString = '' journalMode = const.JOURNAL_MODE_BESTIARY return true end},
	{500, function() return want(nil, 'bestiary tab, nothing picked') end},
	{0, function() currentBestiaryClass = const.BESTIARY_CLASS_NPC selectedBestiaryCreature = beast(3596) return true end},
	{500, function() return want(3596, 'bestiary Collector') end},
	{0, function()
		dakRow, dak = beast(64143)
		if not dak or not dak.global then return fail('Dak\'kon\'s texts do not hang on a variable') end
		currentBestiaryClass, selectedBestiaryCreature = const.BESTIARY_CLASS_PC, dakRow
		return true
	end},
	{500, function()
		local v = Infinity_GetScriptVarInt(dak.global)
		note('text_voice: ' .. dak.global .. ' = ' .. v)
		if Infinity_FetchString(dak['desc' .. v]) ~= getBestiaryDesc() then return fail('not the text on screen') end
		return want(dak['desc' .. v], 'bestiary Dak\'kon')
	end},
	-- the same screen with the other value of the variable (the function the menu itself asks)
	{0, function()
		local v, real = Infinity_GetScriptVarInt(dak.global), Infinity_GetScriptVarInt
		dak.other = v == 0 and 1 or 0
		pstfRealVar = real
		Infinity_GetScriptVarInt = function(n) if n == dak.global then return dak.other end return real(n) end
		return true
	end},
	{500, function()
		if Infinity_FetchString(dak['desc' .. dak.other]) ~= getBestiaryDesc() then return fail('not the other text on screen') end
		local ok = want(dak['desc' .. dak.other], 'bestiary Dak\'kon, variable changed')
		Infinity_GetScriptVarInt = pstfRealVar
		return ok
	end},
	{300, function() e:GetActiveEngine():OnLeftPanelButtonClick(2) return true end},
	{900, function()
		if Infinity_IsMenuOnStack('JOURNAL') then return fail('the journal did not close') end
		return want(nil, 'journal closed')
	end},
	{0, function() e:GetActiveEngine():OnLeftPanelButtonClick(3) return true end},
	{1200, function()
		local n = 0
		for k, v in pairs(characters[id].equipment) do
			if v.empty == 0 and v.item and v.item.res and v.item.res ~= '' then
				local ref = PSTF_ItemDescription(v.item.res, v.item.identified)
				if Infinity_FetchString(ref) ~= v.item.description then
					return fail(('%s: strref %d is not the text the game shows'):format(v.item.res, ref))
				end
				n = n + 1
			end
		end
		note('text_voice: ' .. n .. ' items in the pack, every strref matches its text')
		local slot = slotOf('DAG1')
		if n == 0 or not slot then return fail('no bone dagger in the pack') end
		showItemDescriptionInventory(slot)
		return true
	end},
	{700, function() return want(66172, 'item Bone Dagger') end},
	{0, function()
		Infinity_PopMenu('ITEM_DESCRIPTION')
		showItemDescriptionInventory((slotOf('SCALPEL')))
		return true
	end},
	{700, function()
		local i = itemDesc.item
		return want(PSTF_ItemDescription(i.res, i.identified), 'item Scalpel')
	end},
	{0, function() Infinity_PopMenu('ITEM_DESCRIPTION') return true end},
	{500, function() return want(nil, 'item closed') end},
	{0, function() showSpellDetails{name = 3594, description = 50988, icon = 'SPWI107C', index = 0} return true end},
	{700, function() return want(50988, 'spell Magic Missile') end},
	{0, function() Infinity_PopMenu('SPELL_DESCRIPTION') return true end},
	{500, function() return want(nil, 'spell closed') end},
}

function pstfDlgTest()
	local s = steps[step]
	if not s then
		note('text_voice: ok')
		pstfDlgTest = nil
		return
	end
	if now() - t < s[1] then return end
	if not s[2]() then
		if pstfRealVar then Infinity_GetScriptVarInt = pstfRealVar end
		if pstfDlgTest then fail('step ' .. step) end
		return
	end
	step, t = step + 1, now()
end
