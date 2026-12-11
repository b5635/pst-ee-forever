-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test: the lighting (and the creatures' shadows) work from the first frames after a save load,
-- also where nothing glows (no emissive capture in the frame). The bug: the emissive buffer's alpha (the
-- self-lit cover) was read on frames without a capture, so stale pixels kept most of the view unlit until
-- the first glowing effect drew. Ignus captures every frame, so the Hive save (126) never showed it.
-- Run: tools\launch.ps1 -Save 000000202 -Lua tests\ingame\load_shadows.lua -Env @{PSTF_TEST_TICK='1';
--      PSTF_TBC_NOFIGHT='1'} -Until 'load_shadows: ok|TEST FAIL' -Close
--      (000000202 = tests\saves copy of an AR0200 autosave with the Nameless One and Morte; any save with no glow in view works)
-- Shots: logs\load_shadows_{lit,noshadow,off}.bmp (python -I tools/shot_diff.py A B: noshadow vs lit = the shadows).
local n = 0
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) pstfTestTick = nil end
local share = -1

function pstfTestTick()
  n = n + 1
  if n == 1 then
    local _, _, buf, _, _, _, keyed = PSTF_LightShadows()
    if keyed == 0 or buf ~= 1 then return fail('no key shadows on the first tick') end
  end
  if n == 3 then PSTF_LightCheck() end
  if n == 5 then
    local done, diff, total = PSTF_LightCheckResult()
    if done ~= 1 or total <= 0 then return fail('light check did not run') end
    share = diff / total
    PSTF_Note(string.format('load_shadows: our pass changed %d of %d px (%.1f %%) on tick 3', diff, total, share * 100))
    if share < 0.5 then return fail(string.format('lighting changed only %.1f %% of the view after the load', share * 100)) end
  end
  if n == 8 then PSTF_LightShot('pst_forever/logs/load_shadows_lit.bmp', 1) end
  if n == 9 then PSTF_LightSet('key_shadows', 0) PSTF_LightSet('contact_shadows', 0) end
  if n == 11 then
    PSTF_LightShot('pst_forever/logs/load_shadows_noshadow.bmp', 1)
    PSTF_LightSet('key_shadows', 1) PSTF_LightSet('contact_shadows', 1)
    PSTF_LightDebug(4)
  end
  if n == 13 then PSTF_LightShot('pst_forever/logs/load_shadows_off.bmp', 1) PSTF_LightDebug(0) end
  if n == 15 then
    PSTF_Note('load_shadows: ok')
    pstfTestTick = nil
  end
end
