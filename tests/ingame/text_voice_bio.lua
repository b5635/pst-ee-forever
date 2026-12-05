-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test of the spoken biographies ([voice] biography, src/modules/voice/text_voice*): the Biography window of the
-- record screen, for all eight party members.
-- Needs VT38787 and VT39423..VT39429.WAV in override (D:\pst-voiceover-engine, python pst_texts.py install).
-- Run: tools\launch.ps1 -Save 000000200 -Lua tests\ingame\text_voice_bio.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'}
--      -Until 'text_voice_bio: ok|TEST FAIL' -Close -Timeout 240
-- Per member: the sheet alone is silent, the window plays that member's strref (one voice), Done stops it.
-- Then: the window left open while the sheet changes member -> the other one's voice. Toggle check: voice.biography=0 fails.
local function note(s) PSTF_Note('text_voice_bio: ' .. s) end
local function fail(s) PSTF_Note('TEST FAIL: text_voice_bio: ' .. s) pstfDlgTest = nil end
local function now() return Infinity_GetClockTicks() end
local want = {[38787] = 'Nameless One', [39423] = 'Morte', [39424] = 'Annah', [39425] = "Dak'kon", [39426] = 'Fall-From-Grace',
	[39427] = 'Ignus', [39428] = 'Nordom', [39429] = 'Vhailor'}
local steps, at, t, seen = {}, 1, now(), {}
local function add(ms, f) steps[#steps + 1] = {ms, f} end
local function playing(ref, what)
	local n = PSTF_VoiceCount(0)
	note(('%s -> strref %s, %d voice(s)'):format(what, tostring(pstfTv.ref), n))
	if pstfTv.ref ~= ref then return fail(what .. ': expected strref ' .. tostring(ref)) end
	if n ~= (ref and 1 or 0) then return fail(what .. ': ' .. n .. ' voices on NARRATIO') end
	return true
end
local function open() Infinity_PushMenu('CHARACTER_BIOGRAPHY') return true end
local function close() Infinity_PopMenu('CHARACTER_BIOGRAPHY') return true end

add(1500, function()
	if not pstfTv or not pstfTvTick then return fail('the screen-text Lua is not there (no VT*.WAV, or off in the ini)') end
	for ref, who in pairs(want) do
		if not PSTF_TextVoiceHas(ref) then return fail(('VT%d.WAV (%s) is not in override'):format(ref, who)) end
	end
	Infinity_OnPortraitLClick(0)
	return true
end)
add(300, function() e:GetActiveEngine():OnLeftPanelButtonClick(4) return true end)
for k = 0, 7 do
	add(700, function() Infinity_OnPortraitLClick(k) return true end)
	add(400, function() return playing(nil, 'sheet ' .. k) and open() end)
	add(600, function()
		local c = characters[currentID]
		local who = want[c.biography]
		if not who then return fail(tostring(c.name) .. ': unknown biography strref ' .. tostring(c.biography)) end
		note(c.name .. ' reads ' .. c.biography .. ' (' .. who .. ')')
		if who:lower() ~= c.name:lower() and not (k == 0 and c.biography == 38787) then return fail('that is the text of ' .. who) end
		seen[c.biography] = true
		return playing(c.biography, 'biography ' .. k)
	end)
	add(0, close)
	add(400, function() return playing(nil, 'closed ' .. k) end)
end
add(0, function()
	for ref, who in pairs(want) do
		if not seen[ref] then return fail('nobody in the party has the biography of ' .. who) end
	end
	return open()
end)
add(600, function() return playing(characters[currentID].biography, 'open') end)
add(0, function() pstfBioWas = currentID Infinity_OnPortraitLClick(0) return true end)
add(600, function()
	if currentID == pstfBioWas then return fail('the sheet did not change') end
	return playing(characters[currentID].biography, 'another member, window open')
end)
add(0, close)
add(400, function() return playing(nil, 'closed') end)

function pstfDlgTest()
	local s = steps[at]
	if not s then
		note('ok')
		pstfDlgTest = nil
		return
	end
	if now() - t < s[1] then return end
	if not s[2]() then
		if pstfDlgTest then fail('step ' .. at) end
		return
	end
	at, t = at + 1, now()
end
