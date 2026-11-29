-- SPDX-License-Identifier: GPL-2.0-or-later
-- S175 (coverage plan G21): every feature switch off ([dev] kept for the harness). The engine code must be vanilla
-- apart from the two dev sites: the frame tick call (RVA 144254) and the luaAuto call (RVA 22627A). PSTF_Patches lists
-- every write our DLL made into Torment.exe; no menu of ours may exist.
-- Run: tools\with_ini.ps1 -AllOff -Run { tools\launch.ps1 -Save 000000126 -Lua tests\ingame\alloff.lua -Until 'alloff: ok|TEST FAIL' -Close }
-- Toggle check: the same file without -AllOff fails (tbc, lighting ... sites listed).
local allowed = {['144254+5'] = true, ['22627A+5'] = true}
local n, list = PSTF_Patches()
local extra = {}
for site in (list or ''):gmatch('[^,]+') do if not allowed[site] then extra[#extra + 1] = site end end
PSTF_Note(string.format('alloff: %d sites written: %s', n, list))
local menus = {}
for _, name in ipairs({'PSTF_BAR', 'PSTF_PORTRAITS', 'PSTF_STATUS', 'PSTF_TBC', 'PSTF_ROLL', 'PSTF_SAVE1'}) do
	if Infinity_IsMenuOnStack and Infinity_IsMenuOnStack(name) then menus[#menus + 1] = name end
end
if #extra > 0 then
	PSTF_Note('TEST FAIL: engine sites written with every feature off: ' .. table.concat(extra, ','))
elseif #menus > 0 then
	PSTF_Note('TEST FAIL: our menus on the stack with every feature off: ' .. table.concat(menus, ','))
else
	PSTF_Note('alloff: ok')
end
