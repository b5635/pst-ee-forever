-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test for HD area animations ([hires] animations=1): the view goes to one in this save's area and it must be drawn from
-- its .HDS, with no frame refused; nothing of ours draws it once PSTF_HiresEffects(0) is called. Full-size shots
-- pst_forever\logs\anim_<AREA>_{hd,sd}.bmp. Saves: 000700019 (AR0201 candles), 000700066 (AR0110 portal under boards),
-- 000700134 (AR0608 sensorium), 000700195 (AR1200 -> none: fails), 000700129 (AR13EN), 000700196 (AR1201).
--   tools\launch.ps1 -Save 000700019 -Lua tests\ingame\hires_anims.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'}
--     -Until 'hires_anims: ok|TEST FAIL' -Close
local at = {
  AR0201 = {922, 693, 'AR0202F1'}, AR0202 = {922, 693, 'AR0202F1'}, AR0110 = {1638, 1200, 'A0110G'}, AR0502 = {1180, 1800, 'A0502'},
  AR0511 = {127, 599, 'A0511F1'}, AR0603 = {573, 502, 'A0603_G'}, AR0608 = {400, 500, 'AR0608A'}, AR1201 = {2030, 2991, 'A1201G'},
  AR13EN = {700, 400, 'A13EN0'}, AR13WZ = {812, 746, 'A13WZC'}, AR0508 = {1480, 2900, 'A0508'}, AR0403 = {486, 1906, 'A0403_F1'},
}
local n, area, before = 0, nil, nil

local function fail(msg)
  PSTF_Note('TEST FAIL: ' .. msg)
  pstfTestTick = nil
end
local function field(s, k) return tonumber(string.match(s, k .. '=(%-?%d+)')) end

function pstfTestTick()
  n = n + 1
  if n == 1 then
    area = PSTF_AreaRes()
    if not at[area] then return fail('no animation listed for ' .. tostring(area)) end
    before = PSTF_HiresEffects()
    if field(before, 'on') ~= 1 then return fail('HD animations are off: ' .. before) end
  end
  if n < 90 and n % 10 == 0 then PSTF_CenterAt(at[area][1], at[area][2]) end
  if n == 60 then PSTF_LightShot('pst_forever/logs/anim_' .. area .. '_hd.bmp', 1) end
  if n == 70 then
    local s = PSTF_HiresEffects(0)
    if field(s, 'draws') <= field(before, 'draws') then return fail('no HD animation drawn: ' .. s) end
    if field(s, 'failed') ~= 0 or field(s, 'mismatch') ~= 0 then return fail('frames refused: ' .. s) end
    before = s
  end
  if n == 80 then PSTF_LightShot('pst_forever/logs/anim_' .. area .. '_sd.bmp', 1) end
  if n == 90 then
    local s = PSTF_HiresEffects(1)
    if field(s, 'draws') > field(before, 'draws') + 2 then return fail('still drawn while off: ' .. s) end
    PSTF_Note('hires_anims: ok ' .. area .. ' ' .. s)
    pstfTestTick = nil
  end
end
