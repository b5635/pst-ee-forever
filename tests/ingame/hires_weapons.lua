-- SPDX-License-Identifier: GPL-2.0-or-later
-- HD bodies with a weapon of their own BAM (creatures of the Planescape Torment Encounters mod, which must be installed with
-- its HD creatures): both pictures must be drawn in HD, as one. Before, only the body was: it covered the weapon.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\hires_weapons.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'}
--      -Until 'hires_weapons: ok|TEST FAIL' -Close
-- Shots: pst_forever/logs/hdw_<CRE>_<hd|old|sd>.bmp (old = PSTF_HiresLayers(0), the toggle check; sd = the game's own art).
local list = {{'XQSKM', 'MSKT'}, {'XQSKW', 'MSKA'}, {'XQYUAN', 'MYU1'}, {'XQYUAE', 'MYU2'}}
local n, cur, X, Y, before, last = 0, nil, 0, 0, {}, 0
local function fail(msg) PSTF_Note('TEST FAIL: hires_weapons: ' .. msg) pstfTestTick = nil end
local function ids()
  local t = {}
  for id in string.gmatch(PSTF_ActorRefs(), '(%-?%d+),%-?%d+;') do t[tonumber(id)] = true end
  return t
end
local function shot(c, what) PSTF_LightShot('pst_forever/logs/hdw_' .. c .. '_' .. what .. '.bmp', 1) end

function pstfTestTick()
  n = n + 1
  local tno = PSTF_PartyId(0)
  if n == 3 then
    local x, y = PSTF_SpritePos(tno, 1)
    X, Y = math.floor(x - 330), math.floor(y + 90)
  end
  if n < 5 then return end
  local k, p = math.floor((n - 5) / 60) + 1, (n - 5) % 60
  if k > #list then PSTF_Note('hires_weapons: ok') pstfTestTick = nil return end
  local c, prefix = list[k][1], list[k][2]
  PSTF_CenterAt(X, Y)
  if p == 0 then
    before = ids()
    PSTF_EvalAs(tno, string.format('CreateCreature("%s",[%d.%d],0)', c, X, Y), 1)
  elseif p == 6 then
    cur = nil
    for id in pairs(ids()) do if not before[id] then cur = id end end
    if not cur then return fail(c .. ' did not appear: is Planescape Torment Encounters installed?') end
    PSTF_EvalAs(cur, 'ChangeAIScript("",0)', 1)
  elseif p == 20 then
    local _, _, draws = PSTF_HiresLayers()
    last = draws
  elseif p == 30 then
    local _, _, draws, engine = PSTF_HiresLayers()
    if draws <= last then return fail(c .. ': its weapon is not drawn in HD') end
    if engine > 0 then return fail(c .. ': a weapon without an HD picture') end
    local weapon = false  -- MSKTSSC: the weapon's files have a letter more than the body's
    for res in string.gmatch(PSTF_HiresDrawn(prefix), '(%w+)=') do if string.match(res, '^' .. prefix .. '[ASMC]S[CD]E?$') then weapon = true end end
    if not weapon then return fail(c .. ': no weapon file drawn') end
    shot(c, 'hd')
  elseif p == 32 then PSTF_HiresLayers(0)
  elseif p == 34 then shot(c, 'old')
    local _, _, draws = PSTF_HiresLayers()
    last = draws
  elseif p == 38 then
    local _, _, draws = PSTF_HiresLayers()
    if draws ~= last then return fail('the switch does nothing') end
    PSTF_HiresSprites(0)
  elseif p == 40 then shot(c, 'sd')
  elseif p == 42 then PSTF_HiresSprites(1) PSTF_HiresLayers(1)
  elseif p == 44 then PSTF_EvalAs(cur, 'DestroySelf()', 1)
  end
end
