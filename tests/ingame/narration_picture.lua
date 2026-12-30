-- SPDX-License-Identifier: GPL-2.0-or-later
-- The read-aloud panel opens for a creature just met: its bestiary picture's texture pages were inflated and uploaded in that
-- frame (18 ms and more); they are inflated on threads now from the moment the entry is queued (hires::PictureSoon).
-- Fails when the engine had to inflate a page itself, or the panel never showed. The pages must not be on the player's own warm
-- list (pst_forever\cache\pvrz_warm.txt: MOS0407..0409), or it proves nothing.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\narration_picture.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'}
--   -Until 'narration_picture: ok|TEST FAIL' -Close -Timeout 60
-- Toggle check: tools\with_ini.ps1 -Set 'hires.preload_pages=0' fails it.
local function now() return Infinity_GetClockTicks() end
local function inflates() local v = {PSTF_HiresPages()} return v[1], v[15] end
local t0, asked, seen, own0 = now(), nil, nil, 0
local pic = {'JRGODKN'}  -- 3 pages of its own, not on the shipped warm list
function pstfDlgTest()
	local ms = now()
	if not asked then
		if ms - t0 < 6000 then return end
		_, own0 = inflates()
		PSTF_Perf(1)
		PSTF_PerfRecord('picture')
		PSTF_NarrBeast(3618, -1, pic[1], 'test')
		asked = ms
		return
	end
	if not seen and pstfNqS and pstfNqS.cur and pstfNqS.image == pic[1] then seen = ms end
	if seen and ms - seen > 1000 then
		PSTF_PerfRecord()
		pstfDlgTest = nil
		local perf = tostring(PSTF_Perf())
		PSTF_Note('narration_picture: shown ' .. (seen - asked) .. ' ms after it was queued: ' .. perf)
		local on, own = inflates()
		if on ~= 1 then PSTF_Note('TEST FAIL: narration_picture: preload_pages is off') return end
		if own > own0 then PSTF_Note('TEST FAIL: narration_picture: the engine inflated ' .. own - own0 .. ' pages itself') return end
		PSTF_Note('narration_picture: ok')
	elseif ms - asked > 15000 then
		pstfDlgTest = nil
		PSTF_Note('TEST FAIL: narration_picture: the panel never showed the picture')
	end
end
