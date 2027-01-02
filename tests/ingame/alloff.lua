-- SPDX-License-Identifier: GPL-2.0-or-later
-- S175 (coverage plan G21): every feature switch off ([dev] kept for the harness). The engine code must be vanilla
-- apart from the sites below. PSTF_Patches lists
-- every write our DLL made into Torment.exe; no menu of ours may exist.
-- Run: tools\with_ini.ps1 -AllOff -Set 'sound.max_voices=0','cinematic.floor_light=0' -Run { tools\launch.ps1 -Save 000000126 -Lua tests\ingame\alloff.lua -Until 'alloff: ok|TEST FAIL' -Close }
-- Toggle check: the same file without -AllOff fails (tbc, lighting ... sites listed).
-- Sites by address, whatever the length: Torment.exe | the Linux Torment.
local allowed = {
	['144254'] = 1, ['15BE68'] = 1, ['22627A'] = 1, ['27AAEB'] = 1,  -- the dev module's two
	['159150'] = 1, ['177CA0'] = 1,  -- the autoload skips the intro movies (dev)
	['161EFD'] = 1,  -- engine/floater_owner.h: a crash of the engine's, fixed without a switch
	['477596'] = 1, ['478886'] = 1, ['6DEC7F'] = 1, ['6DC70B'] = 1,  -- engine/engine_fixes.h: music with no song file, a crash of the engine's
	['2D0290'] = 1, ['3636D0'] = 1,  -- engine/object_ids.h: the same
	['215B00'] = 1, ['215140'] = 1, ['2667C0'] = 1, ['266990'] = 1}  -- [text] world_size applies in game: hooked, does nothing at 0
local n, list = PSTF_Patches()
local extra = {}
for site in (list or ''):gmatch('[^,]+') do if not allowed[site:match('^%x+')] then extra[#extra + 1] = site end end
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
