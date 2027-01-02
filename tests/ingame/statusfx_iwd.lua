-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test for the Icewind Dale damage-hit visuals (statusfx.damage_iwd, default on) and the switch
-- back to PST Forever's particles: the DMGTYPES rows are Icewind's, a fire hit starts the engine effect and
-- its sound and still throws the hit light; off, the rows are the game's again and a hit starts particles.
-- Then Icewind acid: its own row, effect, sound, light and (with [hires] effects) its HD frame.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\statusfx_iwd.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'statusfx_iwd: ok|TEST FAIL' -Close -Timeout 240
local function fail(msg)
  if PSTF_OptSet then PSTF_OptSet('statusfx.damage_iwd', 1) end
  PSTF_Note('TEST FAIL: ' .. msg)
  pstfTestTick = nil
end
local function iwd()
  local style, hits, sounds, f1, f2, e1, e2, _a, _m, _g, _d, c1, c2, a1, a2 = PSTF_StatusFxIwd()
  return style, hits, sounds, f1, f2, e1, e2, c1, c2, a1, a2
end
local function hd_on()
  if not PSTF_HiresEffects then return false end
  local s = PSTF_HiresEffects()
  return type(s) == 'string' and s:find('on=1', 1, true) ~= nil
end
local n, id, at, phase = 0, -1, 0, 0
local ev0, st0, fl0, lit0, ih0, is0 = 0, 0, 0, 0, 0, 0
local hd, hd_before = false, ''
local FIRE, ACID = 0x00080000, 0x00010000

