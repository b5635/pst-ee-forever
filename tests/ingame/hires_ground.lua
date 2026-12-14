-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test for the HD loot-pile ground icons ([hires] sprites=1): the items a loot pile holds draw their
-- WMT* icons (tools/hires/ground_bams.txt) from the .HDS files, the same replacement path as the creatures.
-- Drops one item of every ground icon in its own cell next to the Nameless One (separate piles, so every icon
-- has a slot: one pile shows at most three), checks PSTF_HiresDrawn counts them all, and that switching HD
-- sprites off stops them. Full-size shots in pst_forever\logs: hground_<hd|sd>.bmp.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\hires_ground.lua -Env @{PSTF_TEST_TICK='1';
--      PSTF_TBC_NOFIGHT='1'} -Until 'hires_ground: ok|TEST FAIL' -Close
local n, tno, px, py, frozen = 0, nil, 0, 0, 0
local items = {'ACID', 'ACLUE', 'ADDAGGER', 'ADRING', 'BAGOCOIN'}  -- WMTPOT, WMTSCRL, WMTREZR, WMTJEWL, WMTCOIN
local known = {WMTPOT = true, WMTSCRL = true, WMTREZR = true, WMTJEWL = true, WMTCOIN = true}
local offs = {{-80, 0}, {80, 0}, {0, 80}, {0, -80}, {-160, 80}}  -- one cell each, open ground of the Hive

local function fail(msg)
  PSTF_Note('TEST FAIL: ' .. msg)
  pstfTestTick = nil
end

-- "WMTREZR=12,WMTSCRL=3" -> total draws of the ground icons, and which of the five drew at all
local function drawn()
  local total, seen = 0, {}
  for res, c in string.gmatch(PSTF_HiresDrawn('WMT'), '([A-Z0-9]+)=(%d+)') do
    if known[res] then total = total + tonumber(c) seen[res] = true end
  end
  return total, seen
end

function pstfTestTick()
  n = n + 1
  if n == 10 then
    tno = PSTF_PartyId(0)
    if not tno or tno < 0 then return fail('no party') end
    px, py = PSTF_SpritePos(tno)
    if not px or px < 0 then return fail('no position') end
  end
  if n >= 20 and n < 25 then PSTF_EvalAs(tno, string.format('GiveItemCreate("%s",Myself,1,0,0)', items[n - 19])) end
  if n >= 60 and n < 65 then
    PSTF_EvalAs(tno, string.format('DropItem("%s",[%d.%d])', items[n - 59], px + offs[n - 59][1], py + offs[n - 59][2]))
  end
  if n == 90 then PSTF_CenterOn(tno) end
  if n == 220 then
    local total, seen = drawn()
    local missing = {}
    for res in pairs(known) do if not seen[res] then missing[#missing + 1] = res end end
    PSTF_Note(string.format('hires_ground: %d draws, missing %s: %s', total,
      #missing == 0 and 'none' or table.concat(missing, ','), PSTF_HiresDrawn('WMT')))
    if #missing > 0 then return fail('ground icons not drawn: ' .. table.concat(missing, ',')) end
    frozen = total
    PSTF_LightShot('pst_forever/logs/hground_hd.bmp', 1)
    PSTF_HiresSprites(0)
  end
  if n == 230 then PSTF_LightShot('pst_forever/logs/hground_sd.bmp', 1) end
  if n == 240 then
    local total = drawn()
    PSTF_HiresSprites(1)
    if total ~= frozen then return fail(string.format('drew %d more ground icons with sprites off', total - frozen)) end
  end
  if n == 280 then
    local total = drawn()
    PSTF_Note('hires_ground: ok ' .. PSTF_HiresDrawn('WMT'))
    if total <= frozen then return fail('ground icons stopped being drawn with sprites on') end
    pstfTestTick = nil
  end
end