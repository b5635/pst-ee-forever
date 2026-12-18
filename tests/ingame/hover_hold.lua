-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game hold for checking the container hover and the tint by hand. Injected mouse motion does not make the area
-- pick containers (engine/dev/input_probe.cpp, PSTF_ClickObject), so a test moves the REAL mouse over a shelf while
-- this runs (build\mouse_to.py); the engine's pick then sets the container's id and the container colours react:
-- the darker grey outline when empty, 'Empty' beside the cursor (log `locks: container X empty under the cursor`),
-- the soft yellow wash over the ones that hold something.
-- The script also runs the tint's A/B and the label inside the game, so one session answers both:
--   n == 100  Reveal on (worldScreen:SetHighlightEnabled(true)): every container outlined
--   n == 200  pstfCtnEmpty set the way the DLL's tick sets it: the 'Empty' label appears mid-screen
--   n == 350  pstfCtnEmpty cleared: the label goes away
--   n == 400  PSTF_ContainerColors(0): the engine's own picture (yellow wash must stop)
--   n == 550  PSTF_ContainerColors(1): our grey + yellow wash come back
--   n == 700  done
-- Run: tools\launch.ps1 -Save 000700012 -Lua tests\ingame\hover_hold.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'; PSTF_SHOT_DIR='<dir>'; PSTF_SHOT_EVERY_MS='250'}
--      -Until 'hover_hold: done' -Close
-- The real-mouse hover (the engine's pick, build\mouse_to.py over a shelf) is checked separately: injected mouse
-- motion does not pick containers, so that half needs a person or an external mouse move.
local n = 0
local function step()
  n = n + 1
  if n == 100 then
    worldScreen:SetHighlightEnabled(true)
    PSTF_Note('hover_hold: highlight on')
  end
  if n == 200 then
    pstfCtnEmpty = {on = 1, x = 680, y = 330}
    PSTF_Note('hover_hold: Empty label on (demo pstfCtnEmpty)')
  end
  if n == 350 then
    pstfCtnEmpty = nil
    pstfEmptyTick()
    PSTF_Note('hover_hold: Empty label off')
  end
  if n == 400 then
    PSTF_ContainerColors(0)
    PSTF_Note('hover_hold: colours off')
  end
  if n == 550 then
    PSTF_ContainerColors(1)
    PSTF_Note('hover_hold: colours on')
  end
  if n == 700 then
    PSTF_Note('hover_hold: done')
  end
end
pstfTestTick = step
function pstfDlgTest()
  if not PSTF_TbcState then step() end
end