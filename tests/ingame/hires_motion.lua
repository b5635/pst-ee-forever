-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test for [smooth] effects (live in-between pictures of HD spell effects): Spiritual Hammer and Fire and Ice are cast
-- (all-spells save); while they play, most drawn frames must show an in-between picture, and none with PSTF_EffectMotion(0) (the
-- toggle check). Shots on three ticks in a row: pst_forever\logs\motion_<RES>_<tick>_{from,half,to}.bmp
-- (each step held at its start, halfway and at its end).
--   tools\with_ini.ps1 -Set 'hires.effects=1' -Run { tools\launch.ps1 -Save 000000990 -Lua tests\ingame\hires_motion.lua
--     -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'hires_motion: ok|TEST FAIL' -Close -Timeout 300 }
local list = {  -- caster, RES, id, ticks to watch, shots from tick
  {'Grace', 'SPPR204', 1204, 130, 60},
  {'Nameless', 'SPWI506', 2506, 330, 200},
}
local foe, f, step, t0, n0, ids, off0, try = 0x180018, 0, 1, nil, 0, {}, nil, 1

local function fail(msg)
  PSTF_Note('TEST FAIL: ' .. msg)
  pstfTestTick = nil
end
local function field(k) return tonumber(string.match(PSTF_EffectMotion(), k .. '=(%-?%d+)')) end

function pstfTestTick()
  f = f + 1
  if f == 3 then
    if field('on') ~= 1 or field('interp') ~= 1 then return fail('in-between pictures are off: ' .. PSTF_EffectMotion()) end
    local i = 0
    for v in PSTF_PartyNames():gmatch('[^,]+') do
      ids[v] = PSTF_PartyId(i)
      if v == 'Grace' or v == 'Nameless' then
        for _, st in ipairs({'LEVEL', 'LEVEL2', 'LEVEL3'}) do C:Eval('ChangeStat(Myself,' .. st .. ',20,SET)', i) end
      end
      i = i + 1
    end
    PSTF_MakeEnemy(foe)
  end
  if f < 30 then return end
  t0 = t0 or f
  local t, s = f - t0, list[step]
  local who = ids[s[1]]
  if t == 0 then
    if not who then return fail('no ' .. s[1] .. ': use the all-spells save') end
    local _, _, h = PSTF_SpritePos(foe, 1)
    if not h or h <= 0 then foe = PSTF_MakeEnemyNearest() end
    PSTF_SetHp(foe, 1000, 1000)
    for _, id in pairs(ids) do PSTF_SetHp(id, 200, 200) end
    local x, y = PSTF_SpritePos(foe, 1)
    PSTF_EvalAs(who, string.format('JumpToPoint([%d.%d])', x - 180, y + 40), 1)
    n0 = field('between')
  elseif t == 2 then
    PSTF_CenterOn(foe)
  elseif t == 4 then
    PSTF_EvalAs(who, 'SpellNoDec(NearestEnemyOf(Myself),' .. s[3] .. ')', 1)
  elseif t >= s[5] and t < s[4] and (t - s[5]) % 12 < 4 then  -- in pairs of ticks: halfway to a picture, then that picture
    local k = (t - s[5]) % 12
    if k > 0 then PSTF_LightShot(string.format('pst_forever/logs/motion_%s_%03d_%s.bmp', s[2], t - k, ({'from', 'half', 'to'})[k]), 1) end
    PSTF_EffectMotion(1, ({[0] = 0, 0.5, 1, -1})[k])
  elseif t == s[4] then
    local n = field('between') - n0
    PSTF_Note(string.format('hires_motion: %s %d in-between pictures, %s', s[2], n, PSTF_EffectMotion()))
    if n < 100 then  -- a hit can interrupt the cast
      if try == 4 then return fail(s[2] .. ': only ' .. n .. ' in-between pictures') end
      try, t0 = try + 1, nil
      return
    end
    PSTF_EffectMotion(0)
    off0 = field('between')
  elseif t == s[4] + 40 then
    if field('between') ~= off0 then return fail('still drawn with the switch off') end
    PSTF_EffectMotion(1)
    step, t0, try = step + 1, nil, 1
    if not list[step] then
      PSTF_Note('hires_motion: ok')
      pstfTestTick = nil
    end
  end
end
