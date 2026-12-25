-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test: haze and ground fog ([atmosphere] haze, ground_fog; amounts per area in data/fog.tsv).
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\lighting_air.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'}
--      -Until 'lighting_air: ok|TEST FAIL' -Close -Timeout 90
-- A prefix line changes the case: pstfAir = {fog = false} for an area with no fog (a house: it must measure none), at = {x, y} to look
-- somewhere else, name = 'x' for the shots, walls = true when walls stand in view (they must hide some fog),
-- zoom = 0.4 to look closer, fog_step = 3 how many hard edges the fog may have (in 10000 px) (the pipe in the Hive, whose height map has blocks:
-- pstfAir = {name = 'pipe', at = {610, 580}, zoom = 0.4, fog_step = 3}). Checks, measured on the GPU (PSTF_LightAir, debug mode 12): fog lies in the view and covers
-- creatures less than it could cover the floor; ground_fog 0 / haze 0 leave none of it (the toggle checks); the air drifts while
-- the world runs; no ghosts of the creatures stand in its light. Shots, full size: pst_forever\logs\air_<name>_{off,fog,haze,on,nowalls}.bmp (nothing, fog only, haze only, both, fog over the walls too).
local o = pstfAir or {}
local want_fog = o.fog ~= false
local name = o.name or 'hive'
local n, t0, fog_walls = 0, 0, 0

local function fail(msg)
  PSTF_Note('TEST FAIL: lighting_air: ' .. msg)
  pstfTestTick = nil
end
local function set(fog, haze) PSTF_LightSet('ground_fog', fog) PSTF_LightSet('haze', haze) end
local function shot(what) PSTF_LightShot('pst_forever/logs/air_' .. name .. '_' .. what .. '.bmp', 1) end

function pstfTestTick()
  n = n + 1
  if n == 5 then
    PSTF_EvalAs(PSTF_PartyId(0), 'Explore()')
    if o.zoom then PSTF_Zoom(o.zoom) end
  end
  if n == 8 then
    if o.at then PSTF_CenterAt(o.at[1], o.at[2]) else PSTF_CenterOn(PSTF_PartyId(0)) end
  end
  if n == 60 then set(1, 1) t0 = select(3, PSTF_LightAir()) end
  if n == 64 then
    local fk, hk, s, fog, haze, share, body, ms, lstep, fstep = PSTF_LightAir()
    PSTF_Note(string.format('lighting_air: %s: fog %.2f haze %.2f, measured fog %.3f haze %.3f share %.2f on creatures %.3f, GPU %.3f ms, steps light %d fog %.1f', name, fk, hk, fog, haze, share, body, ms, lstep, fstep))
    if lstep > 5 then return fail('hard edges in the light of the air (ghosts of the creatures?): ' .. lstep) end
    if o.fog_step and fstep > o.fog_step then return fail('hard edges in the fog: ' .. fstep) end
    if fog < 0 then return fail('no frame was measured') end
    if hk <= 0 or haze < 0.007 * hk then return fail('no haze: ' .. haze) end
    if want_fog and (fk <= 0 or fog < 0.008 or share < 0.05) then return fail('no ground fog in view: ' .. fog) end
    if not want_fog and (fk ~= 0 or fog ~= 0) then return fail('fog in an area that has none: ' .. fog) end
    if s <= t0 then return fail('the air does not drift') end
    shot('on')
    fog_walls = fog
    PSTF_Occlusion(0)
  end
  -- the walls that hide creatures hide the fog behind them: without them (PSTF_Occlusion 0) there is more fog in view
  if n == 65 then PSTF_LightAir() end
  if n == 67 then
    local _, _, _, fog = PSTF_LightAir()
    shot('nowalls')
    PSTF_Occlusion(1)
    PSTF_Note(string.format('lighting_air: %s: fog %.4f, without the walls %.4f', name, fog_walls, fog))
    if want_fog and o.walls and fog < fog_walls + 0.0006 then return fail('the walls hide no fog') end
    if fog < fog_walls - 0.002 then return fail('the walls add fog') end
  end
  if n == 68 then set(0, 1) end
  if n == 72 then shot('haze') PSTF_LightAir() end
  if n == 76 then
    local _, _, _, fog, haze = PSTF_LightAir()
    if fog ~= 0 then return fail('ground_fog 0 still draws fog: ' .. fog) end
    if haze <= 0 then return fail('ground_fog 0 took the haze too') end
    set(1, 0)
  end
  if n == 80 then shot('fog') PSTF_LightAir() end
  if n == 84 then
    local _, _, _, fog, haze = PSTF_LightAir()
    if haze ~= 0 then return fail('haze 0 still draws haze: ' .. haze) end
    if want_fog and fog < 0.008 then return fail('haze 0 took the fog too') end
    set(0, 0)
  end
  if n == 88 then shot('off') end
  if n == 94 then
    set(1, 1)
    PSTF_Note('lighting_air: ok')
    pstfTestTick = nil
  end
end
