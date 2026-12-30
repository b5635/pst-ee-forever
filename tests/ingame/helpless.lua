-- SPDX-License-Identifier: GPL-2.0-or-later
-- An unconscious foe in a fight: it lies down ([tbc] lie_down), every hit on it is sure (the engine does not roll), the attack
-- die lies still and says "Guaranteed hit / due to helplessness", the cursor says 100%, and it gets up when it wakes.
-- Run: tools\with_ini.ps1 -Set 'tbc.dice_panel=1' -Run { tools\launch.ps1 -Save 000000126 -Lua tests\ingame\helpless.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1';
--      PSTF_SHOT_DIR='<dir>'; PSTF_SHOT_EVERY_MS='400'} -Until 'helpless: ok|TEST FAIL' -Close -Timeout 400 }
-- Shots: pst_forever/logs/helpless_{lie,up}.bmp, the die box in PSTF_SHOT_DIR.
local function fail(msg) PSTF_Note('TEST FAIL: helpless: ' .. msg) pstfTestTick = nil end
local n, foe, sure, chance, lay, woke = 0, -1, 0, nil, nil, nil
local spins0, pose0
local function die() return PSTF_AttackDie():match('^(%a+) %-?%d+ %-?%d+ %a+ %d [%d%.]+ (%d+)') end
function pstfTestTick()
  n = n + 1
  if n == 20 then
    foe = PSTF_MakeEnemyNearest()
    if foe == -1 then return fail('no creature to fight') end
    PSTF_SetHp(foe, 2000, 2000)
    PSTF_StatusFxApply(foe, 39, 0, 0, 25)  -- five of its turns
    return
  end
  if n < 40 or foe == -1 then return end
  if n == 40 then local _, s = die() spins0 = tonumber(s) end
  local pose = PSTF_Pose(foe)
  local asleep = PSTF_HasEffect(foe, 39, 1) >= 0
  if asleep and pose == 2 and not lay then
    lay = n
    PSTF_Note('helpless: the foe lies on the ground')
    PSTF_LightShot('pst_forever/logs/helpless_lie.bmp')
  end
  if asleep and lay then
    if pose ~= 2 then return fail('asleep but not lying: pose ' .. tostring(pose)) end
    local phase, spins = die()
    if tonumber(spins) > spins0 then return fail('the die spun at a helpless target') end
    if pstfTbc.dice and pstfTbc.dlanded then
      if pstfTbc.dsum ~= 'Guaranteed hit' or pstfTbc.dresult ~= 'due to helplessness' then
        return fail('die box: ' .. tostring(pstfTbc.dsum) .. ' / ' .. tostring(pstfTbc.dresult))
      end
      sure = sure + 1
    end
    local x, y = PSTF_SpritePos(foe, 1)
    PSTF_HoverAt(math.floor(x), math.floor(y))
    if pstfHov.on and pstfHov.foe and pstfHov.aim then
      chance = pstfHov.chance
      if chance ~= 100 then return fail('chance to hit a helpless foe: ' .. chance) end
    end
  end
  if lay and not asleep and not woke then
    woke = n
    PSTF_HoverAt(-1, -1)
    PSTF_Note('helpless: it wakes; box shown ' .. sure .. ' frames, chance ' .. tostring(chance))
    if sure == 0 then return fail('the box never said "Guaranteed hit"') end
    if chance ~= 100 then return fail('no chance at the cursor') end
  end
  if woke and n == woke + 90 then
    if PSTF_Pose(foe) ~= 0 then return fail('awake but not up: pose ' .. tostring(PSTF_Pose(foe))) end
    PSTF_LightShot('pst_forever/logs/helpless_up.bmp')
    PSTF_Note('helpless: ok')
    pstfTestTick = nil
  end
  if n > 9000 then return fail('lay ' .. tostring(lay) .. ' woke ' .. tostring(woke) .. ' sure ' .. sure) end
end
