-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test of the picture in the Biography window ([menu] bio_picture, src/modules/menu/bio_picture.h): for every
-- party member, the record screen's Biography window brings up PSTF_BIOPIC with that member's bestiary picture, in
-- the wheel left of the text; Done takes it away.
-- Run: tools\launch.ps1 -Save 000000200 -Lua tests\ingame\bio_picture.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'; PSTF_CMD_DIR='D:\pst-ee-forever\build\tmp'}
--      -Until 'bio_picture: ok|TEST FAIL' -Close -Timeout 240
-- PSTF_CMD_DIR is what gives us PSTF_Shot: logs\bio_picture_<k>.bmp. Look at the screenshots (or the log's "menu: biography picture" lines) for how the plate sits. Toggle check:
-- menu.bio_picture=0 fails it at once.
local function note(s) PSTF_Note('bio_picture: ' .. s) end
local function fail(s) PSTF_Note('TEST FAIL: bio_picture: ' .. s) pstfDlgTest = nil end
local function now() return Infinity_GetClockTicks() end
local steps, at, t, pics = {}, 1, now(), {}
local function add(ms, f) steps[#steps + 1] = {ms, f} end
local function open() Infinity_PushMenu('CHARACTER_BIOGRAPHY') return true end
local function close() Infinity_PopMenu('CHARACTER_BIOGRAPHY') return true end

add(1500, function()
	if not pstfBioTick then return fail('the biography picture Lua is not there (off in the ini?)') end
	Infinity_OnPortraitLClick(0)
	return true
end)
add(300, function() e:GetActiveEngine():OnLeftPanelButtonClick(4) return true end)
for k = 0, Infinity_GetNumCharacters() - 1 do
	add(700, function() Infinity_OnPortraitLClick(k) return true end)
	add(400, function()
		if Infinity_IsMenuOnStack('PSTF_BIOPIC') then return fail('plate up on the sheet alone ' .. k) end
		return open()
	end)
	add(600, function()
		local c = characters[currentID]
		local idx = PSTF_SpriteBestiary(currentID)
		note(('%s: bestiary index %d, picture %s'):format(tostring(c and c.name), idx, tostring(pstfBio.image)))
		if not Infinity_IsMenuOnStack('PSTF_BIOPIC') then return fail(tostring(c and c.name) .. ': no plate') end
		if pics[pstfBio.image] then return fail(tostring(c and c.name) .. ': the picture of ' .. pics[pstfBio.image]) end
		pics[pstfBio.image] = tostring(c and c.name)
		local sw, sh = Infinity_GetScreenSize()
		local x, y = pstfBioPlace()
		local mx, my, mw, mh = Infinity_GetMenuArea('CHARACTER_BIOGRAPHY')
		note(('screen %dx%d, window %s %s %s %s, plate at %d,%d'):format(sw, sh, tostring(mx), tostring(my), tostring(mw),
			tostring(mh), x, y))
		if mw == 766 and (x ~= math.floor((sw - 766) / 2 + 100) or y ~= math.floor((sh - 593) / 2 + 57)) then return fail('plate not in the wheel') end
		if x < 0 or y < 0 or x + PSTF_BIO.w > sw or y + PSTF_BIO.h > sh then return fail('plate off screen') end
		if PSTF_Shot then PSTF_Shot((PSTF_SHOT_TO or 'pst_forever/logs') .. '/bio_picture_' .. k .. '.bmp') end
		return true
	end)
	add(0, close)
	add(400, function()
		if Infinity_IsMenuOnStack('PSTF_BIOPIC') then return fail('plate still up after Done ' .. k) end
		return true
	end)
end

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
