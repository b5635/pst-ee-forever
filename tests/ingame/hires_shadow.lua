-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test for creatures whose floor shadow is not palette entry 1 (data/bamshadow.tsv): the plain abishai and Ebb
-- Creakknees stand next to the green and the red abishai, and none of them has the black blob. Full-size shots in
-- pst_forever\logs: hds_shadow_<hd|sd>.bmp (sd = the engine's own sprite, its blob hidden the same way).
-- Run: tools\with_ini.ps1 -Set 'hires.sprites=1' -Run { tools\launch.ps1 -Save 000000126 -Lua tests\ingame\hires_shadow.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'hires_shadow: ok|TEST FAIL' -Close }
local CRES = {'ABISHAB', 'ABISHAG', 'ABISHAR', 'EBB'}
local n, tno, sx, sy, old, new = 0, nil, 0, 0, {}, {}

local function fail(msg)
  PSTF_Note('TEST FAIL: ' .. msg)
  pstfTestTick = nil
end

local function ids()
  local t = {}
  for id in string.gmatch(PSTF_ActorRefs(), '(%-?%d+),%-?%d+;') do t[#t + 1] = tonumber(id) end
  return t
end

function pstfTestTick()
  n = n + 1
  if n == 10 then
    tno = PSTF_PartyId(0)
    sx, sy = PSTF_SpritePos(tno, 1)
    for _, id in ipairs(ids()) do old[id] = true end
    local rows = PSTF_LightBamShadow()
    if rows ~= 59 then return fail('bamshadow.tsv rows ' .. tostring(rows)) end
  end
  if n >= 12 and n < 12 + 4 * #CRES and (n - 12) % 4 == 0 then
    local i = (n - 12) / 4 + 1
    PSTF_EvalAs(tno, string.format('CreateCreature("%s",[%d.%d],%d)', CRES[i], sx - 260 + 110 * i, sy + 60, i % 2 * 4))
  end
  if n == 40 then
    for _, id in ipairs(ids()) do if not old[id] then new[#new + 1] = id end end
    if #new ~= #CRES then return fail(#new .. ' creatures appeared, expected ' .. #CRES) end
    for _, id in ipairs(new) do PSTF_EvalAs(id, 'ChangeAIScript("",0)', 1) PSTF_EvalAs(id, 'ClearAllActions()', 1) end
    PSTF_CenterOn(tno)
  end
  if n == 70 then PSTF_LightShot('pst_forever/logs/hds_shadow_hd.bmp', 1) PSTF_HiresSprites(0) end
  if n == 71 then PSTF_LightShot('pst_forever/logs/hds_shadow_sd.bmp', 1) PSTF_HiresSprites(1) end
  if n == 75 then
    local _, draws = PSTF_LightBamShadow()
    if draws < 100 then return fail('only ' .. draws .. ' draws had their palette put right') end
    local s = PSTF_HiresSprites()
    PSTF_Note('hires_shadow: ok palette fixed in ' .. draws .. ' draws; ' .. s)
    pstfTestTick = nil
  end
end
