-- SPDX-License-Identifier: GPL-2.0-or-later
-- Planescape Torment: Encounters' elementals in the lighting, and burning creatures that go out as they fall. Needs that mod.
-- Both fire elementals carry a light, glow and throw their body's shadow; air elementals throw none. Each fire elemental and
-- Ignus then dies: the light fades, the body is lit like anybody's.
-- Run: tools\launch.ps1 -Save 000000990 -Lua tests\ingame\fire_elementals.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'}
--      -Until 'fire_elementals: ok|TEST FAIL' -Close -Timeout 150
-- Toggle check: prefix `pstfFireOn = true` (PSTF_LightSet fire_out 0): they burn on when dead, the test fails.
-- Shots (full size): pst_forever\logs\fire_<name>_{on,off,dead}.bmp (off = our light and glow off)
local list = {{'XQRMFE', 'fire'}, {'XQRMMA', 'rock'}, {'XQRMAE', 'air', true}, {'XQELAS', 'airsm', true}, {'', 'ignus'}}
local n, k, p, cur, X, Y, before, out = 0, 1, -1, nil, 0, 0, {}, nil
local function fail(m) PSTF_Note('TEST FAIL: fire_elementals: ' .. m) pstfTestTick = nil end
local function shot(s) PSTF_LightShot('pst_forever/logs/fire_' .. list[k][2] .. '_' .. s .. '.bmp', 1) end
local function ids()
  local t = {}
  for id in string.gmatch(PSTF_ActorRefs(), '(%-?%d+),%-?%d+;') do t[tonumber(id)] = true end
  return t
end
local function ignus()
  for s = 0, 7 do
    local id = PSTF_PartyId(s)
    if id ~= -1 then
      local _, _, _, _, ref = PSTF_SpritePos(id, 1)
      if ref and Infinity_FetchString(ref):find('Ignus', 1, true) then return id end
    end
  end
end

function pstfTestTick()
  n = n + 1
  if n == 3 then
    local x, y = PSTF_SpritePos(PSTF_PartyId(0), 1)
    X, Y = math.floor(x - 330), math.floor(y + 90)
    if pstfFireOn then PSTF_LightSet('fire_out', 0) end
  end
  if n < 5 then return end
  p = p + 1
  local cre, name, air = list[k][1], list[k][2], list[k][3]
  PSTF_CenterAt(X, Y)
  if p == 0 then
    out = nil
    if cre == '' then
      cur = ignus()
      if not cur then return fail('Ignus is not in the party') end
      PSTF_EvalAs(cur, string.format('JumpToPoint([%d.%d])', X, Y), 1)
    else
      before = ids()
      PSTF_EvalAs(PSTF_PartyId(0), string.format('CreateCreature("%s",[%d.%d],0)', cre, X, Y), 1)
    end
  elseif p == 6 and cre ~= '' then
    cur = nil
    for id in pairs(ids()) do if not before[id] then cur = id end end
    if not cur then return fail(cre .. ' did not appear: is Planescape Torment Encounters installed?') end
    PSTF_EvalAs(cur, 'ChangeAIScript("",0)', 1)
  elseif p == 24 then
    shot('on')
    local bodies, airy = select(10, PSTF_LightShadows())
    local fire, glows = PSTF_LightFire(cur)
    PSTF_Note(string.format('fire_elementals: %s: light %.2f, glows %d, bodies that cast %d, air %d', name, fire, glows, bodies, airy))
    if air then
      if airy < 1 then return fail(name .. ' still throws a shadow') end
      if fire ~= -1 then return fail(name .. ' has a light') end
    elseif fire ~= 1 or glows ~= 1 or bodies < 1 then return fail(name .. ' does not burn as Ignus does') end
    PSTF_LightSet('hand_lights', 0)
  elseif p == 27 then
    shot('off')
    PSTF_LightSet('hand_lights', 1)
  elseif p == 30 and name == 'ignus' then
    PSTF_EvalAs(cur, 'PlayDead(60)', 1)  -- the poses of a knock-down: he falls, lies, gets up
  elseif p > 30 and p < 200 and name == 'ignus' then
    local fire, glows = PSTF_LightFire(cur)
    if not out and fire == 0 and glows == 0 then out = p shot('down') end
    if out and fire == 1 and glows == 1 then
      PSTF_Note(string.format('fire_elementals: ignus down: out after %d ticks, burns again after %d', out - 30, p - 30))
      out, p = nil, 200
    end
  elseif p == 200 and name == 'ignus' then return fail(out and 'Ignus got up without his fire' or 'Ignus burns on while he is down')
  elseif (p == 30 and name ~= 'ignus') or p == 201 then
    if air then p = 1000 PSTF_EvalAs(cur, 'DestroySelf()', 1) return end
    PSTF_EvalAs(cur, 'Kill(Myself)', 1)
    p = 300
  elseif p > 300 and p < 1000 then
    local fire, glows = PSTF_LightFire(cur)
    if not out and fire <= 0 and glows ~= 1 then out = p end
    if out and p == out + 15 then
      shot('dead')
      PSTF_Note(string.format('fire_elementals: %s dead: out after %d ticks (light %.2f, glows %d)', name, out - 300, fire, glows))
      if cre ~= '' then PSTF_EvalAs(cur, 'DestroySelf()', 1) end
      p = 1000
    elseif not out and p > 420 then return fail(string.format('%s burns on when dead (light %.2f, glows %d)', name, fire, glows)) end
  elseif p == 1010 then
    k, p = k + 1, -1
    if k > #list then PSTF_Note('fire_elementals: ok') pstfTestTick = nil end
  end
end
