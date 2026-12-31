-- SPDX-License-Identifier: GPL-2.0-or-later
-- Shots of ground fog and haze at the mod's default strengths, for the options window's previews (tools\record_config_media.ps1).
-- At each spot: neither, the fog alone, the haze alone, two world ticks apart.
--   pstfAir = {name = 'mort', spots = {{1200, 900}}}   no spots = a survey: the area's regions and doors, 10 at most
--   volumetric = true: the flat fog against the volumetric one instead (haze on in both), a tick apart: {flat,vol}
--   fire = 'IGNUS': that creature is made on the spot and the party stands round it
-- Shots: pst_forever\logs\cfgair_<name>_<n>_{off,fog,haze}.bmp. Ends with 'cfg_air: ok'.
local a = pstfAir or {name = 'here'}
local f, n, spots = 0, 1, a.spots
local function shot(s) PSTF_LightShot(string.format('pst_forever/logs/cfgair_%s_%d_%s.bmp', a.name, n, s), 1) end
local function set(fog, haze) PSTF_LightSet('ground_fog', fog) PSTF_LightSet('haze', haze) end
local function survey()
  local x, y = PSTF_SpritePos(PSTF_PartyId(0), 1)
  local out = {{x, y}}
  for px, py in PSTF_Regions(6000):gmatch(':(%d+),(%d+);') do
    px, py = tonumber(px), tonumber(py)
    local far = true
    for _, s in ipairs(out) do if math.abs(s[1] - px) < 450 and math.abs(s[2] - py) < 350 then far = false end end
    if far and #out < 10 then out[#out + 1] = {px, py} end
  end
  return out
end
function pstfTestTick()
  f = f + 1
  if f == 2 then
    PSTF_EvalAs(PSTF_PartyId(0), 'Explore()')
    PSTF_LightSet('ground_fog_strength', 100) PSTF_LightSet('haze_strength', 100)
    spots = spots or survey()
  end
  if f < 60 then return end  -- the full-screen switch and the first frames after a load can leave a shot black
  local s, t = spots[n], (f - 60) % 60
  if t == 0 then
    if a.fire then C:Eval(string.format('CreateCreature("%s",[%d.%d],0)', a.fire, s[1], s[2])) end
    local ring = {{100, 20}, {-95, 45}, {-70, -70}, {60, 95}, {-160, -10}, {150, -60}, {0, 140}, {190, 50}, {-190, 80}}
    for k = 0, 8 do
      local dx, dy = (k % 3 - 1) * 60, math.floor(k / 3) * 50
      if a.fire then dx, dy = ring[k + 1][1], ring[k + 1][2] end
      local id = PSTF_PartyId(k)
      if id and id ~= -1 then PSTF_EvalAs(id, string.format('JumpToPoint([%d.%d])', s[1] + dx, s[2] + dy), 1) end
    end
  end
  if t == 4 then PSTF_UnselectAll() PSTF_CenterAt(s[1], s[2]) set(1, a.volumetric and 1 or 0) end
  if t >= 40 and t <= 51 then PSTF_CenterAt(s[1], s[2]) end  -- a mouse at the window's edge scrolls the view
  if a.volumetric then
    if t == 50 then shot('vol') PSTF_LightSet('volumetric', 0) end
    if t == 51 then shot('flat') PSTF_LightSet('volumetric', 1) end
  else
    if t == 50 then shot('fog') set(0, 0) end
    if t == 52 then shot('off') set(0, 1) end
    if t == 54 then shot('haze') end
  end
  if t == 54 then PSTF_Note(string.format('cfg_air: %s %d at %d,%d', a.name, n, s[1], s[2])) end
  if t == 59 then
    n = n + 1
    if not spots[n] then set(1, 1) PSTF_Note('cfg_air: ok') pstfTestTick = nil end
  end
end
