-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test for HD areas ([hires] areas=1, docs/HIRES_PLAN.md phase 1), in an area with an HD tileset
-- in pst_forever\assets\hires (AR0205, save 000700024 "12 I See Emoric"):
-- the tile hook draws x4 tiles and none fall back to the engine. Shot: pst_forever\logs\hires_area.bmp. Works with any save in an HD area.
-- Run: tools\launch.ps1 -Save 000700024 -Lua tests\ingame\hires_area.lua -Env @{PSTF_TEST_TICK='1';
--      PSTF_TBC_NOFIGHT='1'} -Until 'hires_area: ok|TEST FAIL' -Close
local n = 0

local function fail(msg)
  PSTF_Note('TEST FAIL: ' .. msg)
  pstfTestTick = nil
end

local function field(s, k)
  return tonumber(string.match(s, k .. '=(%-?%d+)'))
end

function pstfTestTick()
  n = n + 1
  if n ~= 60 and n ~= 240 then return end  -- a few drawn frames of the area, then once more after the shots
  local s = PSTF_HiresState()
  if field(s, 'tiles') ~= 1 or field(s, 'folder') ~= 1 then return fail('hooks not installed: ' .. s) end
  if field(s, 'hd') == 0 then return fail('no HD tile drawn: ' .. s) end
  local scale = field(s, 'scale')  -- the x4 art, or the smaller x2 pack
  if scale ~= 4 and scale ~= 2 then return fail('scale is not 4 or 2: ' .. s) end
  if field(s, 'fallback') ~= 0 then return fail('HD tiles drawn by the engine: ' .. s) end
  if n < 240 then PSTF_LightShot('pst_forever/logs/hires_area.bmp', 1) return end
  PSTF_Note('hires_area: ok ' .. s)
  pstfTestTick = nil
end
