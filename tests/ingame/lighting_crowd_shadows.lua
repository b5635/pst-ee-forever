-- SPDX-License-Identifier: GPL-2.0-or-later
-- Crowd shadows: three party members packed so their frames overlap. Each key cut-out must come from its
-- caster's own silhouette: reading the shared coverage inside a caster's frame rect took its neighbours'
-- pixels too and drew dark rectangles in a crowd (the bug). A/B: PSTF_LightSet('crowd_coverage', 1) puts
-- the old read back; its floor shadow must be clearly darker than ours.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\lighting_crowd_shadows.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'lighting_crowd_shadows: ok|TEST FAIL' -Close
-- Shots: pst_forever/logs/crowd_shadows_{own,crowd}.bmp (python -I tools/shot_diff.py CROWD OWN).
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) pstfTestTick = nil end
local n, own = 0, -1

function pstfTestTick()
  n = n + 1
  if n == 2 then
    local a, b, c = PSTF_PartyId(0), PSTF_PartyId(1), PSTF_PartyId(2)
    if a == -1 or b == -1 or c == -1 then return fail('needs three party members') end
    local x, y = PSTF_SpritePos(a, 1)
    PSTF_EvalAs(b, string.format('JumpToPoint([%d.%d])', x - 14, y + 4), 1)
    PSTF_EvalAs(c, string.format('JumpToPoint([%d.%d])', x + 13, y + 6), 1)
    return
  end
  if n == 40 then PSTF_LightSpriteCheck() end
  if n == 46 then
    local info, cov, both, sum = PSTF_LightSpriteCheck()
    local s = PSTF_LightShadows()
    PSTF_Note(string.format('lighting_crowd_shadows: own silhouettes: floor shadow %d (sprite px %d)', sum, info))
    if sum <= 0 then return fail('no floor shadow measured (key light? ' .. tostring(s) .. ')') end
    own = sum
    PSTF_LightShot('pst_forever/logs/crowd_shadows_own.bmp')
    PSTF_LightSet('crowd_coverage', 1)
  end
  if n == 50 then PSTF_LightSpriteCheck() end
  if n == 56 then
    local _, _, _, crowd = PSTF_LightSpriteCheck()
    PSTF_LightShot('pst_forever/logs/crowd_shadows_crowd.bmp')
    PSTF_LightSet('crowd_coverage', 0)
    PSTF_Note(string.format('lighting_crowd_shadows: shared coverage (old read): floor shadow %d, own %d (%.0f %%)',
      crowd, own, 100 * own / math.max(crowd, 1)))
    if not (own < crowd * 0.95) then
      return fail(string.format('own silhouettes (%d) are not lighter than the crowd read (%d)', own, crowd))
    end
    PSTF_Note('lighting_crowd_shadows: ok')
    pstfTestTick = nil
  end
end
