-- SPDX-License-Identifier: GPL-2.0-or-later
-- White squares in the Linux game: a flush of ours with nothing queued left the engine with a wrong "last draw", and the next plain
-- black fill came out white. Ignus must be in view (his glow is re-drawn every frame).
--   Linux:   tools/linux/launch.sh GAME --home HOME --save 000000126 --lua tests/ingame/flush_guard.lua --until 'flush_guard: ok|TEST FAIL' --close
--   Windows: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\flush_guard.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'}
--            -Until 'flush_guard: ok|TEST FAIL' -Close
-- Env PSTF_TEST_TICK=1, PSTF_TBC_NOFIGHT=1. Its second half switches the guard off: the toggle check.
local n, empty0, spoiled0, empty1, spoiled1 = 0, 0, 0, 0, 0
local windows = string.match(PSTF_ScratchQuad(), 'base=14601AEC0')
local function done(t) PSTF_FlushGuard(1) pstfTestTick = nil PSTF_Note(t) end
function pstfTestTick()
  n = n + 1
  if n == 20 then
    empty0, spoiled0 = PSTF_FlushGuard()
  elseif n == 50 then
    empty1, spoiled1 = PSTF_FlushGuard(0)
    if windows then return done('flush_guard: ok (Windows: its flush looks for itself)') end
    if empty1 == empty0 then return done('TEST FAIL flush_guard: no empty flush came up, nothing was tested') end
    if spoiled1 ~= spoiled0 then return done('TEST FAIL flush_guard: ' .. (spoiled1 - spoiled0) .. ' flushes spoiled the draw state') end
  elseif n == 80 then
    local _, s = PSTF_FlushGuard(1)
    if s == spoiled1 then return done('TEST FAIL flush_guard: with the guard off nothing was spoiled either') end
    done(string.format('flush_guard: ok (%d empty flushes skipped; guard off: %d spoiled the draw state)', empty1 - empty0, s - spoiled1))
  end
end
