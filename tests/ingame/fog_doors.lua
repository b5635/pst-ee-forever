-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test: a closed door stands in the ground fog like a wall (fog at its foot, none on its upper part), an open one does not.
-- Run: tools\launch.ps1 -Save 000700088 -Lua tests\ingame\fog_doors.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'}
--      -Until 'fog_doors: ok|TEST FAIL' -Close -Timeout 60
-- The door ar0500d4 (Lower Ward) has no wall polygon in the WED and lies flat in the height map. Its closed outline is 2330..2448, 2889..3027.
-- PSTF_Occlusion(0) = no walls and doors (the toggle check). Shots, full size: pst_forever\logs\fog_door_{on,off}.bmp.
local X, Y0, Y1 = 2389, 2889, 3027
local n, closed = 0, 0
local function fail(msg)
  PSTF_Note('TEST FAIL: fog_doors: ' .. msg)
  pstfTestTick = nil
end
local function scan()  -- the highest and the lowest reading down the middle of the door
  local top, low, doors = -1, 999, 0
  for y = Y0, Y1, 6 do
    local h, d = PSTF_FogWall(X, y)
    doors = d
    if h >= 0 then top, low = math.max(top, h), math.min(low, h) end
  end
  return top, low, doors
end
function pstfTestTick()
  n = n + 1
  if n == 5 then PSTF_EvalAs(PSTF_PartyId(0), 'Explore()') PSTF_LightSet('ground_fog', 1) PSTF_LightSet('ground_fog_strength', 200) end
  if n == 8 or n == 30 then PSTF_CenterAt(X, Y1) end
  if n == 60 then
    PSTF_LightShot('pst_forever/logs/fog_door_on.bmp', 1)
    local top, low, doors = scan()
    PSTF_Note(string.format('fog_doors: closed: %d to %d px above the floor, %d closed doors', low, top, doors))
    closed = doors
    if doors < 1 then return fail('no closed door found') end
    if top < 60 or low > 25 then return fail('the closed door does not stand on its foot') end
    PSTF_Occlusion(0)
  end
  if n == 66 then
    PSTF_LightShot('pst_forever/logs/fog_door_off.bmp', 1)
    PSTF_Occlusion(1)
    PSTF_EvalAs(PSTF_PartyId(0), 'Unlock("ar0500d4")')
  end
  if n == 72 then PSTF_EvalAs(PSTF_PartyId(0), 'OpenDoor("ar0500d4")') end
  if n > 72 and n % 10 == 0 then
    local h, doors = PSTF_FogWall(X, 2949)  -- the middle of the door (the house's own wall shows above it)
    if h < 0 and doors == closed - 1 then
      PSTF_Note(string.format('fog_doors: open: nothing stands in the doorway, %d closed doors', doors))
      PSTF_Note('fog_doors: ok')
      PSTF_LightSet('ground_fog_strength', 100)
      pstfTestTick = nil
      return
    end
    if n > 500 then return fail('the open door still stands there: ' .. h) end
  end
end
