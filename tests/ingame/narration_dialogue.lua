-- SPDX-License-Identifier: GPL-2.0-or-later
-- The read-aloud panel stays away for a whole dialogue: between two nodes the engine has no dialogue for 30 to 160 ms, and
-- the panel (a bestiary entry with its picture) used to flash up in each of those gaps.
-- An entry is being read, Morte's dialogue opens, replies are picked, and as each one ends the next is asked for at once (as
-- a scene that hands over from one speaker to the next). Every main-loop frame: the panel must not be up between the
-- first node and the last. After the last dialogue it comes back and the voice goes on.
--   tools\itest.ps1 -Save 000000126 -Lua tests\ingame\narration_dialogue.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'}
--     -Until 'narration_dialogue: ok|TEST FAIL' -Timeout 90
-- Needs VT39735.WAV and [voice] narration=1. Fails as "nothing was tested" when no gap came up.
local function clock() return Infinity_GetClockTicks() end
local function note(s) PSTF_Note('narration_dialogue: ' .. s) end
local function fail(s) PSTF_Note('TEST FAIL: narration_dialogue: ' .. s) pstfDlgTest = nil end
local t0, phase, opened, lastNode, clicked, clicks = clock(), 'start', 0, 0, 0, 0
local inGap, gaps, flashes, up, flashMs, longest = false, 0, 0, 0, 0, 0
local TALKS = {{'Morte', 'DMORTE'}, {'Dakkon', 'DDAKKON'}, {'Morte', 'DMORTE'}, {'Dakkon', 'DDAKKON'}}
local talk, asked = 1, true
local function open()
	local who = PSTF_FindActor(TALKS[talk][1])
	if not who or who < 0 then return fail(TALKS[talk][1] .. ' is not here') end
	PSTF_EvalAs(who, 'StartDialogOverride("' .. TALKS[talk][2] .. '",Protagonist)', 1)
end
local function cur() return tonumber(PSTF_Narration(1):match('cur=(%-?%d+)')) end
local function playing() return PSTF_Narration(1):match('play=1') ~= nil end
function pstfDlgTest()
	local now = clock()
	if now - t0 > 70000 then return fail('took too long in ' .. phase) end
	if phase == 'start' then
		if now - t0 < 1500 then return end
		PSTF_EvalAs(PSTF_PartyId(0), 'AddJournalEntry(39735,QUEST)')
		phase = 'reads'
	elseif phase == 'reads' then
		if cur() ~= 39735 or not Infinity_IsMenuOnStack('PSTF_NARR') then return end
		open()
		phase = 'opens'
	elseif phase == 'opens' then
		if PSTF_DlgNode() == 0 then return end
		opened, lastNode, phase = now, now, 'talk'
	elseif phase == 'talk' then
		if now - opened < 100 then lastNode = now return end -- the panel's Lua sees the dialogue a frame later
		local panel = Infinity_IsMenuOnStack('PSTF_NARR')
		if PSTF_DlgNode() ~= 0 then
			if inGap then
				gaps, longest = gaps + 1, math.max(longest, now - lastNode)
				if up > 0 then flashes, flashMs = flashes + 1, flashMs + up end
			end
			inGap, up, lastNode, asked = false, 0, now, false
			if now - clicked > 500 then
				clicked, clicks = now, clicks + 1
				local first, last
				for _, v in ipairs(dialogTable or {}) do
					if v.marker ~= nil then first, last = first or v.marker, v.marker end
				end
				if clicks % 2 == 0 then worldScreen:StepDialog()
				elseif last then pstfDlgReplyClick(clicks < 12 and first or last) end
			end
		else
			inGap = true
			if not asked and talk < #TALKS then asked, talk = true, talk + 1 open() end
			if panel then up = math.max(up, now - lastNode) end
			if now - lastNode > 800 then
				note(string.format('%d gaps between nodes (longest %d ms), the panel came up in %d of them', gaps, longest, flashes))
				if gaps == 0 then return fail('no gap between nodes came up: nothing was tested') end
				if flashes > 0 then return fail('the panel flashed between two nodes') end
				phase = 'after'
			end
		end
	elseif phase == 'after' then
		if not playing() or not Infinity_IsMenuOnStack('PSTF_NARR') then return end
		note('the panel is back ' .. (now - lastNode) .. ' ms after the dialogue and reads on')
		PSTF_NarrControl('close', 'test')
		PSTF_Note('narration_dialogue: ok')
		pstfDlgTest = nil
	end
end
