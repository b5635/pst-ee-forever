-- SPDX-License-Identifier: GPL-2.0-or-later
-- Ignus casts his body's shadow, not his flames' ([lighting] shadow_burning, data/shadowbody). He stands, casts, walks and
-- dies; the shadow must be there all the way and slide into the corpse. shadow_burning=0 = no shadow (the toggle check).
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\lighting_ignus_body.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'lighting_ignus_body: ok|TEST FAIL' -Close
-- Save 126 is by day, 000000990 at night. Shots (full size): pst_forever/logs/ignus_body_{off,on,walk,spell,die,dead}.bmp
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) pstfTestTick = nil end
local function shot(name) PSTF_LightShot('pst_forever/logs/ignus_body_' .. name .. '.bmp', 1) end
local function bodies() return (select(10, PSTF_LightShadows())) end  -- burning bodies that cast last frame
local n, who, x, y, seen, missed, down, looked = 0, -1, 0, 0, 0, 0, nil, 0

function pstfTestTick()
  n = n + 1
  if n == 3 then
    for s = 0, 7 do
      local id = PSTF_PartyId(s)
      if id ~= -1 then
        local _, _, _, _, ref = PSTF_SpritePos(id, 1)
        if ref and Infinity_FetchString(ref):find('Ignus', 1, true) then who = id end
      end
    end
    if who == -1 then return fail('Ignus not in the party') end
    x, y = PSTF_SpritePos(who, 1)
    x, y = math.floor(x) + 100, math.floor(y) + 60  -- clear of the others
    PSTF_EvalAs(who, string.format('JumpToPoint([%d.%d])', x, y), 1)
  end
  if n == 12 then C:Eval(string.format('MoveViewPoint([%d.%d],INSTANT)', x, y)) end
  if n < 40 then return end
  if n == 40 then PSTF_LightSet('shadow_burning', 0) end
  if n == 44 then
    shot('off')
    if bodies() ~= 0 then return fail('shadow_burning=0 still casts') end
    PSTF_LightSet('shadow_burning', 1)
  end
  if n < 48 then return end
  if not down or n < down + 30 then
    seen = seen + 1
    local fire, glows = PSTF_LightFire(who)  -- out = he casts as anybody does, not as the body in his flames
    if glows == 1 and bodies() ~= 1 then missed = missed + 1 end
  end
  if n == 48 then
    shot('on')
    if pstfStrengths then  -- look only: {0, 40, ..} percent -> ignus_body_sNNN.bmp
      local i = math.floor(looked / 4) + 1
      if looked % 4 == 0 and i > 1 then shot(string.format('s%03d', pstfStrengths[i - 1])) end
      if looked % 4 == 0 and pstfStrengths[i] then PSTF_LightSet('shadow_burning_strength', pstfStrengths[i]) end
      looked = looked + 1
      if pstfStrengths[i] then n = 47 return end
    end
    PSTF_EvalAs(who, string.format('MoveToPoint([%d.%d])', x + 130, y + 30), 1)
  end
  if n == 62 then shot('walk') end
  if n == 130 then PSTF_EvalAs(who, 'SpellNoDec(Myself,2101)', 1) end
  if n == 145 then shot('spell') end
  if n == 220 then PSTF_EvalAs(who, 'Kill(Myself)', 1) end
  if n < 220 then return end
  x, y = PSTF_SpritePos(who, 1)
  local lie, reach = PSTF_LightFall(x, y)
  if not down then
    if lie > 0.3 and lie < 0.9 then shot('die') end
    if lie == 1 then down = n end
    if n > 500 then return fail(string.format('never down (%.2f)', lie)) end
  elseif n == down + 30 then
    shot('dead')
    PSTF_Note(string.format('lighting_ignus_body: %d frames, %d without his shadow; dead: reach %.1f px', seen, missed, reach))
    if missed > 2 then return fail('his shadow drops out') end
    if PSTF_LightFire(who) > 0 then return fail('dead and still burning') end
    if reach > 7 then return fail('the corpse still throws a standing shadow') end
    PSTF_Note('lighting_ignus_body: ok')
    pstfTestTick = nil
  end
end
