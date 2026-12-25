-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test: rain in Sigil ([atmosphere] rain; where: the rain column of data/fog.tsv).
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\rain.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'}
--      -Until 'rain: ok|TEST FAIL' -Close -Timeout 90
-- A prefix line changes the case: pstfRain = {rain = false} for an area indoors (it must stay dry and silent), name = 'x' for the
-- shots, at = {x, y} to look somewhere else, zoom = 0.5 to look closer. Checks: clear skies in a test until it asks; then drops, splashes
-- and the sound; the ground is wet only where one can walk; rain 0 leaves nothing (the toggle check); after the rain the
-- ground is still wet and then dries. Shots, full size: pst_forever\logs\rain_<name>_{dry,on,on2,wet}.bmp.
local o = pstfRain or {}
local want, name = o.rain ~= false, o.name or 'hive'
local n = 0
local function fail(msg)
  PSTF_Note('TEST FAIL: rain: ' .. msg)
  pstfTestTick = nil
end
local function shot(what) PSTF_LightShot('pst_forever/logs/rain_' .. name .. '_' .. what .. '.bmp', 1) end

function pstfTestTick()
  n = n + 1
  if n == 5 then
    PSTF_EvalAs(PSTF_PartyId(0), 'Explore()')
    if o.zoom then PSTF_Zoom(o.zoom) end
  end
  if n == 8 or n == 30 then
    if o.at then PSTF_CenterAt(o.at[1], o.at[2]) else PSTF_CenterOn(PSTF_PartyId(0)) end
  end
  if n == 40 then
    local r, w, _, _, _, _, _, here, drops = PSTF_Weather()
    if r ~= 0 or w ~= 0 or drops ~= 0 then return fail('it rains before the test asks') end
    if (here > 0) ~= want then return fail('this area\'s share of the rain is ' .. here) end
    shot('dry')
    PSTF_Weather(100, 100, 1)
  end
  if n == 80 then PSTF_Weather() end
  if n == 90 then
    local r, w, rs, ws, _, _, _, _, drops, splashes, sound, ms = PSTF_Weather()
    local _, _, share = PSTF_RainAt(0, 0)
    PSTF_Note(string.format('rain: %s: shown %.2f %.2f, %d drops, %d splashes, sound %.2f, %.2f ms, open floor %.2f of the map', name, rs, ws, drops, splashes, sound, ms, share))
    if not want then
      if drops ~= 0 or sound >= 0 then return fail('rain indoors') end
      PSTF_Weather(-1)
      PSTF_Note('rain: ok')
      pstfTestTick = nil
      return
    end
    if rs ~= 1 or ws ~= 1 then return fail('the asked for rain is not shown') end
    if drops < 12 or splashes < 3 then return fail('too few drops') end
    if drops > 60 then return fail('too many drops: ' .. drops) end
    -- wet floor only where one can walk: the engine's own cost of each spot round the party
    local x, y = PSTF_SpritePos(PSTF_PartyId(0))
    local wet, dry, wrong = 0, 0, 0
    for dy = -500, 500, 25 do
      for dx = -800, 800, 32 do
        if PSTF_RainAt(x + dx, y + dy) > 0 then
          wet = wet + 1
          local _, ground = PSTF_WalkCost(x + dx, y + dy)
          if ground ~= 1 then wrong = wrong + 1 end
        else dry = dry + 1 end
      end
    end
    PSTF_Note(string.format('rain: %s: %d spots wet, %d dry, %d wet where nobody can walk', name, wet, dry, wrong))
    -- who stands there keeps the ground no drier: the bystanders' own spots
    local under, free = 0, 0
    for id, a, b in select(2, PSTF_Actors(900)):gmatch('(%-?%d+),(%-?%d+),(%-?%d+);') do
      local open, high = PSTF_RainAt(tonumber(a), tonumber(b))
      local _, ground = PSTF_WalkCost(tonumber(a), tonumber(b))
      if ground == 1 and high < 6 then free = free + 1 if open > 0 then under = under + 1 end end
    end
    PSTF_Note(string.format('rain: %s: wet under %d of %d creatures on open ground', name, under, free))
    if wrong > 0 then return fail(wrong .. ' wet spots where nobody can walk') end
    if wet < 100 or dry < 20 then return fail('wet and dry spots: ' .. wet .. ', ' .. dry) end
    if share < 0.05 or share > 0.7 then return fail('open floor is ' .. share .. ' of the map') end
    if sound <= 0 then return fail('no sound') end
    if ms > 4 then return fail('a frame of rain takes ' .. ms .. ' ms') end
    shot('on')
  end
  if n == 94 then shot('on2') PSTF_LightSet('rain', 0) end
  if n == 130 then
    local _, _, _, _, _, _, _, _, drops, splashes, sound = PSTF_Weather()
    if drops ~= 0 or splashes ~= 0 or sound > 0 then return fail('rain 0 still rains') end
    PSTF_LightSet('rain', 1)
    PSTF_Weather(0, 100, 1)
  end
  if n == 140 then
    local _, _, rs, ws, _, _, _, _, drops = PSTF_Weather()
    if rs ~= 0 or ws ~= 1 or drops ~= 0 then return fail('no wet ground after the rain') end
    shot('wet')
    PSTF_Weather(0, 0)
  end
  if n == 200 then
    local _, _, _, ws = PSTF_Weather()
    if ws <= 0 or ws >= 1 then return fail('the ground does not dry slowly: ' .. ws) end
    PSTF_Weather(-1)
    PSTF_Note('rain: ok')
    pstfTestTick = nil
  end
end
