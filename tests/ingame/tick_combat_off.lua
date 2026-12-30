-- SPDX-License-Identifier: GPL-2.0-or-later
-- Regression test for the duration audit's vanilla mode (investigation F-12, test-tick half): with combat
-- off (tbc.enabled=0) the combat OnTick that normally calls pstfTestTick is not installed, so
-- PSTF_TEST_TICK=1 must register its own tick handler (tbc_module.cpp TestTickCombatOff). This driver uses
-- only PSTF_Note -- the dev bridge's always-on probe, present with every feature module off (dev.lua stays
-- on under with_ini -AllOff) -- so it runs with every feature switch off. If the handler is not registered,
-- pstfTestTick never runs, nothing is logged, and launch.ps1 times out instead of matching ok.
-- Run: tools\with_ini.ps1 -AllOff -Run { tools\launch.ps1 -Save 000000990 -Lua tests\ingame\tick_combat_off.lua -Env @{PSTF_TEST_TICK='1'} -Until 'tick_combat_off: ok|TEST FAIL' -Close -Timeout 60 }
-- Toggle check: the same run without PSTF_TEST_TICK=1 must not log ok (with combat off there is no tick handler).
local n = 0
function pstfTestTick()
  n = n + 1
  if n >= 3 then
    pstfTestTick = nil
    PSTF_Note('tick_combat_off: ok')
  end
end
