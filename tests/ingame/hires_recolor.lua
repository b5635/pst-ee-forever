-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test for HD sprites of creatures the engine recolours ([hires] sprites=1): five women of the Hive with one
-- sprite (DSTDHLFB / DWLKHLFB) and five palettes, and two zombies, stand and walk on one .HDS per animation.
-- Full-size shots in pst_forever\logs: hds_<stand|walk|front>_<hd|sd>.bmp; then
--      python -I tools/hires/recolor_shots.py OUT.png   (sheet: engine above HD)
-- Run: tools\with_ini.ps1 -Set 'hires.sprites=1' -Run { tools\launch.ps1 -Save 000000126 -Lua tests\ingame\hires_recolor.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'hires_recolor: ok|TEST FAIL' -Close }
local CRES = {'HARLOT01', 'HARLOT08', 'CUSHF2', 'CUSHF5', 'BURIEDF3', 'ZOMBIEF', 'ZOMFBAR2'}
local n, tno, sx, sy, old, new, last, before = 0, nil, 0, 0, {}, {}, {}, nil

local function fail(msg)
  PSTF_Note('TEST FAIL: ' .. msg)
  pstfTestTick = nil
end

local function field(s, k) return tonumber(string.match(s, k .. '=(%-?%d+)')) end

local function ids()
  local t = {}
  for id in string.gmatch(PSTF_ActorRefs(), '(%-?%d+),%-?%d+;') do t[#t + 1] = tonumber(id) end
  return t
end

local function pair(at, name)
  if n == at then PSTF_LightShot('pst_forever/logs/hds_' .. name .. '_hd.bmp', 1) PSTF_HiresSprites(0) end
  if n == at + 1 then PSTF_LightShot('pst_forever/logs/hds_' .. name .. '_sd.bmp', 1) PSTF_HiresSprites(1) end
end

function pstfTestTick()
  n = n + 1
  if n == 10 then
    tno = PSTF_PartyId(0)
    sx, sy = PSTF_SpritePos(tno, 1)
    for _, id in ipairs(ids()) do old[id] = true end
    before = PSTF_HiresSprites()
    if field(before, 'on') ~= 1 then return fail('HD sprites are off: ' .. before) end
  end
  if n >= 12 and n < 12 + 4 * #CRES and (n - 12) % 4 == 0 then
    local i = (n - 12) / 4 + 1
    PSTF_EvalAs(tno, string.format('CreateCreature("%s",[%d.%d],0)', CRES[i], sx - 200 + 55 * i, sy + 70 + 25 * (i % 2)))
  end
  if n == 60 then
    for _, id in ipairs(ids()) do if not old[id] then new[#new + 1] = id end end
    if #new ~= #CRES then return fail(#new .. ' creatures appeared, expected ' .. #CRES) end
    PSTF_CenterOn(tno)
  end
  pair(90, 'stand')
  if n == 95 then
    for _, id in ipairs(new) do
      local x, y = PSTF_SpritePos(id, 1)
      last[id] = x
      PSTF_EvalAs(id, string.format('MoveToPoint([%d.%d])', x + 120, y + 30), 1)
    end
  end
  pair(125, 'walk')
  if n == 125 then
    local moved = 0
    for _, id in ipairs(new) do if PSTF_SpritePos(id, 1) ~= last[id] then moved = moved + 1 end end
    if moved < 4 then return fail('only ' .. moved .. ' creatures walk') end
  end
  if n == 130 then  -- towards the camera: the view with the most borders between skin and cloth
    for _, id in ipairs(new) do
      local x, y = PSTF_SpritePos(id, 1)
      PSTF_EvalAs(id, string.format('MoveToPoint([%d.%d])', x, y + 130), 1)
    end
  end
  if n == 150 then PSTF_CenterOn(new[3]) end
  pair(158, 'front')
  if n == 165 then
    local s = PSTF_HiresSprites()
    if field(s, 'recolored') == field(before, 'recolored') then return fail('no recoloured HD sprite drawn: ' .. s) end
    if field(s, 'failed') ~= 0 or field(s, 'mismatch') ~= 0 then return fail('frames refused: ' .. s) end
    PSTF_Note('hires_recolor: ok ' .. s)
    pstfTestTick = nil
  end
end
