-- SPDX-License-Identifier: GPL-2.0-or-later
-- Ignus knocked out in a turn-based fight ([tbc] lie_down: the pose of a knock-down and a trip) stops burning while he lies there.
-- Run: tools\launch.ps1 -Save 000000990 -Lua tests\ingame\fire_knockdown.lua -Env @{PSTF_TEST_TICK='1'}
--      -Until 'fire_knockdown: ok|TEST FAIL' -Close -Timeout 90
-- Shot: pst_forever\logs\fire_knockdown.bmp. Toggle check: prefix `pstfFireOn = true` (PSTF_LightSet fire_out 0) fails it.
local n, who, hit = 0, nil, nil
local function fail(m) PSTF_Note('TEST FAIL: fire_knockdown: ' .. m) pstfTestTick = nil end
function pstfTestTick()
  n = n + 1
  if n == 3 then
    if pstfFireOn then PSTF_LightSet('fire_out', 0) end
    for s = 0, 7 do
      local id = PSTF_PartyId(s)
      if id ~= -1 then
        local _, _, _, _, ref = PSTF_SpritePos(id, 1)
        if ref and Infinity_FetchString(ref):find('Ignus', 1, true) then who = id end
      end
    end
    if not who then return fail('Ignus is not in the party') end
    PSTF_CombatMode(1)
  end
  if n == 10 then PSTF_MakeEnemyNearest() end
  if n < 12 then return end
  if n > 500 then return fail(hit and 'he burns on while he lies there' or 'no fight') end
  local fire, glows = PSTF_LightFire(who)
  if not hit then
    if PSTF_TbcCurrent() == -1 or n < 40 then return end
    if fire ~= 1 or glows ~= 1 then return fail('he does not burn before it') end
    PSTF_StatusFxApply(who, 39, 0, 0, 30)
    hit = n
  elseif fire == 0 and glows == 0 then
    PSTF_CenterOn(who)
    PSTF_LightShot('pst_forever/logs/fire_knockdown.bmp', 1)
    PSTF_Note(string.format('fire_knockdown: out after %d ticks, hit points %s', n - hit, tostring(PSTF_Stat(who, 0))))
    PSTF_Note('fire_knockdown: ok')
    pstfTestTick = nil
  end
end
