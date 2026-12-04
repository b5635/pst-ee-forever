-- SPDX-License-Identifier: GPL-2.0-or-later
-- The shadow slides into a dying body ([lighting] shadow_fall): Dak'kon dies, his shadow goes from a standing figure's
-- to a thin rim round the body, a step at a time. shadow_fall=0 on the corpse must bring the long shadow back.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\lighting_fall.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'lighting_fall: ok|TEST FAIL' -Close
-- Shots (full size): pst_forever/logs/fall_{stand,mid,down,down_off}.bmp
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) pstfTestTick = nil end
local function shot(name) PSTF_LightShot('pst_forever/logs/fall_' .. name .. '.bmp', 1) end
local n, who, x, y = 0, -1, 0, 0
local stand, last, steps, biggest, mid, down = 0, 0, 0, 0, false, nil

function pstfTestTick()
  n = n + 1
  if n == 3 then
    for s = 0, 7 do
      local id = PSTF_PartyId(s)
      if id ~= -1 then
        local _, _, _, _, ref = PSTF_SpritePos(id, 1)
        if ref and Infinity_FetchString(ref):find("Dak'kon", 1, true) then who = id end
      end
    end
    if who == -1 then return fail("Dak'kon not in the party") end
    x, y = PSTF_SpritePos(who, 1)
    PSTF_EvalAs(who, string.format('JumpToPoint([%d.%d])', math.floor(x) - 70, math.floor(y) + 50), 1)  -- clear of the others
  end
  if n < 40 then return end
  x, y = PSTF_SpritePos(who, 1)
  local lie, reach = PSTF_LightFall(x, y)
  if n == 40 then
    if lie ~= 0 or reach < 15 then return fail(string.format('standing: %.2f down, shadow reaches %.1f px', lie, reach)) end
    stand = reach
    shot('stand')
    PSTF_EvalAs(who, 'Kill(Myself)', 1)
    return
  end
  if not down then
    if lie ~= last and lie >= 0 then
      steps = steps + 1
      biggest = math.max(biggest, lie - last)
      PSTF_Note(string.format('lighting_fall: tick %d: %.2f down, shadow reaches %.1f px', n, lie, reach))
      if lie < last then return fail('the shadow came back out while he fell') end
      last = lie
    end
    if lie > 0.3 and lie < 0.9 and not mid then mid = true shot('mid') end
    if lie == 1 then down = n end
    if n > 300 then return fail(string.format('never down (%.2f)', lie)) end
    return
  end
  if n == down + 30 then
    if lie ~= 1 or reach > 7 then return fail(string.format('corpse: %.2f down, shadow reaches %.1f px', lie, reach)) end
    PSTF_Note(string.format('lighting_fall: shadow reach %.1f px standing, %.1f px dead, %d steps, largest %.2f', stand, reach, steps, biggest))
    if steps < 3 then return fail('the shadow jumped') end
    shot('down')
    PSTF_LightSet('shadow_fall', 0)
  end
  if n == down + 40 then
    shot('down_off')
    PSTF_LightSet('shadow_fall', 1)
    if lie ~= 0 or reach < 10 then return fail(string.format('shadow_fall=0: %.2f down, reach %.1f px', lie, reach)) end
    PSTF_Note('lighting_fall: ok')
    pstfTestTick = nil
  end
end
