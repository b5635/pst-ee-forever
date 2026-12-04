-- SPDX-License-Identifier: GPL-2.0-or-later
-- Creature shadows start at the feet ([lighting] shadow_feet): wherever a foot touches the floor the key shadow is
-- there too. Standing, then the party walking. shadow_feet=0 (hinged at the anchor) must miss clearly more.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\lighting_feet.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'lighting_feet: ok|TEST FAIL' -Close
-- Shots (full size): pst_forever/logs/feet_{stand,walk}_{on,off}.bmp
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) pstfTestTick = nil end
local n, sum = 0, {}
local steps = {
  {at = 40, key = 'stand_on', on = 1}, {at = 60, key = 'stand_off', on = 0},
  {at = 100, key = 'walk_on', on = 1}, {at = 112, key = 'walk_off', on = 0},
}

function pstfTestTick()
  n = n + 1
  if n == 84 then
    for s = 0, 5 do
      local id = PSTF_PartyId(s)
      if id ~= -1 then
        local x, y = PSTF_SpritePos(id, 1)
        PSTF_EvalAs(id, string.format('MoveToPoint([%d.%d])', math.floor(x) - 150, math.floor(y) + 60), 1)
      end
    end
  end
  for _, s in ipairs(steps) do
    if n == s.at then PSTF_LightSet('shadow_feet', s.on) end
    if n == s.at + 3 then PSTF_LightSpriteCheck() end
    if n == s.at + 7 then
      local _, _, _, _, seen, hit = PSTF_LightSpriteCheck()
      sum[s.key] = {seen, hit}
      PSTF_LightShot('pst_forever/logs/feet_' .. s.key .. '.bmp', 1)
      PSTF_Note(string.format('lighting_feet: %s: shadow at %d of %d foot points', s.key, hit, seen))
    end
  end
  if n < 124 then return end
  PSTF_LightSet('shadow_feet', 1)
  for _, w in ipairs({'stand', 'walk'}) do
    local on, off = sum[w .. '_on'], sum[w .. '_off']
    if on[1] < 20 or off[1] < 20 then return fail(w .. ': too few feet in view') end
    local a, b = on[2] / on[1], off[2] / off[1]
    if a < 0.9 then return fail(string.format('%s: only %.0f %% of the feet have their shadow', w, 100 * a)) end
    if b > a - 0.1 then return fail(string.format('%s: the old shadow reaches %.0f %%, ours %.0f %%', w, 100 * b, 100 * a)) end
  end
  PSTF_Note('lighting_feet: ok')
  pstfTestTick = nil
end
