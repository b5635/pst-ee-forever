-- SPDX-License-Identifier: GPL-2.0-or-later
-- Writes every byte range our DLL changed in Torment.exe to the log, for the overlap check with EEex.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\patches_dump.lua -Hires -Until 'patches_dump: ok' -Close
--      python -I tools/eeex_audit.py compat --patches "<game>/pst_forever/logs/pst_forever.log"
local n = PSTF_Patches()
PSTF_Note(n > 0 and 'patches_dump: ok' or 'TEST FAIL: no writes listed')
