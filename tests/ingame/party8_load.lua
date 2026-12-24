-- SPDX-License-Identifier: GPL-2.0-or-later
-- 9-member party save/load round trip: loads the quick save party8.lua wrote with 9 members and checks
-- the engine restored all 9 in the same order with the same portrait slots, and the triggers see them.
-- Saved layout (party8.lua: MorteF left as member 7 and rejoined last): order ...,Vhail,Grace,Nordom,MorteF;
-- portraits ...,Vhail,MorteF,Grace,Nordom (MorteF got the freed portrait slot 6 back). InPartySlot reads the
-- portrait slot.
-- Run after party8.lua: tools\launch.ps1 -Save 000000001 -Lua tests\ingame\party8_load.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'party8_load: ok|TEST FAIL' -Close
local want = 'Nameless,Dakkon,Annah,Morte,Ignus,Vhail,Grace,Nordom,MorteF'
local f = 0
local function fail(msg) PSTF_Note('TEST FAIL: party8_load: ' .. msg) pstfTestTick = nil end
function pstfTestTick()
	f = f + 1
	if f ~= 3 then return end
	local names = PSTF_PartyNames()
	if names ~= want then return fail('party ' .. names .. ', want ' .. want) end
	local s = PSTF_Party()
	local count = tonumber(s:match('count=(%-?%d+)'))
	if count ~= 9 then return fail('count ' .. tostring(count)) end
	local order, fixed = s:match('order=([^ ]+)'), s:match('fixed=([^ ]+)')
	local o = {}
	for id in order:gmatch('[^,]+') do o[#o + 1] = id end
	local want_fixed = table.concat({o[1], o[2], o[3], o[4], o[5], o[6], o[9], o[7], o[8]}, ',')
	if fixed ~= want_fixed then return fail('portraits ' .. fixed .. ', want ' .. want_fixed) end
	local tno = PSTF_PartyId(0)
	if PSTF_Trigger(tno, 0x406a, 9, '') ~= 1 then return fail('NumInParty(9)') end
	if PSTF_Trigger(tno, 0x4090, 7, 'Grace') ~= 1 then return fail('InPartySlot("Grace",7)') end
	if PSTF_Trigger(tno, 0x4090, 8, 'Nordom') ~= 1 then return fail('InPartySlot("Nordom",8)') end
	if PSTF_Trigger(tno, 0x4090, 6, 'MorteF') ~= 1 then return fail('InPartySlot("MorteF",6)') end
	PSTF_Note('party8_load: ok ' .. names)
	pstfTestTick = nil
end
