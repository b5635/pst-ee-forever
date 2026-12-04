-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test for weapons in HD ([hires] sprites=1): the sprites hold a key colour (blue) where the weapon is and the
-- engine writes the item's own colour over it (opcode 7, place 21, PAL32 row). The Nameless One with a dagger, Dak'kon and
-- Annah each get three weapon colours one after the other: the HD weapon must follow.
-- Shots pst_forever\logs\wcol_<1..3>_<10|14|18>_<hd|sd>.bmp, sheet: python -I tools/hires/weapon_shots.py OUT.png
-- Run: tools\launch.ps1 -Hires -Save 000000200 -Lua tests\ingame\hires_weapon_colour.lua -Env @{PSTF_TEST_TICK='1'; PSTF_DLG_TEST='1';
--      PSTF_TBC_NOFIGHT='1'} -Until 'hires_weapon_colour: ok|TEST FAIL' -Close
local ROWS = {85, 136, 60}  -- three rows far apart: green, red, black
local n, who, before, shot, step = 0, {}, nil, '', 0

local function fail(msg)
  PSTF_Note('TEST FAIL: ' .. msg)
  pstfTestTick = nil
end

local function field(s, k) return tonumber(string.match(s, k .. '=(%-?%d+)')) end

-- Between two world ticks, so both pictures show the same animation frame.
function pstfDlgTest()
  if step == 0 then return end
  step = step + 1
  if step == 3 then PSTF_LightShot('pst_forever/logs/wcol_' .. shot .. '_hd.bmp', 1) PSTF_HiresSprites(0) end
  if step == 4 then PSTF_LightShot('pst_forever/logs/wcol_' .. shot .. '_sd.bmp', 1) PSTF_HiresSprites(1) step = 0 end
end

function pstfTestTick()
  n = n + 1
  if n == 10 then
    who = {PSTF_PartyId(0), PSTF_PartyId(1), PSTF_PartyId(2)}
    before = PSTF_HiresSprites()
    if field(before, 'on') ~= 1 then return fail('HD sprites are off: ' .. before) end
    local x, y = PSTF_SpritePos(who[1], 1)
    PSTF_EvalAs(who[1], 'GiveItemCreate("DAG1",Myself,1,0,0)')
    PSTF_UnselectAll()
    for i, id in ipairs(who) do PSTF_EvalAs(id, string.format('JumpToPoint([%d.%d])', x - 240 + 80 * i, y + 110)) end
  end
  if n == 30 then PSTF_EvalAs(who[1], 'XEquipItem("DAG1",Myself,35,1)') end
  if n == 40 then
    local x, y = PSTF_SpritePos(who[1], 1)
    for i, id in ipairs(who) do PSTF_EvalAs(id, string.format('FaceObject([%d.%d])', x, y + 400)) end
    PSTF_CenterOn(who[1])
  end
  local k = math.floor((n - 60) / 40) + 1
  local t = (n - 60) % 40
  if n >= 60 and k <= #ROWS then
    if t == 0 then for _, id in ipairs(who) do PSTF_StatusFxApply(id, 7, ROWS[k], 21, 600) end end
    if t == 2 then for _, id in ipairs(who) do PSTF_EvalAs(id, 'SetSequence(SEQ_ATTACK1)') end end
    if t == 10 or t == 14 or t == 18 then shot, step = k .. '_' .. t, 1 end
  end
  if k > #ROWS then
    local s = PSTF_HiresSprites()
    if field(s, 'recolored') == field(before, 'recolored') then return fail('no recoloured HD sprite drawn: ' .. s) end
    if field(s, 'failed') ~= 0 or field(s, 'mismatch') ~= 0 then return fail('frames refused: ' .. s) end
    PSTF_Note('hires_weapon_colour: ok ' .. s)
    pstfTestTick = nil
  end
end
