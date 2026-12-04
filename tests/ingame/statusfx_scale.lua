-- SPDX-License-Identifier: GPL-2.0-or-later
-- Look at the hit effects by damage: 3 (minor), 10 (medium), 25 HP (a lot) of each type on the Nameless One.
-- Run: tools\itest.ps1 -Save 000000126 -Lua tests\ingame\statusfx_scale.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'statusfx_scale: ok|TEST FAIL'
-- Shots (full size): pst_forever/logs/scale_<type>_<hp>.bmp
local types = {{0x8, 'burn', 13}, {0x2, 'frost', 8}, {0x4, 'shock', 5}, {0x1, 'corrode', 24}, {0x20, 'toxin', 24},
  {0x200, 'spectral', 18}, {0x400, 'rime', 14}}
local hp = {3, 10, 25}
local n, i, t0, tno = 0, 0, 30, -1
function pstfTestTick()
  n = n + 1
  if n == 3 then tno = PSTF_PartyId(0) PSTF_CenterOn(tno) end
  if n < t0 then return end
  local ty, d = types[math.floor(i / 3) + 1], hp[i % 3 + 1]
  if not ty then PSTF_Note('statusfx_scale: ok') pstfTestTick = nil return end
  if n == t0 then PSTF_StatusFxHit(tno, ty[1], d) end
  if n == t0 + ty[3] then PSTF_LightShot('pst_forever/logs/scale_' .. ty[2] .. '_' .. d .. '.bmp', 1) end
  if n == t0 + 100 then i = i + 1 t0 = n + 5 end
end
