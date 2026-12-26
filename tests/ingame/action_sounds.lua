-- SPDX-License-Identifier: GPL-2.0-or-later
-- A new body whose number of action sounds was never set (engine/engine_fixes.h): a player's Customize closed a guest's game with it. The
-- leftover number is put there on every tick, to be played on a frame of the standing animation; the game must go on, without a sound.
--   tools\with_ini.ps1 -Set 'mp.enabled=1','party.enabled=0' -Run { tools\launch.ps1 -Save 000000126 -Lua tests\ingame\action_sounds.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'action_sounds: ok|TEST FAIL|CRASH \(' -Close -Timeout 60 }
-- pstfSoundsOff = true in front: the game's own way, which crashes in GetActionSound (the toggle check).
local n, first = 0, nil
PSTF_ActionSounds(pstfSoundsOff and 0 or 1)
function pstfTestTick()
  n = n + 1
  if n < 10 then return end
  local r = PSTF_ActionSounds(-1, PSTF_PartyId(0), 460415253, n % 10)
  if not r:find('spoiled') then PSTF_Note('TEST FAIL action_sounds: no body to spoil: ' .. r); pstfTestTick = nil; return end
  local caught = tonumber(r:match('caught=(%d+)'))
  first = first or caught
  if n >= 160 then
    local ok = pstfSoundsOff or caught - first > 50
    PSTF_Note((ok and 'action_sounds: ok ' or 'TEST FAIL action_sounds ') .. r)
    pstfTestTick = nil
  end
end
