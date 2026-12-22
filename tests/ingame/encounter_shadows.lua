-- SPDX-License-Identifier: GPL-2.0-or-later
-- Issue #5: creatures of the Planescape Torment Encounters mod had no shadows. The engine draws a BG2/IWD body as
-- several cells in one blit (the body twice, the weapon on its own); the sprite buffer only took blits of one cell.
-- Needs that mod installed. Each creature is spawned away from the party (Ignus' light fills shadows) and must be in the
-- lighting's creature list, with its weapon as a layer where it has one. The shots show the shadow itself.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\encounter_shadows.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'}
--      -Until 'encounter_shadows: ok|TEST FAIL' -Close
-- Shots: pst_forever/logs/xq_<CRE>.bmp and xq_<CRE>_off.bmp (our shadows off).
local STEP = 34
local list = {  -- CRE, the prefix of its BAMs, weapon layers
  {'THUGV1', 'D', 0}, {'XQSKM', 'MSKT', 1}, {'XQSKW', 'MSKA', 1}, {'XQSKF', 'MSKB', 0}, {'XQOROG', 'MNO1', 0},
  {'XQOROE', 'MNO2', 0}, {'XQOROC', 'MNO3', 0}, {'XQPLAB', 'MANI', 0}, {'XQPLAG', 'MAN3', 0}, {'XQYUAN', 'MYU1', 1},
  {'XQYUAE', 'MYU2', 1}, {'XQELES', 'MEAS', 0}, {'XQELAS', 'MAIS', 0},
}
local n, cur, X, Y, before = 0, nil, 0, 0, {}
local function fail(msg) PSTF_Note('TEST FAIL: encounter_shadows: ' .. msg) pstfTestTick = nil end
local function ids()
  local t = {}
  for id in string.gmatch(PSTF_ActorRefs(), '(%-?%d+),%-?%d+;') do t[tonumber(id)] = true end
  return t
end
local function shadows(on)
  for _, k in ipairs({'key_shadows', 'point_shadows', 'contact_shadows'}) do PSTF_LightSet(k, on) end
end

function pstfTestTick()
  n = n + 1
  local tno = PSTF_PartyId(0)
  if n == 3 then
    local x, y = PSTF_SpritePos(tno, 1)
    X, Y = math.floor(x - 330), math.floor(y + 90)
  end
  if n < 5 then return end
  local k, p = math.floor((n - 5) / STEP) + 1, (n - 5) % STEP
  if k > #list then
    PSTF_Note('encounter_shadows: ok (' .. #list .. ' creatures)')
    pstfTestTick = nil
    return
  end
  local cre, prefix, weapon = list[k][1], list[k][2], list[k][3]
  PSTF_CenterAt(X, Y)
  if p == 0 then
    before = ids()
    PSTF_EvalAs(tno, string.format('CreateCreature("%s",[%d.%d],0)', cre, X, Y), 1)
  elseif p == 6 then
    cur = nil
    for id in pairs(ids()) do if not before[id] then cur = id end end
    if not cur then return fail(cre .. ' did not appear: is Planescape Torment Encounters installed?') end
    PSTF_EvalAs(cur, 'ChangeAIScript("",0)', 1)
  elseif p == 20 then
    local bodies, layers = PSTF_LightCreatures(prefix)
    PSTF_Note(string.format('encounter_shadows: %s (%s): %d bodies, %d weapon layers', cre, prefix, bodies, layers))
    PSTF_LightShot('pst_forever/logs/xq_' .. cre .. '.bmp')
    if bodies < 1 then return fail(cre .. ' is drawn but not in the lighting: no shadow') end
    if layers < weapon then return fail(cre .. ': its weapon is no layer') end
  elseif p == 22 then shadows(0)
  elseif p == 25 then PSTF_LightShot('pst_forever/logs/xq_' .. cre .. '_off.bmp')
  elseif p == 27 then shadows(1)
  elseif p == 28 then PSTF_EvalAs(cur, 'DestroySelf()', 1)
  end
end
