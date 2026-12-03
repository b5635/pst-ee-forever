-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test for the HD portraits ([hires] portraits=1) and their in-between frames ([smooth] portraits=1):
-- the faces on the bottom bar are drawn from the extra cycles and show in-between frames while the engine steps them; then the
-- character sheet and the inventory (paperdoll) of the first members are opened for the screenshots.
-- Run: tools\launch.ps1 -Save 000000990 -Lua tests\ingame\hires_portraits.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1';
--      PSTF_SHOT_DIR='<dir>'; PSTF_SHOT_EVERY_MS='700'} -Until 'hires_portraits: ok|TEST FAIL' -Close
-- [smooth] portraits=0 or [hires] portraits=0 fails it: the toggle check.
local n, on = 0, {}
local function note(s) PSTF_Note('hires_portraits: ' .. s) end
local function fail(s) PSTF_Note('TEST FAIL: hires_portraits: ' .. s) pstfDlgTest = nil end
local function engine() return e:GetActiveEngine() end

function pstfDlgTest()
  n = n + 1
  if n == 5 then
    if not PSTF_FaceTween then return fail('not installed ([smooth] portraits)') end
    on = {PSTF_FaceTween()}
  elseif n == 1500 then  -- long enough for some faces to play their animation
    local s = {PSTF_FaceTween()}
    if s[4] == on[4] then return fail('no face drawn from an extra cycle: no HD portraits?') end
    if s[6] - on[6] < 10 then return fail('the engine stepped the faces ' .. (s[6] - on[6]) .. ' times only') end
    if s[5] == on[5] then return fail('no in-between frame shown') end
    note(string.format('faces: %d draws, %d in between, %d engine steps of %.0f ms', s[4] - on[4], s[5] - on[5], s[6] - on[6], s[7]))
    PSTF_FaceTween(0)
  elseif n == 1600 then
    on = {PSTF_FaceTween()}
  elseif n == 1700 then
    local s = {PSTF_FaceTween(1)}
    if s[4] ~= on[4] then return fail('switched off, yet drawn from an extra cycle') end
    Infinity_OnPortraitLClick(0)
  elseif n == 1710 then engine():OnLeftPanelButtonClick(4) note('sheet')
  elseif n == 1900 then Infinity_OnPortraitLClick(1)
  elseif n == 2100 then Infinity_OnPortraitLClick(2)
  elseif n == 2300 then engine():SelectEngine(worldScreen)
  elseif n == 2310 then Infinity_OnPortraitLClick(0)
  elseif n == 2320 then engine():OnLeftPanelButtonClick(3) note('inventory')
  elseif n == 2500 then Infinity_OnPortraitLClick(1)
  elseif n == 2700 then Infinity_OnPortraitLClick(2)
  elseif n == 2900 then
    note('ok')
    pstfDlgTest = nil
  end
end
