-- SPDX-License-Identifier: GPL-2.0-or-later
-- HD memory on a smaller PC ([hires] cache_mb 0 = auto): a 16 GB laptop with integrated graphics closed the game with
-- every HD pack on (Nexus 2026-12-18: the 6 GB cache's effects preload ran it out of memory). This runs as that PC:
-- PSTF_MEM_FAKE gives the auto size its numbers, -MemLimitMB its limit. The game must live through the effects preload
-- and 20 s more, and auto must have picked the integrated-graphics size.
--   tools\launch.ps1 -Save 000000126 -MemLimitMB 7000 -Lua tests\ingame\hires_memory.lua -Env @{PSTF_TEST_TICK='1';
--     PSTF_TBC_NOFIGHT='1'; PSTF_MEM_FAKE='free=9500,total=16000,gpu=0,shared=1'} -Until 'hires_memory: ok|TEST FAIL' -Close
-- Toggle check: tools\with_ini.ps1 -Set 'hires.cache_mb=6100' -Run { <the same> } -> launch.ps1 says the game closed by
-- itself, exit code 0xC0000409 (the 0.2.5 crash). Not 6144: that is the old default, which the upgrade turns into auto.
local n, phase, t0 = 0, 'wait', 0
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) pstfTestTick = nil end
local function field(s, k) return tonumber(string.match(s, k .. '=(%-?[%d%.]+)')) end
function pstfTestTick()
  n = n + 1
  if phase == 'wait' and n % 60 == 0 then
    local p = PSTF_HiresPreload()
    if field(p, 'fx') == 1 and field(p, 'fx_s') == 0 then
      if n > 6000 then return fail('the effects preload did not finish: ' .. p) end
      return
    end
    PSTF_Note('hires_memory: preload done at tick ' .. n .. ': ' .. p)
    if field(p, 'auto') == 1 and field(p, 'shared') == 1 and field(p, 'cache') > 2304 then
      return fail('auto picked more than the integrated-graphics size: ' .. p)
    end
    if field(p, 'used') > field(p, 'cache') then return fail('the cache is over its size: ' .. p) end
    phase, t0 = 'hold', n
  end
  if phase == 'hold' and n == t0 + 600 then
    local p = PSTF_HiresPreload()
    PSTF_Note('hires_memory: ok ' .. p)
    pstfTestTick = nil
  end
end
