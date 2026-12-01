-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test for gore drips: bleeding creatures drip on the floor below 75 % HP, faster toward death.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\gore_drips.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'gore_drips: ok|TEST FAIL' -Close
-- 1. Morte alone at 10 % HP: bone does not bleed, no drops.
-- 2. The Nameless One at 50 % (2 drops/s), Dak'kon at 10 % (4.4 drops/s): drops land as stains.
-- 3. PSTF_GoreDrips(0): no more drops (the toggle check).
-- 4. Healed: nobody bleeds.
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) pstfTestTick = nil end
local function name(id)
  local _, _, _, _, ref = PSTF_SpritePos(id, 1)
  return ref and Infinity_FetchString(ref) or ''
end
local n, party, morte, tno, dak = 0, {}, -1, -1, -1
local mark = 0

function pstfTestTick()
  n = n + 1
  if n == 3 then
    for s = 0, 7 do
      local id = PSTF_PartyId(s)
      if id ~= -1 then party[#party + 1] = id end
    end
    for _, id in ipairs(party) do
      local nm = name(id)
      if nm:find('Morte', 1, true) then morte = id
      elseif nm:find("Dak'kon", 1, true) then dak = id end
      PSTF_SetHp(id, 100, 100)
    end
    tno = party[1]
    if morte == -1 or dak == -1 then return fail('Morte or Dak\'kon not in the party') end
    PSTF_SetHp(morte, 10, 100)
    return
  end
  if n == 60 then
    local bleeding, drips = PSTF_GoreDrips()
    if bleeding ~= 0 or drips ~= 0 then
      return fail(string.format('Morte (bone) bleeds: bleeding %d drips %d', bleeding, drips))
    end
    PSTF_SetHp(tno, 50, 100)
    PSTF_SetHp(dak, 10, 100)
    return
  end
  if n == 210 then  -- 5 s
    local bleeding, drips = PSTF_GoreDrips()
    local _, decals = PSTF_GoreState()
    PSTF_Note(string.format('gore_drips: bleeding %d drips %d decals %d', bleeding, drips, decals))
    if bleeding ~= 2 then return fail('want 2 bleeding in view, got ' .. bleeding) end
    -- the Nameless One at 50 %: 2.0 drops/s, Dak'kon at 10 %: 4.4/s -> ~32 in 5 s
    if drips < 20 or drips > 45 then return fail('drops in 5 s: ' .. drips) end
    if decals < 15 then return fail('drops did not stain the floor (' .. decals .. ' decals)') end
    mark = drips
    PSTF_GoreDrips(0)
    return
  end
  if n == 300 then
    local _, drips = PSTF_GoreDrips()
    if drips ~= mark then return fail('drips=0 still drips') end
    PSTF_GoreDrips(1)
    for _, id in ipairs(party) do PSTF_SetHp(id, 100, 100) end
    return
  end
  if n == 330 then
    local bleeding = PSTF_GoreDrips()
    if bleeding ~= 0 then return fail('healed creatures still bleed: ' .. bleeding) end
    PSTF_Note('gore_drips: ok')
    pstfTestTick = nil
  end
end
