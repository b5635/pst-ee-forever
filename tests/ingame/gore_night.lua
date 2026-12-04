-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test: blood is as bright as the floor it lies on (engine::SceneTint), at night too.
-- Run: tools\launch.ps1 -Save 000000166 -Lua tests\ingame\gore_night.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'gore_night: ok|TEST FAIL' -Close -Timeout 200
-- The Nameless One is hit five times at night; the stains must be drawn with a tint well under white.
-- Shots: logs/gore_night_{lit,raw,torch}.bmp: with the tint, without it (the old way: blood shines), and lit by a fire hit.
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) pstfTestTick = nil end
local n, tno = 0, -1
function pstfTestTick()
  n = n + 1
  if n == 3 then tno = PSTF_PartyId(0) PSTF_CenterOn(tno) end
  if n >= 20 and n < 70 and n % 10 == 0 then PSTF_GoreHit(tno, 3, 1, 0) end
  if n == 110 then PSTF_LightShot('pst_forever/logs/gore_night_lit.bmp', 1) end
  if n == 114 then
    local on, r, g, b = PSTF_GoreTint()
    local tod = PSTF_LightGlobal()
    PSTF_Note(string.format('gore_night: tint %.3f %.3f %.3f, time of day %06X', r, g, b, tod))
    if tod == 0xFFFFFF then return fail('not night in this save') end
    if on ~= 1 or r > 0.8 or r < 0.1 then return fail('blood tint ' .. r) end
    PSTF_GoreTint(0)
  end
  if n == 118 then PSTF_LightShot('pst_forever/logs/gore_night_raw.bmp', 1) end
  if n == 122 then PSTF_GoreTint(1) PSTF_StatusFxHit(tno, 8, 30) end
  if n == 150 then PSTF_LightShot('pst_forever/logs/gore_night_torch.bmp', 1) end
  if n == 154 then PSTF_Note('gore_night: ok') pstfTestTick = nil end
end
