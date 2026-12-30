-- SPDX-License-Identifier: GPL-2.0-or-later
-- Look test: Block's shield of light and the halo of the paralysis glow stay behind the wall their creature is behind (the
-- save of wall_particles.lua: only the top of the Nameless One's head is in sight).
-- tools\launch.ps1 -Save 000700205 -Lua tests\ingame\wall_glow.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'}
--   -Until 'wall_glow: ok|TEST FAIL' -Close -Timeout 60      Shots logs\wall_glow_{on,off}.bmp (off = PSTF_Occlusion(0), the old look)
local n, id = 0
function pstfTestTick()
  n = n + 1
  if n == 3 then
    id = PSTF_PartyId(0)
    PSTF_CenterAt(PSTF_SpritePos(id))
    PSTF_StatusFxApply(id, 109, 0, 2, 60)
  elseif n == 30 then PSTF_GroundFx(5, id)
  elseif n == 36 then
    local _, _, used = PSTF_Walls()
    local _, held = PSTF_StatusFxPulse()
    PSTF_LightShot('pst_forever/logs/wall_glow_on.bmp', 1)
    PSTF_Occlusion(0)
    if used < 1 or held ~= 1 then PSTF_Note('TEST FAIL: walls used ' .. used .. ', held ' .. held) pstfTestTick = nil end
  elseif n == 38 then
    PSTF_LightShot('pst_forever/logs/wall_glow_off.bmp', 1)
    PSTF_Occlusion(1)
    PSTF_Note('wall_glow: ok')
    pstfTestTick = nil
  end
end
