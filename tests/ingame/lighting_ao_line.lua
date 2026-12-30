-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test: sprite AO is one value per creature. The Nameless One stands beside a slab in the Mortuary (AR0202,
-- 2112,2456; with the maps from before tools/make_heights.py it was 1096,2766), where ao.bin jumps from the dark floor to the slab's open top in the middle of him: read per pixel
-- column it drew a hard vertical line down his body.
-- Run (any save in AR0202, he is moved to the spot): tools\launch.ps1 -Save 000700012 -Lua tests\ingame\lighting_ao_line.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'lighting_ao_line: ok|TEST FAIL' -Close
-- Shots: pst_forever/logs/ao_line_{on,off}.bmp.
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) pstfTestTick = nil end
local n, id = 0, -1

function pstfTestTick()
  n = n + 1
  if n == 5 then
    id = PSTF_PartyId(0)
    if PSTF_AreaRes() ~= 'AR0202' then return fail('needs a save in AR0202, this is ' .. tostring(PSTF_AreaRes())) end
    local x, y = PSTF_SpritePos(id, 1)
    if math.abs(x - 2112) > 2 or math.abs(y - 2456) > 2 then PSTF_EvalAs(id, 'JumpToPoint([2112.2456])', 1) end
    PSTF_LightSet('sprite_ao', 100)
  end
  if n == 25 then PSTF_CenterOn(id) end
  if n == 45 then PSTF_LightShot('pst_forever/logs/ao_line_on.bmp', 1) end
  if n < 50 then return end
  local x, y = PSTF_SpritePos(id, 1)
  -- the spot: the map under his feet jumps within his width
  local rlo, rhi = 2, -1
  local edge, step, last = x, 0, nil
  for dx = -20, 20, 4 do
    local _, ao = PSTF_LightAo(x + dx, y)
    rlo, rhi = math.min(rlo, ao), math.max(rhi, ao)
    if last and math.abs(ao - last) > step then edge, step = x + dx, math.abs(ao - last) end
    last = ao
  end
  if rhi - rlo < 0.5 then return fail(string.format('no AO jump at %d,%d (%.2f..%.2f): not the spot', x, y, rlo, rhi)) end
  -- the creature: every pixel of his torso has the same AO, on both sides of the jump
  local lo, hi, left, right = 2, -1, 0, 0
  for dy = 40, 56, 8 do
    for dx = -28, 28, 4 do
      local v = {PSTF_LightMask(x + dx, y - dy)}
      if v[2] >= 0 and math.abs(v[1] - dy) < 3 then  -- his own pixel: its height is above his feet, not the zombie's
        lo, hi = math.min(lo, v[12]), math.max(hi, v[12])
        if x + dx < edge then left = left + 1 else right = right + 1 end
      end
    end
  end
  local _, _, _, _, under = PSTF_LightAo(x, y)
  PSTF_Note(string.format('lighting_ao_line: at %d,%d map %.2f..%.2f, creature %.3f..%.3f over %d + %d px, floor under him %.3f',
    x, y, rlo, rhi, lo, hi, left, right, under))
  if left < 5 or right < 5 then return fail('too few of his pixels beside the jump') end
  if hi - lo > 0.005 then return fail('his AO changes across the body: a line') end
  if math.abs(lo - under) > 0.03 then return fail('his AO is not the floor under him') end
  PSTF_LightSet('sprite_ao', 0)
  pstfTestTick = function()
    n = n + 1
    if n < 56 then return end
    PSTF_LightShot('pst_forever/logs/ao_line_off.bmp', 1)
    PSTF_Note('lighting_ao_line: ok')
    pstfTestTick = nil
  end
end
