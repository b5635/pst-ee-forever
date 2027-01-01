-- SPDX-License-Identifier: GPL-2.0-or-later
-- A wound's damage (Lacerate, Rend) makes no hit sound; with PSTF_BleedSound(0) the same damage does (the toggle check).
--   tools\itest.ps1 -Save 000000126 -Lua tests\ingame\bleed_sound.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'bleed_sound: ok|TEST FAIL' -Timeout 90
local n, step, before, heard = 0, 0, nil, {}
local id, hp
local function counts()
	local t = {}
	for res, c in PSTF_SoundStarts():gmatch('([^:;]+):(%d+);') do t[res] = tonumber(c) end
	return t
end
local function fail(m) PSTF_Note('TEST FAIL: bleed_sound: ' .. m) PSTF_BleedSound(1) pstfTestTick = nil end
function pstfTestTick()
	n = n + 1
	if n == 60 then id = PSTF_PartyId(0) PSTF_SetHp(id, 60, 60) end
	if n < 120 or (n - 120) % 60 ~= 0 then return end
	-- 1, 3, 5: as a blow; 2, 4, 6: as it is now. What starts within 2 s of it counts.
	if before then
		local hit, all = 0, ''
		for res, c in pairs(counts()) do
			local d = c - (before[res] or 0)
			if d > 0 then
				all = all .. ' ' .. res
				if res:match('^HIT_') then hit = hit + d end
			end
		end
		PSTF_Note(('bleed_sound: wound %d, %s: hit sounds %d, started:%s'):format(step, step % 2 == 1 and 'loud' or 'quiet', hit, all))
		heard[step] = hit
	end
	if step == 6 then
		local _, left = PSTF_BleedSound(1)
		for i = 1, 6 do
			if i % 2 == 1 and heard[i] < 1 then return fail('no hit sound with the switch off: nothing measured') end
			if i % 2 == 0 and heard[i] > 0 then return fail('a wound made a hit sound') end
		end
		if left < 3 then return fail('left out ' .. left) end
		PSTF_Note('bleed_sound: ok')
		pstfTestTick = nil
		return
	end
	step = step + 1
	before = counts()
	PSTF_BleedSound(step % 2 == 1 and 0 or 1, id)
end
