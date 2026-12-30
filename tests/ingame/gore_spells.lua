-- SPDX-License-Identifier: GPL-2.0-or-later
-- A spell bleeds by its damage, a weapon's critical still as a critical. Grace (level 14) casts Spiritual Hammer at a Hive thug,
-- first the old way (PSTF_GoreSpells(0): every blow a critical), then the new one; then the Nameless One hits it with every
-- swing a critical (op 301) until one is drawn. Real time: the spell and the swings are the engine's own.
-- tools\launch.ps1 -Save 000000990 -Lua tests\ingame\gore_spells.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'}
--   -Until 'gore_spells: ok|TEST FAIL' -Close -Timeout 200
-- Shots: pst_forever/logs/gore_spells_{old,new}.bmp
local f, grace, hero, foe, step, at = 0, nil, nil, 0x180018, 1, 60
local c0, s0, d0, old, last, still = 0, 0, 0, nil, 0, 0
local function fail(m) PSTF_Note('TEST FAIL: ' .. m) pstfTestTick = nil end
function pstfTestTick()
  f = f + 1
  if f == 3 then
    local i = 0
    for v in PSTF_PartyNames():gmatch('[^,]+') do
      if v == 'Grace' then grace = PSTF_PartyId(i) end
      i = i + 1
    end
    hero = PSTF_PartyId(0)
    if not grace then return fail('no Grace: use the all-spells save') end
    PSTF_GoreDrips(0)
    PSTF_MakeEnemy(foe)
    PSTF_StatusFxApply(foe, 109, 0, 2, 60)
    local x, y = PSTF_SpritePos(foe, 1)
    PSTF_EvalAs(grace, string.format('JumpToPoint([%d.%d])', x - 110, y + 30), 1)
    return
  end
  if f < at or not grace then return end
  local t = f - at
  if step <= 2 then
    if t == 0 then
      PSTF_SetHp(foe, 1000, 1000)
      PSTF_GoreSpells(step - 1)
      _, s0, c0, d0 = PSTF_GoreSpells()
      last, still = d0, 0
      PSTF_StatusFxApply(foe, 109, 0, 2, 60)  -- held: it neither walks off nor disturbs the cast
      return
    end
    if t % 150 == 15 and last == d0 then PSTF_EvalAs(grace, 'SpellNoDec(NearestEnemyOf(Myself),1204)', 1) end
    if t % 10 ~= 0 then return end
    local _, s, c, d = PSTF_GoreSpells()
    if d ~= last or d == d0 then last, still = d, 0 else still = still + 1 end
    if t > 900 then return fail('the hammer never drew blood') end
    if still < 6 then return end
    PSTF_LightShot('pst_forever/logs/gore_spells_' .. (step == 1 and 'old' or 'new') .. '.bmp')
    PSTF_Note(string.format('gore_spells: %s: criticals %d, spell hits %d, drops %d', step == 1 and 'old' or 'new', c - c0, s - s0, d - d0))
    if step == 1 then
      if c == c0 then return fail('the old way drew no critical: the condition was not reached') end
    else
      if c ~= c0 then return fail('the hammer still bleeds as a critical') end
      if s == s0 then return fail('no spell hit seen') end
    end
    PSTF_EvalAs(grace, 'NoAction()', 1)
    step, at = step + 1, f + 300  -- a hammer still on its way lands before the next step counts
  else
    if t == 0 then
      PSTF_SetHp(foe, 1000, 1000)
      _, s0, c0 = PSTF_GoreSpells()
      local x, y = PSTF_SpritePos(foe, 1)
      PSTF_EvalAs(hero, string.format('JumpToPoint([%d.%d])', x + 30, y + 20), 1)
      PSTF_StatusFxApply(hero, 301, 20, 0, 600)
    elseif t % 90 == 10 then
      PSTF_EvalAs(hero, 'Attack(NearestEnemyOf(Myself))', 1)
    end
    local _, s, c = PSTF_GoreSpells()
    if s ~= s0 then return fail('a weapon hit was taken for a spell') end
    if c > c0 then
      PSTF_Note('gore_spells: weapon critical drawn')
      PSTF_Note('gore_spells: ok')
      pstfTestTick = nil
    elseif t > 3000 then return fail('no weapon critical') end
  end
end
