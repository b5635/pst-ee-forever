-- SPDX-License-Identifier: GPL-2.0-or-later
-- Torches, fires, lanterns and windows that burn only at night (data/nightlamps.tsv, data/arealights.tsv "night", data/nightglow.tsv).
-- Run: tools\launch.ps1 -Save 000700207 -Lua tests\ingame\night_lights.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'}
--      -Until 'night_lights: ok|TEST FAIL' -Close -Timeout 120
-- AR0400 at night. Checks: the area has night lights by hand, the lit picture changes at each place, the ini default is off, and night_lamps 0 takes them all away
-- (the toggle check). day_night 0 = no darkness, as by day: shot 'day' (lamps in the list, none lit). The party jumps to each place, so no
-- fog of war lies over it. Shots, full size: pst_forever\logs\nightl_<place>_{orig,on,off,day,dayoff}; orig = torch_art 1, on = 2.bmp
local places = {{'porch', 2560, 560, 2560, 760}, {'porch2', 3580, 740, 3560, 960}, {'dome', 2320, 1640, 2310, 1850}, {'furnace', 3400, 1260, 3600, 1420},
  {'left', 620, 900, 760, 1100}, {'brazier', 1990, 1600, 2010, 1790}}
local n, i, with, base = 0, 1, 0, 0
local function fail(msg) PSTF_LightSet('night_lamps', 0) PSTF_Note('TEST FAIL: night_lights: ' .. msg) pstfTestTick = nil end
local function shot(what) PSTF_LightShot('pst_forever/logs/nightl_' .. places[i][1] .. '_' .. what .. '.bmp', 1) end
function pstfTestTick()
  n = n + 1
  if n == 5 then PSTF_EvalAs(PSTF_PartyId(0), 'Explore()') end
  if n == 28 then base = select(5, PSTF_LightAt(0)) PSTF_LightSet('night_lamps', 1) end  -- before: as the ini has it (0)
  if n < 30 then return end
  local t = (n - 30) % 80
  if t == 0 then
    for k = 0, 5 do
      local id = PSTF_PartyId(k)
      if id and id >= 0 then PSTF_EvalAs(id, string.format('JumpToPoint([%d.%d])', places[i][4] + (k % 3) * 60, places[i][5] + math.floor(k / 3) * 45), 1) end
    end
  end
  if t == 25 then PSTF_CenterAt(places[i][2], places[i][3]) end
  if t == 40 then
    with = select(5, PSTF_LightAt(0))
    shot('on')
  end
  if t == 34 then PSTF_LightSet('torch_art', 1) end
  if t == 37 then shot('orig') PSTF_LightSet('torch_art', 2) end
  if t == 44 then PSTF_LightSet('night_lamps', 0) end
  if t == 54 then
    local without = select(5, PSTF_LightAt(0))
    PSTF_Note(string.format('night_lights: %s: %d lights, %d without the night torches', places[i][1], with, without))
    if with - without ~= 10 then return fail('expected 10 night lights, got ' .. (with - without)) end
    if base ~= without then return fail('night torches were on at the start (needs lighting.night_lamps=0): ' .. base .. ' lights') end
    shot('off')
  end
  if t == 58 then PSTF_LightSet('day_night', 0) end
  if t == 62 then shot('dayoff') PSTF_LightSet('night_lamps', 1) end
  if t == 72 then shot('day') PSTF_LightSet('day_night', 1) end
  if t == 79 then
    i = i + 1
    if i > #places then PSTF_Note('night_lights: ok') pstfTestTick = nil end
  end
end
