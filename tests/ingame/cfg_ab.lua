-- SPDX-License-Identifier: GPL-2.0-or-later
-- Before/after shots of one lighting switch a world tick apart, for the options window's previews
-- (tools\record_config_media.ps1 writes a copy with a prefix line). On each listed tick: a full-size shot with the switch on,
-- PSTF_LightSet(set, 0), the next tick a shot with it off, then it goes back on. Optionally a spell is cast first.
--   pstfAB = {name = 'bloom', set = 'bloom', at = {60, 75, 90}, cast = {'Nameless', 2506}}
-- Shots: pst_forever\logs\ab_<name>_<tick>_{on,off}.bmp. Ends with 'cfg_ab: ok'.
local ab = pstfAB or {name = 'ab', set = 'bloom', at = {40}}
local foe, f, last = 0x180018, 0, 0
local due = {}
for _, t in ipairs(ab.at) do
  due[t] = 'on'
  due[t + 1] = 'off'
  if t + 1 > last then last = t + 1 end
end

local function slotOf(name)
  local i = 0
  for v in PSTF_PartyNames():gmatch('[^,]+') do
    if v == name then return i end
    i = i + 1
  end
end

function pstfTestTick()
  f = f + 1
  if f == 3 and ab.cast then
    local sl = slotOf(ab.cast[1])
    if not sl then
      PSTF_Note('TEST FAIL: no ' .. ab.cast[1] .. ' in the party')
      pstfTestTick = nil
      return
    end
    ab.who = PSTF_PartyId(sl)
    for _, st in ipairs({'LEVEL', 'LEVEL2', 'LEVEL3'}) do C:Eval('ChangeStat(Myself,' .. st .. ',20,SET)', sl) end
    PSTF_MakeEnemy(foe)
  end
  if f == 6 and ab.cast then
    PSTF_SetHp(foe, 1000, 1000)
    local x, y = PSTF_SpritePos(foe, 1)
    PSTF_EvalAs(ab.who, string.format('JumpToPoint([%d.%d])', x - 180, y + 40), 1)
  end
  if f == 8 then PSTF_CenterOn(ab.cast and foe or PSTF_PartyId(0)) end
  if f == 12 and ab.cast then PSTF_EvalAs(ab.who, 'SpellNoDec(NearestEnemyOf(Myself),' .. ab.cast[2] .. ')', 1) end
  if due[f + 12] == 'on' and not ab.cast then PSTF_CenterOn(PSTF_PartyId(0)) end  -- a mouse at the window's edge scrolls the view
  local d = due[f]
  if d then
    local at = f - (d == 'off' and 1 or 0)
    PSTF_LightShot(string.format('pst_forever/logs/ab_%s_%03d_%s.bmp', ab.name, at, d), 1)
    PSTF_LightSet(ab.set, d == 'on' and 0 or 1)
  end
  if f > last then
    PSTF_Note('cfg_ab: ok')
    pstfTestTick = nil
  end
end