function pstfTestTick()
  n = n + 1
  if n == 3 then
    id = PSTF_PartyId(0)
    if id == -1 then return fail('no party') end
    PSTF_SetHp(id, 400, 400)
    local style = iwd()
    if style ~= 1 then return fail('Icewind style is not the default (' .. tostring(style) .. ')') end
    hd = hd_on()
    if PSTF_LightTrace then PSTF_LightTrace('PFFIRE') end
    ev0, st0, fl0, lit0 = PSTF_StatusFxHits()
    local _, ih, is = iwd()
    ih0, is0 = ih, is
    at = n
    PSTF_StatusFxApply(id, 12, 3, FIRE, 0)
    return
  end
  if phase == 0 then
    if n - at == 8 and PSTF_LightShot then PSTF_LightShot('pst_forever/logs/iwd_fire.bmp') end
    if n - at < 45 then return end
    local ev, st, fl, lit = PSTF_StatusFxHits()
    local _, ih, is = iwd()
    local sp, _, _, sp2, sp3, se1, se2, sc1, sc2, sa1, sa2 = iwd()
    if sp ~= 1 or sp2 ~= 'PFFIREH' or sp3 ~= 'PFFIREL' then
      return fail('DMGTYPES FIRE not patched: ' .. tostring(sp2) .. '/' .. tostring(sp3))
    end
    if se1 ~= 'PFELECH' or se2 ~= 'PFELECL' then
      return fail('DMGTYPES ELECTRICITY not patched: ' .. tostring(se1) .. '/' .. tostring(se2))
    end
    if sc1 ~= 'PFCOLDH' or sc2 ~= 'PFCOLDL' then
      return fail('DMGTYPES COLD not patched: ' .. tostring(sc1) .. '/' .. tostring(sc2))
    end
    if sa1 ~= 'PFACIDH' or sa2 ~= '' then
      return fail('DMGTYPES ACID not patched: ' .. tostring(sa1) .. '/' .. tostring(sa2))
    end
    if ev - ev0 < 1 then return fail('fire damage was not seen') end
    if ih - ih0 < 1 then return fail('Icewind fire hit did not start') end
    if is - is0 < 1 then return fail('Icewind fire sound did not start') end
    if st - st0 < 1 then return fail('no hit effect counted') end
    if fl - fl0 < 1 then return fail('no light flash') end
    if PSTF_LightState and lit - lit0 < 1 then return fail('the lighting pass drew no flash') end
    PSTF_Note('statusfx_iwd: Icewind hit started, sound ' .. (is - is0) .. ', starts ' .. (st - st0))
    ih0, is0 = ih, is
    if PSTF_OptSet('statusfx.damage_iwd', 0) ~= 1 then return fail('statusfx.damage_iwd is not live') end
    local style, _, _, first, second, e1, e2, c1, c2, a1, a2 = iwd()
    if style ~= 0 then return fail('switch off did not take effect') end
    if first == 'PFFIREH' or second == 'PFFIREL' then
      return fail('DMGTYPES FIRE stayed Icewind after switch off')
    end
    if e1 ~= 'DMGSPARK' or e2 ~= 'SPSPARKS' then
      return fail('DMGTYPES ELECTRICITY not restored: ' .. tostring(e1) .. '/' .. tostring(e2))
    end
    if c1 ~= 'D005DICE' or c2 ~= '*' then
      return fail('DMGTYPES COLD not restored: ' .. tostring(c1) .. '/' .. tostring(c2))
    end
    if a1 ~= '*' or a2 ~= '*' then
      return fail('DMGTYPES ACID not restored: ' .. tostring(a1) .. '/' .. tostring(a2))
    end
    ev0, st0, fl0, lit0 = PSTF_StatusFxHits()
    at = n
    phase = 1
    PSTF_StatusFxApply(id, 12, 3, FIRE, 0)
    return
  end
  if phase == 1 then
    if n - at == 8 and PSTF_LightShot then PSTF_LightShot('pst_forever/logs/iwd_particles.bmp') end
    if n - at == 15 then
      local _, parts = PSTF_StatusFxOn(id)
      if parts < 1 then return fail('no particles on the creature') end
    end
    if n - at < 45 then return end
    local ev, st, fl, lit = PSTF_StatusFxHits()
    local _, ih, is = iwd()
    if ih ~= ih0 or is ~= is0 then return fail('switch off still used Icewind art') end
    if st - st0 < 1 then return fail('particles did not start with Icewind off') end
    if fl - fl0 < 1 then return fail('no light flash with Icewind off') end
    if PSTF_LightState and lit - lit0 < 1 then return fail('the lighting pass drew no flash with Icewind off') end
    if PSTF_OptSet('statusfx.damage_iwd', 1) ~= 1 then return fail('switching Icewind art back on failed') end
    local style, _, _, first, second, e1, e2, c1, c2, a1, a2 = iwd()
    if style ~= 1 or first ~= 'PFFIREH' or second ~= 'PFFIREL' then
      return fail('switch on did not restore the Icewind rows')
    end
    if e1 ~= 'PFELECH' or e2 ~= 'PFELECL' then
      return fail('switch on did not restore the Icewind electricity rows')
    end
    if c1 ~= 'PFCOLDH' or c2 ~= 'PFCOLDL' or a1 ~= 'PFACIDH' or a2 ~= '' then
      return fail('switch on did not restore the Icewind cold/acid rows')
    end
    PSTF_Note('statusfx_iwd: particles worked, Icewind restored')
    ev0, st0, fl0, lit0 = PSTF_StatusFxHits()
    local _, ih2, is2 = iwd()
    ih0, is0 = ih2, is2
    hd_before = PSTF_HiresDrawn and PSTF_HiresDrawn('PFACIDH') or ''
    if PSTF_LightTrace then PSTF_LightTrace('PFACID') end
    at = n
    phase = 2
    PSTF_StatusFxApply(id, 12, 3, ACID, 0)
    return
  end
  if phase == 2 then
    if n - at == 8 and PSTF_LightShot then PSTF_LightShot('pst_forever/logs/iwd_acid.bmp') end
    if n - at < 45 then return end
    local ev, st, fl, lit = PSTF_StatusFxHits()
    local _, ih, is = iwd()
    if ev - ev0 < 1 then return fail('acid damage was not seen') end
    if ih - ih0 < 1 then return fail('Icewind acid hit did not start') end
    if is - is0 < 1 then return fail('Icewind acid sound did not start') end
    if st - st0 < 1 then return fail('no acid hit effect counted') end
    if fl - fl0 < 1 then return fail('no acid light flash') end
    if PSTF_LightState and lit - lit0 < 1 then return fail('the lighting pass drew no acid flash') end
    if hd and PSTF_HiresDrawn then
      local after = PSTF_HiresDrawn('PFACIDH')
      if after == hd_before then return fail('acid HD frame was not drawn') end
      PSTF_Note('statusfx_iwd: acid HD drawn (' .. tostring(after) .. ')')
    end
    PSTF_Note('statusfx_iwd: acid hit started, sound ' .. (is - is0) .. ', starts ' .. (st - st0))
    PSTF_Note('statusfx_iwd: ok')
    pstfTestTick = nil
  end
end
