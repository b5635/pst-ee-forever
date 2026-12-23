-- SPDX-License-Identifier: GPL-2.0-or-later
-- A burning creature behind a wall or under an arch does not light the side of it we see ([lighting] wall_block,
-- engine/walls.h WallShade). The save has Ignus under the ribs in AR0400, at night.
-- Run: tools\launch.ps1 -Save 000700207 -Lua tests\ingame\wall_light.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'wall_light: ok|TEST FAIL' -Close -Timeout 90
-- Checks: his light is behind a wall and all of it is kept off; the mask the GPU drew lies where the polygons are; wall_block 0 = no wall blocks (the toggle check).
-- Look: logs\wall_light_{on,off,buffer_on,buffer_off}.bmp
local function fail(msg) PSTF_LightSet('wall_block', 1) PSTF_LightDebug(0) PSTF_Note('TEST FAIL: ' .. msg) pstfTestTick = nil end
local function shot(name) PSTF_LightShot('pst_forever/logs/wall_light_' .. name .. '.bmp', 1) end
local n = 0
function pstfTestTick()
  n = n + 1
  if n == 20 then
    local lights, share = PSTF_LightWalls()
    if lights < 1 then return fail('no light is behind a wall') end
    if share < 0.99 then return fail('the wall lets light through: ' .. share) end
    local x, y = PSTF_SpritePos(PSTF_FindActor('Ignus'))
    local hidden, wrong = 0, 0
    for dy = -40, 200, 20 do
      for dx = -100, 40, 20 do
        local h, bits = PSTF_WallAt(x, y, x + dx, y - dy)
        if bits >= 0 then
          hidden = hidden + h
          if (bits > 0) ~= (h == 1) then wrong = wrong + 1 end
        end
      end
    end
    PSTF_Note(string.format('wall_light: %d of 104 points on a wall, the mask differs at %d', hidden, wrong))
    if hidden < 15 then return fail('the ribs are not over him: ' .. hidden) end
    if wrong > 5 then return fail('the mask and the polygons differ at ' .. wrong .. ' points') end
    shot('on')
    PSTF_LightDebug(1)
  elseif n == 24 then
    shot('buffer_on')
    PSTF_LightSet('wall_block', 0)
  elseif n == 28 then
    local lights = PSTF_LightWalls()
    if lights ~= 0 then return fail('walls block with the switch off') end
    shot('buffer_off')
    PSTF_LightDebug(0)
  elseif n == 32 then
    shot('off')
    PSTF_LightSet('wall_block', 1)
  elseif n == 36 then
    PSTF_Note('wall_light: ok')
    pstfTestTick = nil
  end
end
