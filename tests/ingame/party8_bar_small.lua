-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test: with the 8-member party on, the classic bottom bar has eight places even when the party is smaller
-- (save 126: five members). Before, the bar kept the engine's six places until a 7th member joined. Empty places show
-- the game's empty socket (PRTRTNO0/1); with PSTF_SHOT_DIR set, look at the bar in a shot.
-- Run: tools\with_ini.ps1 -Set 'tbc.enabled=0' -Run { tools\launch.ps1 -Save 000000126 -Lua tests\ingame\party8_bar_small.lua
--      -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'} -Until 'party8_bar_small: ok|TEST FAIL' -Close }
local n = 0
function pstfDlgTest()
  n = n + 1
  if n ~= 60 then return end
  local members = Infinity_GetNumCharacters()
  if not pstfBarSlot then PSTF_Note('TEST FAIL party8_bar_small: no 8-place bar (pstfBarSlot missing)') return end
  local _, y, w = pstfBarSlot(0)
  if members >= 7 then PSTF_Note('TEST FAIL party8_bar_small: the save has ' .. members .. ' members, needs fewer than 7') return end
  -- the engine's six places: y 0, 85 px each; eight places: y 4, (510 + 2 * shift) / 8 each
  if y ~= 4 or w ~= (510 + 2 * pstfBarShift()) / 8 then
    PSTF_Note('TEST FAIL party8_bar_small: ' .. members .. ' members, place 0 at y ' .. y .. ' width ' .. w)
    return
  end
  PSTF_Note('party8_bar_small: ' .. members .. ' members, eight places of ' .. w .. ' px, buttons ' .. pstfBarShift() .. ' px out')
  -- empty places show the empty socket, a member's place none
  for p = 0, 7 do
    if pstfBarEmpty(p) ~= (p >= members) or not pstfBarSocket(p):match('^prtrtno[01]$') then
      PSTF_Note('TEST FAIL party8_bar_small: place ' .. p .. ' empty socket shown = ' .. tostring(pstfBarEmpty(p)))
      return
    end
  end
  PSTF_Note('party8_bar_small: empty sockets on places ' .. members .. '..7')
  PSTF_Note('party8_bar_small: ok')
end
