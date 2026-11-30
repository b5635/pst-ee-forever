-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test for gore wounds: bleeding creatures get bloodier as their HP falls and drip below 60 %.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\gore_wounds.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'; PSTF_SHOT_DIR='<dir>'; PSTF_SHOT_EVERY_MS='1000'}
--      -Until 'gore_wounds: ok|TEST FAIL' -Close
-- 1. Morte alone at 10 % HP: bone does not bleed, no overlay, no drips.
-- 2. The Nameless One at 50 % (bloody, slow drips), Dak'kon at 10 % (soaked, fast drips): overlay drawn for
--    both, drops land as stains.
--    Every world pass draws the blood on both (no pass without it = no flicker; log 'wound overlay missed').
-- 3. PSTF_GoreWounds(0): no more overlay draws or drops (the toggle check).
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) pstfTestTick = nil end
local function name(id)
  local _, _, _, _, ref = PSTF_SpritePos(id, 1)
  return ref and Infinity_FetchString(ref) or ''
end
local n, party, morte, tno, dak = 0, {}, -1, -1, -1
local mark = {}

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
    local wounded, draws, frames, drips = PSTF_GoreWounds()
    if wounded ~= 0 or draws ~= 0 or drips ~= 0 then
      return fail(string.format('Morte (bone) bleeds: wounded %d draws %d drips %d', wounded, draws, drips))
    end
    PSTF_SetHp(tno, 50, 100)
    PSTF_SetHp(dak, 10, 100)
    return
  end
  if n == 210 then  -- 5 s
    local wounded, draws, frames, drips, _, _, drawn, checked, missed = PSTF_GoreWounds()
    local _, decals = PSTF_GoreState()
    PSTF_Note(string.format('gore_wounds: wounded %d draws %d frames %d drips %d decals %d, passes checked %d missed %d',
      wounded, draws, frames, drips, decals, checked, missed))
    if wounded ~= 2 then return fail('want 2 wounded in view, got ' .. wounded) end
    if checked < 100 then return fail('overlay audit saw only ' .. checked .. ' creature draws') end
    if missed > 0 then return fail(missed .. ' of ' .. checked .. ' wounded creature draws had no blood (flicker)') end
    if drawn ~= 2 then return fail('overlay drawn on ' .. drawn .. ' of 2 creatures in the last frame') end
    -- Dak'kon at 10 %: 2.85 drops/s, the Nameless One at 50 %: 0.75/s -> ~18 in 5 s
    if drips < 10 or drips > 30 then return fail('drops in 5 s: ' .. drips) end
    if decals < 8 then return fail('drops did not stain the floor (' .. decals .. ' decals)') end
    mark = {draws, drips}
    PSTF_GoreWounds(0)
    return
  end
  if n == 300 then
    local _, draws, _, drips = PSTF_GoreWounds()
    if draws ~= mark[1] or drips ~= mark[2] then return fail('wounds=0 still draws or drips') end
    PSTF_GoreWounds(1)
    for _, id in ipairs(party) do PSTF_SetHp(id, 100, 100) end
    return
  end
  if n == 330 then
    local wounded = PSTF_GoreWounds()
    if wounded ~= 0 then return fail('healed creatures still bloody: ' .. wounded) end
    PSTF_Note('gore_wounds: ok')
    pstfTestTick = nil
  end
end
