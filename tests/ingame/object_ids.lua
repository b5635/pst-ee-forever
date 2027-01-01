-- SPDX-License-Identifier: GPL-2.0-or-later
-- The engine's object numbers after a long session (engine/object_ids.h): its counter and its array are moved up to just below their
-- ends, then the game goes on. Without the fix it closes at Torment.exe+1A172B or another place that looks an object up.
-- Prefix `pstfIdsOff = true` = without it (must crash). `pstfIdsCounter = true` = the counter alone, the array left as it is: with
-- pstfIdsOff the player's crash of 2026-12-31, at Torment.exe+1A172B every time. Needs a save where objects are made all the time.
--   tools\itest.ps1 -Save 000700229 -Lua tests\ingame\object_ids.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'} -Until 'object_ids: ok|TEST FAIL|CRASH \(' -Timeout 90
local n, made0 = 0, 0
local function num(s, k) return tonumber(s:match(k .. '=(%-?%d+)')) end
function pstfTestTick()
	n = n + 1
	if n == 30 then
		local s = PSTF_ObjectIds(pstfIdsOff and 0 or 1, 0x7FFF - 20, pstfIdsCounter and -1 or 0x7FFF - 20)
		made0 = num(s, 'made')
		PSTF_Note('object_ids: moved up: ' .. s)
	end
	if n < 30 then return end
	if n % 200 == 0 then PSTF_Note('object_ids: tick ' .. n .. ' ' .. PSTF_ObjectIds()) end
	if n < 900 then return end
	local s = PSTF_ObjectIds()
	pstfTestTick = nil
	if num(s, 'made') - made0 < 60 or num(s, 'rounds') < 1 or (not pstfIdsCounter and num(s, 'reused') < 20) then
		return PSTF_Note('TEST FAIL: object_ids: the numbers never ran out, nothing proved: ' .. s)
	end
	for i = 0, 5 do
		local id = PSTF_PartyId(i)
		if id and id ~= -1 and not PSTF_SpritePos(id, 1) then return PSTF_Note('TEST FAIL: object_ids: party member ' .. i .. ' is lost') end
	end
	PSTF_Note('object_ids: ok ' .. s)
end
