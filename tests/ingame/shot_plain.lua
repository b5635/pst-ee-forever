-- SPDX-License-Identifier: GPL-2.0-or-later
-- One full-size shot of the world after a few drawn frames: pst_forever\logs\plain_shot.bmp. For the options window's
-- before/after media (tools/make_config_media.py), with the ini toggle under test set by tools\with_ini.ps1.
-- Run: tools\with_ini.ps1 -Set 'hires.areas=0' -Run { tools\itest.ps1 -Save 000700024 -Lua tests\ingame\shot_plain.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'shot_plain: ok|TEST FAIL' }
local n = 0
function pstfTestTick()
  n = n + 1
  if n == 60 then PSTF_LightShot('pst_forever/logs/plain_shot.bmp', 1) end
  if n == 64 then
    PSTF_Note('shot_plain: ok')
    pstfTestTick = nil
  end
end
