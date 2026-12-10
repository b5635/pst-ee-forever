-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test: torches and other point lights cast creature cut-out shadows ([lighting] point_shadows).
-- The Nameless One jumps beside the area's first baked light (half its radius to its right) and must cast
-- a shadow from it; point_shadows=0 must draw none (the toggle check).
-- Run (save 76: AR1400 has baked lights):
--   tools\launch.ps1 -Save 000000076 -Lua tests\ingame\lighting_point_shadows.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'lighting_point_shadows: ok|TEST FAIL' -Close
-- Shots: pst_forever/logs/point_shadows_on.bmp and _off.bmp (half size; prefix pstfFullShot = 1 for full size).
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) pstfTestTick = nil end
local n, lights, casts, tno = 0, 0, 0, -1

function pstfTestTick()
  n = n + 1
  if n == 2 then
    tno = PSTF_PartyId(0)
    -- the light whose floor reach (radius over its height) is widest: many baked torches sit higher than they reach
    local _, _, _, _, count = PSTF_LightAt(0)
    local best, reach = -1, 0
    for i = 0, count - 1 do
      local _, _, lz, lr = PSTF_LightAt(i)
      local g = lr > lz and math.sqrt(lr * lr - lz * lz) or 0
      if g > reach then best, reach = i, g end
    end
    if best < 0 then return fail('no baked light here reaches the floor') end
    local x, y, z, r = PSTF_LightAt(pstfPointLight or best)
    PSTF_EvalAs(tno, string.format('JumpToPoint([%d.%d])', math.floor(x + reach * 0.5), math.floor(y + 4)), 1)
    PSTF_Note(string.format('lighting_point_shadows: light at %d,%d height %d radius %d (%d lights)', x, y, z, r, count))
    return
  end
  if n == 12 then  -- the view onto him
    local sx, sy = PSTF_SpritePos(tno, 1)
    if sx then C:Eval(string.format('MoveViewPoint([%d.%d],INSTANT)', sx, sy)) end
  end
  if n < 30 then return end
  if n <= 40 then
    local _, _, _, _, _, _, _, pl, pc = PSTF_LightShadows()
    lights = math.max(lights, pl or 0)
    casts = math.max(casts, pc or 0)
  end
  if n == 40 then PSTF_LightShot('pst_forever/logs/point_shadows_on.bmp', pstfFullShot) PSTF_LightSet('point_shadows', 0) end
  if n == 44 then
    local _, _, _, _, _, _, _, pl = PSTF_LightShadows()
    PSTF_LightShot('pst_forever/logs/point_shadows_off.bmp', pstfFullShot)
    PSTF_LightSet('point_shadows', 1)
    PSTF_Note(string.format('lighting_point_shadows: lights with creature shadows %d, shadows %d; off: %d',
      lights, casts, pl or -1))
    if casts == 0 then return fail('no point-light creature shadows') end
    if (pl or 0) ~= 0 then return fail('point_shadows=0 still draws them') end
    PSTF_Note('lighting_point_shadows: ok')
    pstfTestTick = nil
  end
end
