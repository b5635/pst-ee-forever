-- SPDX-License-Identifier: GPL-2.0-or-later
-- Frame hitches around a fight, everything on as the player has it: three Hive thugs turn hostile, the party (AI) fights
-- them turn by turn, then the world runs on for 900 ticks (30 s) of real time. PSTF_Perf is read before, at the end of the
-- fight and after; every hitch in between is a `perf: hitch` line in the log naming what of ours ran in it.
--   tools\launch.ps1 -Save 000000126 -Lua tests\ingame\perf_fight.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'}
--     -Until 'perf_fight: ok|TEST FAIL' -Close -Timeout 500
-- Fails when the fight never starts or ends, when an animation's HD tables were read on the game thread during the fight
-- (the party turns to new animations together at its start and end: those must have been read ahead), or when our own
-- work in one frame of the fight reached 10 ms. The engine's own hitches (its BAM loads at the fight's start) are logged only.
local n, phase, over_at, sync0 = 0, 'wait', nil, nil
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) pstfTestTick = nil end
local function field(s, k) return tonumber(string.match(s, k .. '=(%-?[%d%.]+)')) end
function pstfTestTick()
  n = n + 1
  if n == 30 then
    PSTF_Note('perf_fight: before ' .. PSTF_Perf(1))
    local id
    for i = 1, 3 do id = PSTF_MakeEnemyNearest() end
    if id == -1 then return fail('no creature to make hostile') end
    local x, y = PSTF_SpritePos(id)
    C:Eval('MoveToPoint([' .. math.floor(x) .. '.' .. math.floor(y + 40) .. '])', 0)
    phase = 'start'
  end
  local poll = n % 15 == 0  -- PSTF_TbcState logs a line per call
  if phase == 'start' and poll and string.find(PSTF_TbcState(), 'running') then
    phase = 'fight'
    sync0 = field(PSTF_HiresSprites(), 'tables_sync')
    PSTF_Note('perf_fight: fight started at tick ' .. n)
  end
  if phase == 'start' and n > 900 then return fail('no fight started') end
  if phase == 'fight' and poll and not string.find(PSTF_TbcState(), 'running') then
    over_at = n
    local p = PSTF_Perf(1)
    PSTF_Note('perf_fight: fight ' .. p)
    if field(p, 'ours_worst') >= 10 then return fail('our work in one frame of the fight: ' .. p) end
    phase = 'end'
  end
  if phase == 'end' and n == over_at + 60 then  -- the party's turn back to standing animations is past
    local s = PSTF_HiresSprites()
    if field(s, 'on') == 1 and field(s, 'tables_sync') ~= sync0 then
      return fail('HD tables read on the game thread in the fight: ' .. s)
    end
    phase = 'after'
  end
  if phase == 'fight' and n > 12000 then return fail('the fight did not end') end
  if phase == 'after' and n == over_at + 900 then
    PSTF_Note('perf_fight: ok after ' .. PSTF_Perf())
    pstfTestTick = nil
  end
end
