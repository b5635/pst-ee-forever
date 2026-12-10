-- SPDX-License-Identifier: GPL-2.0-or-later
-- HD preloading ([hires] preload_area, preload_effects, cache_mb): in the Hive, every creature kind on the map and every
-- effect get into the HD frame cache on their own; then three thugs fight the party and Dak'kon casts Magic Missile, and
-- no HD frame may be loaded on the game thread meanwhile (PSTF_HiresSprites loads= stays: everything drawn was preloaded).
--   tools\launch.ps1 -Save 000000126 -Lua tests\ingame\hires_preload.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'}
--     -Until 'hires_preload: ok|TEST FAIL' -Close -Timeout 500
-- Toggle check: with_ini.ps1 -Set 'hires.preload_area=0','hires.preload_effects=0' fails it (frames loaded in the fight).
local n, phase, t0, loads0, over_at = 0, 'wait', 0, 0, nil
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) pstfTestTick = nil end
local function field(s, k) return tonumber(string.match(s, k .. '=(%-?[%d%.]+)')) end
local function loads() return field(PSTF_HiresSprites(), 'loads') end
function pstfTestTick()
  n = n + 1
  if phase == 'wait' and n % 90 == 0 then
    local p = PSTF_HiresPreload()
    local kinds = string.match(p, 'kinds=(%S*)') or ''
    local area, fx = field(p, 'area') == 1, field(p, 'fx') == 1
    if (not fx or field(p, 'fx_s') > 0) and (not area or kinds ~= '') and field(p, 'queued') == 0 and field(p, 'ready') == 0 then
      if field(p, 'failed') ~= 0 then return fail('files that could not be read: ' .. p) end
      if field(p, 'used') > field(p, 'cache') then return fail('the cache is over its size: ' .. p) end
      local _, k = string.gsub(kinds, ',', '')
      if area and k + 1 < 3 then return fail('fewer than 3 creature kinds on the map: ' .. p) end
      PSTF_Note('hires_preload: ready at tick ' .. n .. ': ' .. p)
      loads0 = loads()
      local id
      for i = 1, 3 do id = PSTF_MakeEnemyNearest() end
      if id == -1 then return fail('no creature to make hostile') end
      local x, y = PSTF_SpritePos(id)
      C:Eval('MoveToPoint([' .. math.floor(x) .. '.' .. math.floor(y + 40) .. '])', 0)
      PSTF_EvalAs(PSTF_FindActor("Dak'kon"), 'SpellNoDec("Morte",2107)')
      phase = 'fight'
      t0 = n
    end
    if n > 9000 then return fail('the preloads did not finish: ' .. p) end
  end
  if phase == 'fight' and n % 15 == 0 and not string.find(PSTF_TbcState(), 'running') and n > t0 + 150 then
    phase = 'end'
    over_at = n
  end
  if phase == 'fight' and n > t0 + 9000 then return fail('the fight did not end') end
  if phase == 'end' and n == over_at + 90 then
    local got = loads() - loads0
    local p = PSTF_HiresPreload()
    PSTF_Note('hires_preload: frames loaded on the game thread in the fight: ' .. got .. ', ' .. p)
    if got > 0 then return fail(got .. ' HD frames were not preloaded: ' .. PSTF_HiresSprites()) end
    if field(p, 'hits') == 0 then return fail('no preloaded frame was drawn') end
    PSTF_Note('hires_preload: ok ' .. PSTF_Perf())
    pstfTestTick = nil
  end
end
