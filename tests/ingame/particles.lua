-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test: what floats in the air ([atmosphere] particles; data/particles.tsv). Checks (PSTF_Particles): nothing in a test until it asks,
-- then specks of the area's kinds, embers where a fire is in view, none of it with the switch off again (the toggle check), and
-- under 1.5 ms a frame.
-- Run: tools\launch.ps1 -Save 000700012 -Lua tests\ingame\particles.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'}
--      -Until 'particles: ok|TEST FAIL' -Close -Timeout 90
-- Prefix pstfDust = {name = 'x', at = {x, y}, fires = false, strength = 100, zoom = 0.5}: another place or save. Shots, full size:
-- pst_forever\logs\dust_<name>_{off,on,later}.bmp.
local o = pstfDust or {}
local name, n = o.name or 'mortuary', 0
local function fail(msg) PSTF_Note('TEST FAIL: particles: ' .. msg) pstfTestTick = nil end
local function shot(what) PSTF_LightShot('pst_forever/logs/dust_' .. name .. '_' .. what .. '.bmp', 1) end
function pstfTestTick()
  n = n + 1
  if n == 3 then PSTF_EvalAs(PSTF_PartyId(0), 'Explore()') end
  if n == 5 and o.zoom then PSTF_Zoom(o.zoom) end
  if n >= 12 and n <= 80 and n % 4 == 0 then
    if o.at then PSTF_CenterAt(o.at[1], o.at[2]) else PSTF_CenterOn(PSTF_PartyId(0)) end
  end
  if n == 40 then
    local specks, embers = PSTF_Particles()
    if specks + embers ~= 0 then return fail('they are there before the test asks') end
    shot('off')
    PSTF_LightSet('particles_strength', o.strength or 100) PSTF_LightSet('particles', 1)
  end
  if n == 48 then PSTF_Particles() end
  if n == 52 then shot('on') end
  if n == 60 then
    local specks, embers, fires, ms, kinds = PSTF_Particles()
    PSTF_Note(string.format('particles: %s: %d specks, %d embers over %d fires, %.3f ms, %s', name, specks, embers, fires, ms, kinds))
    if kinds ~= '' and specks < 8 then return fail('too few specks') end
    if o.fires ~= false and (fires < 1 or embers < 1) then return fail('no embers') end
    if ms < 0 or ms > 1.5 then return fail('they take ' .. ms .. ' ms') end
  end
  if n == 64 then shot('later') end
  if n == 68 then PSTF_LightSet('particles', 0) end
  if n == 74 then
    local specks, embers = PSTF_Particles()
    if specks + embers ~= 0 then return fail('switched off and still there') end
    PSTF_LightSet('particles_strength', 100)
    PSTF_Note('particles: ok')
    pstfTestTick = nil
  end
end
