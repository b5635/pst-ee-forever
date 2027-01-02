-- SPDX-License-Identifier: GPL-2.0-or-later
-- HD creature sprite of a self-lit creature: Ignus (lighting's emit 1|8, vfxlight.tsv glow=????IGYB) must be drawn
-- from his .HDS picture with lighting on, not only the engine's. Regression (2026-01-01): the body replacement
-- skipped every blit whose emit had bit 1, so Ignus kept the original sprite while every other creature was HD,
-- and his unlit whole-body cover was made from the engine's quad instead of his HD picture.
-- The condition the test needs is Ignus drawn self-lit (PSTF_LightFire second value 1) while in view; with
-- lighting's debug "off" the old code drew his HD picture already (the A/B).
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\hires_ignus.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'hires_ignus: ok|TEST FAIL' -Close
-- Shot (full size): pst_forever/logs/ignus_hires.bmp
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) pstfTestTick = nil end
local function drawn()
  local v = 0
  for c in string.gmatch(PSTF_HiresDrawn('CSTDIGYB'), '=(%d+)') do v = tonumber(c) end
  return v
end
local n, ignus, lit, first, last = 0, -1, 0, 0, 0

function pstfTestTick()
  n = n + 1
  if n == 2 then
    for s = 0, 7 do
      local id = PSTF_PartyId(s)
      if id ~= -1 then
        local _, _, _, _, ref = PSTF_SpritePos(id, 1)
        if ref and Infinity_FetchString(ref):find('Ignus', 1, true) then ignus = id end
      end
    end
    if ignus == -1 then return fail('Ignus not in the party') end
  end
  if n == 12 then
    local x, y = PSTF_SpritePos(ignus, 1)
    x, y = math.floor(x) + 100, math.floor(y) + 60  -- clear of the others, as lighting_ignus_body.lua
    PSTF_EvalAs(ignus, string.format('JumpToPoint([%d.%d])', x, y), 1)
    C:Eval(string.format('MoveViewPoint([%d.%d],INSTANT)', x, y))
  end
  if n >= 40 and n < 120 then
    local _, self = PSTF_LightFire(ignus)
    if self == 1 then lit = lit + 1 end
    if n == 60 then first = drawn() end
    if n == 118 then last = drawn() end
    if n == 110 then PSTF_LightShot('pst_forever/logs/ignus_hires.bmp', 1) end
    return
  end
  if n < 120 then return end
  if lit < 20 then return fail('Ignus was not drawn self-lit in view (' .. lit .. ' frames)') end
  if last == 0 then return fail('Ignus drew no HD sprite while self-lit') end
  if last <= first then return fail('Ignus HD draws did not grow (' .. first .. ' -> ' .. last .. ')') end
  PSTF_Note(string.format('hires_ignus: %d self-lit frames, CSTDIGYB %d -> %d draws', lit, first, last))
  PSTF_Note('hires_ignus: ok')
  pstfTestTick = nil
end
