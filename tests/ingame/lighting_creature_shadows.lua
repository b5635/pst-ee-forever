-- SPDX-License-Identifier: GPL-2.0-or-later
-- Look test: a creature standing in another's key shadow gets darker ([lighting] creature_shadows, off by
-- default: the test turns it on).
-- The second party member jumps 36 px to the shadow side of the Nameless One (the Hive's key light comes
-- from the left: shadows fall right); shots with the toggle on and off for a pixel diff.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\lighting_creature_shadows.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'lighting_creature_shadows: ok|TEST FAIL' -Close
-- Shots: pst_forever/logs/creature_shadows_{on,off}.bmp (python -I tools/shot_diff.py OFF ON).
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) pstfTestTick = nil end
local n, a, b = 0, -1, -1

function pstfTestTick()
  n = n + 1
  if n == 2 then
    a, b = PSTF_PartyId(0), PSTF_PartyId(1)
    if a == -1 or b == -1 then return fail('needs two party members') end
    PSTF_LightSet('creature_shadows', 1)
    local x, y = PSTF_SpritePos(a, 1)
    PSTF_EvalAs(b, string.format('JumpToPoint([%d.%d])', x + 36, y + 6), 1)
    return
  end
  if n == 30 then PSTF_LightShot('pst_forever/logs/creature_shadows_on.bmp') PSTF_LightSet('creature_shadows', 0) end
  if n == 34 then
    PSTF_LightShot('pst_forever/logs/creature_shadows_off.bmp')
    local ax, ay = PSTF_SpritePos(a, 1)
    local bx, by = PSTF_SpritePos(b, 1)
    PSTF_Note(string.format('lighting_creature_shadows: caster at %d,%d, the other at %d,%d', ax, ay, bx, by))
    PSTF_Note('lighting_creature_shadows: ok')
    pstfTestTick = nil
  end
end
