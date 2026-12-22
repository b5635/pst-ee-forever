-- SPDX-License-Identifier: GPL-2.0-or-later
-- Blood and status effects of a creature behind a wall stay behind that wall (engine/walls.h). The save has the
-- Nameless One behind a wall in AR0400, only the top of his head in sight.
-- Run: tools\launch.ps1 -Save 000700205 -Lua tests\ingame\wall_particles.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'wall_particles: ok|TEST FAIL' -Close -Timeout 60
-- Checks: the wall hides his chest; a wall with a line on the floor hides somebody behind that line and not somebody in
-- front of it (his own wall has none: always in front); the mask the GPU drew
-- agrees with the polygons over his whole body; PSTF_Occlusion(0) draws no mask (the toggle check).
-- Look: logs\wall_particles_{on,off}.bmp, one tick or two apart.
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) pstfTestTick = nil end
local n, id, x, y = 0, nil, nil, nil
local function hurt() PSTF_StatusFxApply(id, 25, 1, 3, 10) PSTF_GoreHit(id, 3) PSTF_GroundFx(4, id) end

function pstfTestTick()
  n = n + 1
  if n == 3 then
    id = PSTF_PartyId(0)
    x, y = PSTF_SpritePos(id)
    PSTF_CenterAt(x, y)
  elseif n == 10 or n == 24 then
    hurt()
  elseif n == 28 then
    local polys, masks, used = PSTF_Walls()
    if polys < 1 or masks < 1 or used < 1 then
      return fail(string.format('no wall mask: polygons %d masks %d used %d', polys, masks, used))
    end
    if PSTF_WallAt(x, y, x, y - 45) ~= 1 then return fail('the wall does not hide his chest') end
    -- the wall with its line at 590,635 .. 669,637
    if PSTF_WallAt(629, 620, 629, 616) ~= 1 then return fail('a wall does not hide somebody behind its line') end
    if PSTF_WallAt(629, 660, 629, 616) ~= 0 then return fail('a wall hides somebody in front of its line') end
    local hidden, wrong = 0, 0
    for dy = 0, 100, 5 do
      for dx = -20, 20, 10 do
        local h, bits = PSTF_WallAt(x, y, x + dx, y - dy)
        if bits < 0 then return fail('the mask is not up') end
        hidden = hidden + h
        if (bits > 0) ~= (h == 1) then wrong = wrong + 1 end
      end
    end
    PSTF_Note(string.format('wall_particles: %d of 105 points hidden, the mask differs at %d', hidden, wrong))
    if hidden < 40 or hidden == 105 then return fail('he should be hidden but for his head: ' .. hidden) end
    if wrong > 5 then return fail('the mask and the polygons differ at ' .. wrong .. ' points') end
    PSTF_LightShot('pst_forever/logs/wall_particles_on.bmp', 1)
    PSTF_Occlusion(0)
  elseif n == 30 then
    local _, _, used = PSTF_Walls()
    if used ~= 0 then return fail('a mask with the occlusion off') end
    PSTF_LightShot('pst_forever/logs/wall_particles_off.bmp', 1)
    PSTF_Occlusion(1)
  elseif n == 34 then
    local _, _, used = PSTF_Walls()
    if used < 1 then return fail('no mask after switching the occlusion back on') end
    PSTF_Note('wall_particles: ok')
    pstfTestTick = nil
  end
end
