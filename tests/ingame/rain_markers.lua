-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test: the selection circle keeps its colour on wet ground and in puddles. The rain draws its wet floor over the lit
-- picture, after the circles were put back as drawn, so it darkened them with the stone (worst in a puddle).
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\rain_markers.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'}
--      -Until 'rain_markers: ok|TEST FAIL' -Close -Timeout 90
-- The party leader is put on ten spots of open floor (puddles come and go every 30 to 70 px), hovered so that his circle shows. On each,
-- with the ground wet and the rain over: most of the circle's pixels must show exactly as the engine drew them (PSTF_LightMarkers).
-- Then marks off (PSTF_LightMarkers(0)): the wet floor must change them, else nothing was wet here. It ends in full rain, for a look.
-- Shots, full size: pst_forever\logs\rain_mark_<spot>.bmp, rain_mark_off.bmp, rain_mark_rain.bmp.
local n, id, spots, at, t, worst = 0, -1, {}, 0, 0, 1
local function done(msg)
  PSTF_HoverAt(-1, -1)
  PSTF_LightMarkers(1)
  PSTF_Weather(-1)
  PSTF_Note(msg)
  pstfTestTick = nil
end
local function fail(msg) done('TEST FAIL: rain_markers: ' .. msg) end
local function shot(what) PSTF_LightShot('pst_forever/logs/rain_mark_' .. what .. '.bmp', 1) end
local function share()
  local before, _, kept, px, shown = PSTF_LightMarkers()
  if before <= 0 or kept <= 0 or px < 50 then return nil, px end
  return shown / px, px
end

function pstfTestTick()
  n = n + 1
  if n == 10 then
    id = PSTF_PartyId(0)
    PSTF_Weather(0, 100, 1)
    PSTF_CenterOn(id)
  end
  if n < 40 then return end
  if n == 40 then
    local x, y = PSTF_SpritePos(id, 1)
    for _, d in ipairs({{0, 0}, {60, 0}, {-60, 0}, {0, 50}, {0, -50}, {120, 0}, {-120, 0}, {90, 60}, {-90, 60}, {90, -60}, {-90, -60}, {180, 0}, {-180, 0},
                        {150, 90}, {-150, 90}, {0, 110}, {0, -110}}) do
      local a, b = math.floor(x + d[1]), math.floor(y + d[2])
      local _, ground = PSTF_WalkCost(a, b)
      if #spots < 10 and ground == 1 and PSTF_RainAt(a, b) > 0.8 then spots[#spots + 1] = {a, b} end
    end
    if #spots < 6 then return fail('only ' .. #spots .. ' spots of open floor here') end
    at, t = 1, 0
  end
  local x, y = PSTF_SpritePos(id, 1)
  PSTF_HoverAt(math.floor(x), math.floor(y))
  t = t + 1
  if at <= #spots then
    if t == 1 then PSTF_EvalAs(id, string.format('JumpToPoint([%d.%d])', spots[at][1], spots[at][2]), 1) end
    if t == 14 then PSTF_LightMarkers() end  -- asks for the count on the next frame
    if t == 18 then
      local s, px = share()
      if not s then return fail('spot ' .. at .. ': no circle in view (' .. tostring(px) .. ' px)') end
      PSTF_Note(string.format('rain_markers: spot %d at %d,%d: %.2f of %d circle px show as drawn', at, x, y, s, px))
      worst = math.min(worst, s)
      shot(tostring(at))
    end
    if t == 20 then at, t = at + 1, 0 end
    return
  end
  if t == 1 then
    if worst < 0.6 then return fail(string.format('the wet floor changed the circle: only %.2f of it shows as drawn', worst)) end
    PSTF_LightMarkers(0)
  end
  if t == 6 then PSTF_LightMarkers() end
  if t == 10 then
    local s = share()
    if not s or s > 0.3 then return fail('marks off: the circle is as drawn, so nothing here was wet or lit') end
    shot('off')
    PSTF_LightMarkers(1)
    PSTF_Weather(100, 100, 1)
  end
  if t == 20 then
    shot('rain')
  end
  if t == 24 then done('rain_markers: ok') end
end
