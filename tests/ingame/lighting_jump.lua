-- SPDX-License-Identifier: GPL-2.0-or-later
-- Leaps and floating creatures ([lighting] shadow_jump, shadow_fall): Annah's flip attack leaves her shadow on the floor
-- and it meets her feet again when she lands; Morte's shadow stays away from him in the air and meets him when he dies.
-- Run: tools\launch.ps1 -Save 000000200 -Lua tests\ingame\lighting_jump.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'lighting_jump: ok|TEST FAIL' -Close
-- Shots (full size): pst_forever/logs/jump_{up,top}.bmp, jump_morte_{float,dead}.bmp
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) pstfTestTick = nil end
local function shot(name) PSTF_LightShot('pst_forever/logs/jump_' .. name .. '.bmp', 1) end
local n, annah, morte, seq, started = 0, -1, -1, -1, 0
local peak, leapAt, landed, shots = 0, nil, nil, {}
local killed = nil

local function find(name)
  for s = 0, 7 do
    local id = PSTF_PartyId(s)
    if id ~= -1 then
      local _, _, _, _, ref = PSTF_SpritePos(id, 1)
      if ref and Infinity_FetchString(ref):find(name, 1, true) then return id end
    end
  end
  return -1
end
local function probe(id)
  local x, y = PSTF_SpritePos(id, 1)
  return PSTF_LightFall(x, y)
end

function pstfTestTick()
  n = n + 1
  if n == 3 then
    annah, morte = find('Annah'), find('Morte')
    if annah == -1 or morte == -1 then return fail('Annah or Morte not in the party') end
    PSTF_CenterOn(annah)
  end
  if n < 40 then return end
  if not landed then  -- try the animation sequences until one leaps
    if n >= started + 45 and not leapAt then
      seq = seq + 1
      started = n
      if seq > 25 then return fail('no sequence of Annah leaps') end
      PSTF_EvalAs(annah, 'PlaySequence(' .. seq .. ')', 1)
    end
    local _, reach, lift, gap = probe(annah)
    if lift > 0 then
      if not leapAt then leapAt = n end
      if lift > peak then
        peak = lift
        PSTF_Note(string.format('lighting_jump: sequence %d: %.0f px up, shadow %.1f px from her lowest point', seq, lift, gap))
      end
      if lift >= 15 and not shots.up then shots.up = true shot('up') end
      if lift >= 40 and not shots.top then
        shots.top = true
        shot('top')
        if gap < 30 then return fail(string.format('%.0f px up, the shadow is only %.1f px away', lift, gap)) end
      end
    elseif leapAt and n > leapAt + 3 and peak >= 40 then
      PSTF_Note(string.format('lighting_jump: landed, shadow %.1f px from her lowest point', gap))
      if gap > 1.5 then return fail('landed, the shadow is off her feet') end
      landed = n
    elseif leapAt and n > leapAt + 60 then
      return fail(string.format('highest %.0f px', peak))
    end
    return
  end
  if n == landed + 30 then  -- toggle check: the same leap with shadow_jump off
    PSTF_LightSet('shadow_jump', 0)
    PSTF_EvalAs(annah, 'PlaySequence(' .. seq .. ')', 1)
  end
  if n > landed + 30 and n < landed + 75 then
    local _, _, lift = probe(annah)
    if lift > 0 then return fail('shadow_jump=0 still lifts') end
    return
  end
  if n == landed + 75 then
    PSTF_LightSet('shadow_jump', 1)
    PSTF_CenterOn(morte)
  end
  if n == landed + 90 then
    local lie, _, lift, gap = probe(morte)
    PSTF_Note(string.format('lighting_jump: Morte floats: shadow %.1f px from him', gap))
    if lie ~= 0 or lift ~= 0 or gap < 25 then return fail('Morte does not float over his shadow') end
    shot('morte_float')
    PSTF_EvalAs(morte, 'Kill(Myself)', 1)
    killed = n
  end
  if killed and n == killed + 80 then
    local lie, _, _, gap = probe(morte)
    PSTF_Note(string.format('lighting_jump: Morte dead: shadow %.1f px from him', gap))
    shot('morte_dead')
    if lie ~= 0 or gap > 12 then return fail('the shadow did not meet Morte on the floor') end
    PSTF_Note('lighting_jump: ok')
    pstfTestTick = nil
  end
end
