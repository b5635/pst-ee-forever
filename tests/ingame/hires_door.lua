-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test for doors in HD areas ([hires] areas=1): a door in view is opened and closed by the Nameless One,
-- all its tiles come from the HD tileset (fallback stays 0) in both states. Look at the shots:
-- pst_forever\logs\hires_door_{1,2,3}.bmp (as loaded, after OpenDoor, after CloseDoor).
-- Run: tools\launch.ps1 -Save 000700064 -Lua tests\ingame\hires_door.lua -Env @{PSTF_TEST_TICK='1';
--      PSTF_TBC_NOFIGHT='1'} -Until 'hires_door: ok|TEST FAIL' -Close      (AR0302; its door cells are at 832,192)
-- Another area: a copy with pstfDoorAt = {x, y} (the middle of the door's cells) in front.
local at = pstfDoorAt or {832, 192}
local n, tno, door, dist = 0, nil, nil, 1e9

local function fail(msg)
  PSTF_Note('TEST FAIL: ' .. msg)
  pstfTestTick = nil
end

local function field(s, k) return tonumber(string.match(s, k .. '=(%-?%d+)')) end

local function shot(i)
  PSTF_LightShot('pst_forever/logs/hires_door_' .. i .. '.bmp', 1)
  local s = PSTF_HiresState()
  PSTF_Note('hires_door: shot ' .. i .. ' ' .. s)
  if field(s, 'hd') == 0 then return fail('no HD tile drawn: ' .. s) end
  if field(s, 'fallback') ~= 0 then return fail('HD tiles drawn by the engine: ' .. s) end
end

function pstfTestTick()
  n = n + 1
  if n == 30 then
    tno = PSTF_PartyId(0)
    for id, kind, locked, diff, x, y, name in PSTF_Locks(tno, 9000):gmatch('(%-?%d+):(%a+):(%d):(%d+):(%-?%d+),(%-?%d+):([^;]*);') do
      local d = math.abs(x - at[1]) + math.abs(y - at[2])
      if kind == 'door' and d < dist then door, dist = {id = tonumber(id), name = name, x = x, y = y}, d end
    end
    if not door then return fail('no door in this area') end
    PSTF_Note(string.format('hires_door: door %s at %d,%d', door.name, door.x, door.y))
    PSTF_SetLock(door.id, 0, 0)
  end
  if n >= 30 and n % 10 == 0 then PSTF_CenterAt(at[1], at[2]) end
  if n == 60 then shot(1) PSTF_EvalAs(tno, 'OpenDoor("' .. door.name .. '")', 1) end
  if n == 400 then shot(2) PSTF_EvalAs(tno, 'CloseDoor("' .. door.name .. '")', 1) end
  if n == 600 then
    shot(3)
    if pstfTestTick then PSTF_Note('hires_door: ok') end
    pstfTestTick = nil
  end
end
