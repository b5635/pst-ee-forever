-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test: distortion on the engine's own spell effects ([statusfx] spell_distortion, data/spellwarp.tsv).
-- Run: tools\launch.ps1 -Save 000000990 -Lua tests\ingame\statusfx_spellwarp.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'statusfx_spellwarp: ok|TEST FAIL' -Close -Timeout 300
-- The Nameless One casts Fire and Ice (SPWI506) at a thug: heat haze, frost and shock waves must be drawn, none after
-- PSTF_StatusFxWarp(0) (the toggle check). Shots a drawn frame apart: logs/swarp_<tick>_{on,off}.bmp (full size).
-- pstfWarpSpell = {caster slot, spell number, ticks} in a prefix line picks another spell.
local sp = pstfWarpSpell or {0, 2506, 460}
local foe, f, t0, tries = 0x180018, 0, nil, 1
local last, shots = 0, 0
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) pstfTestTick = nil end
function pstfTestTick()
  f = f + 1
  if f == 3 then
    for _, st in ipairs({'LEVEL', 'LEVEL2', 'LEVEL3'}) do C:Eval('ChangeStat(Myself,' .. st .. ',20,SET)', sp[1]) end
    PSTF_MakeEnemy(foe)
  end
  if f < 30 then return end
  t0 = t0 or f
  local t, who = f - t0, PSTF_PartyId(sp[1])
  if t == 0 then
    PSTF_SetHp(foe, 1000, 1000)
    PSTF_SetHp(who, 200, 200)
    local x, y = PSTF_SpritePos(foe, 1)
    PSTF_EvalAs(who, string.format('JumpToPoint([%d.%d])', x - 180, y + 40), 1)
  elseif t == 2 then PSTF_CenterOn(foe)
  elseif t == 4 then PSTF_EvalAs(who, 'SpellNoDec(NearestEnemyOf(Myself),' .. sp[2] .. ')', 1)
  elseif t > 20 and t <= sp[3] and t % 10 == 0 then
    local _, _, _, _, _, n = PSTF_StatusFxWarp()
    if n > last and shots < 24 then
      shots = shots + 1
      PSTF_LightShot(string.format('pst_forever/logs/swarp_%03d_on.bmp', t), 1)
      PSTF_StatusFxWarp(0)
    end
    last = n
  elseif t > 20 and t <= sp[3] and t % 10 == 1 then
    local on = PSTF_StatusFxWarp()
    if on == 0 then PSTF_LightShot(string.format('pst_forever/logs/swarp_%03d_off.bmp', t - 1), 1) end
  elseif t > 20 and t <= sp[3] and t % 10 == 2 then PSTF_StatusFxWarp(1)
  elseif t == sp[3] + 5 then
    local _, haze, shock, frost, _, n, waves = PSTF_StatusFxWarp()
    PSTF_Note(string.format('statusfx_spellwarp: haze %d shock %d frost %d, on spells %d, waves %d', haze, shock, frost, n, waves))
    if waves == 0 and tries == 1 then  -- a hit can interrupt the cast: once more
      tries, t0 = 2, nil
      return
    end
    if n == 0 or waves == 0 then return fail('no distortion on the spell') end
    if sp[2] == 2506 and (haze == 0 or frost == 0) then return fail('Fire and Ice without haze or frost') end
    PSTF_StatusFxWarp(0)
    last = PSTF_StatusFxWarp and select(6, PSTF_StatusFxWarp())
  elseif t == sp[3] + 60 then
    if select(6, PSTF_StatusFxWarp()) ~= last then return fail('distortion off still draws') end
    PSTF_StatusFxWarp(1)
    PSTF_Note('statusfx_spellwarp: ok')
    pstfTestTick = nil
  end
end
