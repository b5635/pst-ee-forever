-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test for HD spell effects ([hires] effects=1): Magic Missile, Spiritual Hammer and Fire and Ice are cast (all-spells
-- save, at night, then by day); each must be drawn from its .HDS files with no frame refused, and nothing of ours may draw once
-- PSTF_HiresEffects(0) is called. Full-size shots, a drawn frame apart: pst_forever\logs\hfx_<RES>_<night|day>_<tick>_<hd|sd>.bmp;
-- `python -I tools/hires/effect_shots.py OUT.png` puts them side by side.
--   tools\with_ini.ps1 -Set 'hires.effects=1' -Run { tools\launch.ps1 -Save 000000990 -Lua tests\ingame\hires_effects.lua
--     -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'hires_effects: ok|TEST FAIL' -Close -Timeout 400 }
-- pstfHfxList in a prefix line picks other spells: {caster, RES, id, last tick, shot every, BAM that must be drawn}
local list = pstfHfxList or {
  {'Nameless', 'SPWI107', 2107, 70, 4, 'S002'},
  {'Grace', 'SPPR204', 1204, 130, 10, 'SP24SPHM'},
  {'Nameless', 'SPWI506', 2506, 492, 12, 'S056'},
}
local hours = pstfHfxHours or {'night', 'day'}
local foe, f, step, hour, t0 = 0x180018, 0, 1, 1, nil
local tries = 1
local ids, seen, before, wait, tod0 = {}, {}, nil, nil, nil

local function fail(msg)
  PSTF_Note('TEST FAIL: ' .. msg)
  pstfTestTick = nil
end
local function field(s, k) return tonumber(string.match(s, k .. '=(%-?%d+)')) end

local function slotOf(name)
  local i = 0
  for v in PSTF_PartyNames():gmatch('[^,]+') do
    if v == name then return i end
    i = i + 1
  end
end

function pstfTestTick()
  f = f + 1
  if f == 3 then
    for _, s in ipairs(list) do
      local sl = slotOf(s[1])
      if not sl then return fail('no ' .. s[1] .. ': use the all-spells save') end
      ids[s[1]] = PSTF_PartyId(sl)
      for _, st in ipairs({'LEVEL', 'LEVEL2', 'LEVEL3'}) do C:Eval('ChangeStat(Myself,' .. st .. ',20,SET)', sl) end
    end
    PSTF_MakeEnemy(foe)
    before = PSTF_HiresEffects()
    if field(before, 'on') ~= 1 then return fail('HD effects are off: ' .. before) end
    tod0 = PSTF_LightGlobal()
    if hours[1] == 'day' then C:Eval('DayNight(12)', 0) end
  end
  if f < 30 then return end
  if wait then
    if PSTF_LightGlobal() == tod0 and f - wait < 900 then return end
    wait = nil
  end
  t0 = t0 or f
  local t, s = f - t0, list[step]
  local who = ids[s[1]]
  if t == 0 then
    local _, _, h = PSTF_SpritePos(foe, 1)
    if not h or h <= 0 then foe = PSTF_MakeEnemyNearest() end
    PSTF_SetHp(foe, 1000, 1000)
    for _, id in pairs(ids) do PSTF_SetHp(id, 200, 200) end
    local x, y = PSTF_SpritePos(foe, 1)
    PSTF_EvalAs(who, string.format('JumpToPoint([%d.%d])', x - 180, y + 40), 1)
  elseif t == 2 then
    PSTF_CenterOn(foe)
  elseif t == 4 then
    PSTF_EvalAs(who, 'SpellNoDec(NearestEnemyOf(Myself),' .. s[3] .. ')', 1)
  elseif t > 20 and t <= s[4] then
    local at = string.format('pst_forever/logs/hfx_%s_%s_%03d_', s[2], hours[hour], t - t % s[5])
    if t % s[5] == 0 then PSTF_LightShot(at .. 'hd.bmp', 1) PSTF_HiresEffects(0) end
    if t % s[5] == 1 then PSTF_LightShot(at .. 'sd.bmp', 1) end
    if t % s[5] == 1 or t % s[5] == 2 then PSTF_HiresEffects(1) end
    local last = string.match(PSTF_HiresEffects(), 'last=(%w+)')
    if last and last:sub(1, #s[6]) == s[6] then seen[s[2]] = true end
  elseif t == s[4] + 60 then
    if not seen[s[2]] then  -- a hit can interrupt the cast: once more
      if tries == 2 then return fail(s[2] .. ': no HD ' .. s[6] .. ' drawn: ' .. PSTF_HiresEffects()) end
      PSTF_Note('hires_effects: ' .. s[2] .. ' did not go off, again')
      tries, t0 = 2, nil
      return
    end
    seen, tries = {}, 1
    step, t0 = step + 1, nil
    if not list[step] then
      step, hour = 1, hour + 1
      if hours[hour] then
        C:Eval('DayNight(12)', 0)
        wait = f
        return
      end
      local st = PSTF_HiresEffects(0)
      if field(st, 'failed') ~= 0 or field(st, 'mismatch') ~= 0 then return fail('frames refused: ' .. st) end
      PSTF_Note('hires_effects: ok ' .. st)
      pstfTestTick = nil
    end
  end
end
