-- SPDX-License-Identifier: GPL-2.0-or-later
-- Who makes engine objects, and how many: the count every 200 ticks (engine/object_ids.h). Return addresses as RVAs: name them with
-- python -I tools/crash.py --va RVA ..
--   tools\itest.ps1 -Save 000700229 -Lua tests\ingame\object_ids_look.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'} -Until 'objlook: done' -Timeout 90
local n = 0
function pstfTestTick()
	n = n + 1
	if n % 200 == 0 then PSTF_Note('objlook: tick ' .. n .. ' ' .. PSTF_ObjectIds()) end
	if n == 1000 then PSTF_Note('objlook: done') pstfTestTick = nil end
end
