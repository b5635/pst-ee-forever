-- SPDX-License-Identifier: GPL-2.0-or-later
-- The main menu's background ([menu] title) over the world: FOREVER under TORMENT. Look at the shots.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\menu_title.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1';
--      PSTF_SHOT_DIR='<dir>'; PSTF_SHOT_EVERY_MS='500'} -Until 'menu_title: ok|TEST FAIL' -Close
-- menu.title=0 = the game's own title (toggle check).
local n = 0
Infinity_PushMenu('BACKGROUND_START')
function pstfDlgTest()
  n = n + 1
  if n == 1 then PSTF_Note('menu_title: background up') end
  if n == 400 then
    if not Infinity_IsMenuOnStack('BACKGROUND_START') then
      PSTF_Note('TEST FAIL: menu_title: the background went away')
    else
      PSTF_Note('menu_title: ok')
    end
    Infinity_PopMenu('BACKGROUND_START')
    pstfDlgTest = nil
  end
end
