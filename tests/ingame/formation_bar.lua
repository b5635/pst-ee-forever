-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test: the engine's formations bar (WORLD_FORMATION, 752 px centred: wider than the 690 px Quickloot bar) covers
-- neither the combat mode button nor the Reveal magnifier, both stay on the screen, and the button does not move for it.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\formation_bar.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1';
--      PSTF_SHOT_DIR='<dir>'; PSTF_SHOT_EVERY_MS='1000'} -Until 'formation_bar: ok|TEST FAIL' -Close -Timeout 90
-- Classic bar: the same under tools\with_ini.ps1 -Set 'tbc.bg3_layout=0'; a wide screen: tools\with_option.ps1 -Set
-- 'Window/w=1366','Window/h=768' (1024x768 is the narrowest: the button is made narrower there).
local n, before = 0, nil
local function fail(m) PSTF_Note('TEST FAIL: formation_bar: ' .. m) pstfTestTick = nil end
local function overlap(a, b)
  return a[1] < b[1] + b[3] and b[1] < a[1] + a[3] and a[2] < b[2] + b[4] and b[2] < a[2] + a[4]
end
local function str(r) return string.format('%d,%d %dx%d', r[1], r[2], r[3], r[4]) end
function pstfTestTick()
  n = n + 1
  if n == 20 then
    if not pstfModeAt or not pstfModeShown() then return fail('the combat mode button is not shown') end
    before = {pstfModeAt[1], pstfModeAt[2], pstfModeAt[3], pstfModeAt[4]}
    if not Infinity_IsMenuOnStack('WORLD_FORMATION') then toggleFormationsMenu() end
  end
  if n == 80 then
    if not Infinity_IsMenuOnStack('WORLD_FORMATION') then return fail('the formations bar did not open') end
    local sw, sh = Infinity_GetScreenSize()
    local bar = {math.floor((sw - 752) / 2), sh - (toolbarTop or 85) - 66, 752, 66}
    local m, r = pstfModeAt, {Infinity_GetArea('pstfReveal')}
    PSTF_Note(string.format('formation_bar: screen %dx%d bg3 %s: bar %s, mode button %s, magnifier %s', sw, sh, tostring(pstfBg3),
      str(bar), str(m), str(r)))
    if overlap(bar, m) then return fail('the formations bar covers the combat mode button') end
    if overlap(bar, r) then return fail('the formations bar covers the Reveal magnifier') end
    if overlap(m, r) then return fail('the magnifier covers the combat mode button') end
    if m[1] < 0 or m[1] + m[3] > sw or r[1] + r[3] > sw then return fail('a button is off the screen') end
    for i = 1, 4 do if m[i] ~= before[i] then return fail('the button moved from ' .. str(before)) end end
    toggleFormationsMenu()
    PSTF_Note('formation_bar: ok')
    pstfTestTick = nil
  end
end
