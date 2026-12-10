-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test: at night Ignus' own glow throws the party's shadows away from him ([lighting] point_shadows;
-- his light is `noshadow` in vfxlight.tsv: his own flames never block it, the others do).
-- Two party members jump beside him (right, and down-left); his light must draw their cut-out shadows, and
-- point_shadows=0 none (the toggle check). Save 990 is at night (hour 1) with Ignus in the party.
-- Run: tools\launch.ps1 -Save 000000990 -Lua tests\ingame\lighting_ignus_shadows.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'lighting_ignus_shadows: ok|TEST FAIL' -Close
-- Shots: pst_forever/logs/ignus_shadows_{on,off}.bmp (python -I tools/shot_diff.py OFF ON --out DIFF.png). Prefix pstfFullShot = 1: full size.
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) pstfTestTick = nil end
local function name(id)
  local _, _, _, _, ref = PSTF_SpritePos(id, 1)
  return ref and Infinity_FetchString(ref) or tostring(id)
end
local n, ignus, others, casts, lights = 0, -1, {}, 0, 0

function pstfTestTick()
  n = n + 1
  if n == 2 then
    for s = 0, 7 do
      local id = PSTF_PartyId(s)
      if id ~= -1 then
        if name(id):find('Ignus') then ignus = id elseif #others < 2 then others[#others + 1] = id end
      end
    end
    if ignus == -1 or #others < 2 then return fail('needs Ignus and two more in the party') end
    local x, y = PSTF_SpritePos(ignus, 1)
    PSTF_EvalAs(others[1], string.format('JumpToPoint([%d.%d])', x + 80, y + 10), 1)
    PSTF_EvalAs(others[2], string.format('JumpToPoint([%d.%d])', x - 60, y + 50), 1)
    return
  end
  if n == 12 then
    local x, y = PSTF_SpritePos(ignus, 1)
    C:Eval(string.format('MoveViewPoint([%d.%d],INSTANT)', x, y))
  end
  if n < 30 then return end
  if n <= 40 then
    local _, _, _, _, _, _, _, pl, pc = PSTF_LightShadows()
    lights = math.max(lights, pl or 0)
    casts = math.max(casts, pc or 0)
  end
  if n == 40 then PSTF_LightShot('pst_forever/logs/ignus_shadows_on.bmp', pstfFullShot) PSTF_LightSet('point_shadows', 0) end
  if n == 44 then
    local _, _, _, _, _, _, _, pl = PSTF_LightShadows()
    PSTF_LightShot('pst_forever/logs/ignus_shadows_off.bmp', pstfFullShot)
    PSTF_LightSet('point_shadows', 1)
    local _, _, tod = PSTF_LightGlobal()
    PSTF_Note(string.format('lighting_ignus_shadows: lights with creature shadows %d, shadows %d; off: %d (tod %s)',
      lights, casts, pl or -1, tostring(tod)))
    if casts < 2 then return fail('Ignus throws no shadows of the two beside him') end
    if (pl or 0) ~= 0 then return fail('point_shadows=0 still draws them') end
    PSTF_Note('lighting_ignus_shadows: ok')
    pstfTestTick = nil
  end
end
