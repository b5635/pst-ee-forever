-- SPDX-License-Identifier: GPL-2.0-or-later
-- Look test: the paralysis glow with the Nameless One walking back and forth in front of the held one, the fix on all the time.
-- tools\launch.ps1 -Save 000000126 -Lua tests\ingame\pulse_walk.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'}
--   -Until 'pulse_walk: ok|TEST FAIL' -Close -Timeout 90      (shots logs\pulse_walk_NN.bmp)
local n, held, tno, hx, hy, k = 0, nil, nil, 0, 0, 0
local function fail(m) PSTF_Note('TEST FAIL: ' .. m) pstfTestTick = nil end
function pstfTestTick()
  n = n + 1
  if n == 3 then
    local names, s = {}, 0
    for v in PSTF_PartyNames():gmatch('[^,]+') do names[v] = PSTF_PartyId(s) s = s + 1 end
    held, tno = names.Dakkon or names.Annah, names.Nameless
    if not held or not tno then return fail('needs Dak\'kon or Annah and the Nameless One') end
    hx, hy = PSTF_SpritePos(held)
    hx, hy = math.floor(hx), math.floor(hy)
    PSTF_StatusFxApply(held, 109, 0, 2, 300)
    PSTF_EvalAs(tno, string.format('JumpToPoint([%d.%d])', hx - 90, hy + 24), 1)
    PSTF_CenterOn(held)
  elseif n >= 40 and n < 340 and (n - 40) % 75 == 0 then
    local right = (n - 40) / 75 % 2 == 0
    PSTF_EvalAs(tno, string.format('MoveToPoint([%d.%d])', hx + (right and 90 or -90), hy + 24), 1)
  end
  if n > 40 and n < 340 then
    local x, y = PSTF_SpritePos(tno)
    if math.abs(x - hx) < 30 and y > hy and n % 3 == 0 and k < 24 then
      k = k + 1
      local h, c = PSTF_StatusFxPulseMask(hx - 45, hy - 90, 90, 100)
      PSTF_Note(string.format('pulse_walk: shot %d, he is %d,%d px off, glow on %d px, his %d', k, x - hx, y - hy, h, c))
      PSTF_LightShot(string.format('pst_forever/logs/pulse_walk_%02d.bmp', k), 1)
      if c < 500 then return fail('he is in front and takes no pixels from the glow') end
    end
  end
  if n == 345 then
    if k < 6 then return fail('he passed in front in only ' .. k .. ' shots') end
    PSTF_Note('pulse_walk: ok')
    pstfTestTick = nil
  end
end
