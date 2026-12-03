-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test for [cinematic] floor_light: the missile spells are cast (all-spells save, night); the light under each missile
-- must be drawn in that missile's colour with 1, gray with 0 (vanilla, the toggle check) and not at all with 2 (the default).
-- Shots, a drawn frame apart: pst_forever\logs\floor_<RES>_<tick>_{tint,gray}.bmp.
--   tools\launch.ps1 -Hires -Save 000000990 -Lua tests\ingame\floor_light.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'}
--     -Until 'floor_light: ok|TEST FAIL' -Close -Timeout 300
-- -Hires: the HD floor light must follow the tint too ([hires] effects=1).
local list = {  -- RES, id, percent of r, g, b (cinematic_logic.h kFloorLights)
  {'SPWI107', 2107, 100, 72, 100},
  {'SPWI405', 2405, 55, 74, 100},
  {'SPWI410', 2410, 75, 95, 40},
  {'SPWI301', 2301, 90, 78, 100},
  {'SPWI116', 2116, 100, 80, 35},
  {'SPWI121', 2121, 45, 65, 100},
}
local all0, hid0, hidden = 0, 0, 0
local foe, f, step, t0, n0, hit, hit_n, try, who = 0x180018, 0, 1, nil, 0, nil, 0, 1, nil

local function fail(msg)
  PSTF_Note('TEST FAIL: ' .. msg)
  pstfTestTick = nil
end

function pstfTestTick()
  f = f + 1
  if f == 3 then
    if not PSTF_FloorLight then return fail('floor_light is 0') end
    local i = 0
    for v in PSTF_PartyNames():gmatch('[^,]+') do
      if v == 'Nameless' then
        who = PSTF_PartyId(i)
        for _, st in ipairs({'LEVEL', 'LEVEL2', 'LEVEL3'}) do C:Eval('ChangeStat(Myself,' .. st .. ',20,SET)', i) end
      end
      i = i + 1
    end
    if not who then return fail('no Nameless: use the all-spells save') end
    PSTF_MakeEnemy(foe)
  end
  if f < 30 then return end
  t0 = t0 or f
  local t, s = f - t0, list[step]
  if t == 0 then
    local _, _, h = PSTF_SpritePos(foe, 1)
    if not h or h <= 0 then foe = PSTF_MakeEnemyNearest() end
    PSTF_SetHp(foe, 1000, 1000)
    PSTF_SetHp(who, 200, 200)
    local x, y = PSTF_SpritePos(foe, 1)
    PSTF_EvalAs(who, string.format('JumpToPoint([%d.%d])', x - 260, y + 40), 1)
    _, n0 = PSTF_FloorLight(1)
    hit = nil
  elseif t == 2 then
    PSTF_CenterOn(foe)
  elseif t == 4 then
    PSTF_EvalAs(who, 'SpellNoDec(NearestEnemyOf(Myself),' .. s[2] .. ')', 1)
  elseif t > 4 and not hit then
    local _, n, r, g, b = PSTF_FloorLight()
    if n > n0 then
      hit = t
      local top = math.max(r, g, b)
      PSTF_Note(string.format('floor_light: %s %d,%d,%d', s[1], r, g, b))
      for i, c in ipairs({r, g, b}) do
        local want = s[2 + i] * top / 100
        if math.abs(c - want) > 14 then return fail(string.format('%s: channel %d is %d, expected %.0f', s[1], i, c, want)) end
      end
    elseif t > 260 then
      if try == 3 then return fail(s[1] .. ': no tinted floor light') end
      try, t0 = try + 1, nil
    end
  elseif hit and t >= hit + 2 and t <= hit + 13 then  -- a tick tinted, one gray, one without, one tinted ..
    local k = (t - hit) % 4
    if k == 2 then
      PSTF_LightShot(string.format('pst_forever/logs/floor_%s_%02d_tint.bmp', s[1], t - hit), 1)
      PSTF_FloorLight(0)
      _, hit_n = PSTF_FloorLight()
    elseif k == 3 then
      local _, n = PSTF_FloorLight()
      if n ~= hit_n then return fail(s[1] .. ': still tinted with the tint off') end
      PSTF_LightShot(string.format('pst_forever/logs/floor_%s_%02d_gray.bmp', s[1], t - hit - 1), 1)
      PSTF_FloorLight(2)
      all0, _, _, _, _, hid0 = PSTF_FloorLight()
    elseif k == 0 then
      local all, _, _, _, _, hid = PSTF_FloorLight()
      if all ~= all0 then return fail(s[1] .. ': a floor light was drawn with 2') end
      hidden = hidden + hid - hid0
      PSTF_FloorLight(1)
    end
  elseif hit and t == hit + 120 then
    step, t0, try = step + 1, nil, 1
    if not list[step] then
      if hidden == 0 then return fail('no floor light left out with 2') end
      PSTF_Note('floor_light: ok')
      pstfTestTick = nil
    end
  end
end
