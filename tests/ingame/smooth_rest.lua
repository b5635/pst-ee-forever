-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test: with [smooth] interpolation=1 a creature that has finished walking is drawn exactly where the
-- engine has it, from the moment it stops until long after. Before the fix the walk's accumulators (kept by the
-- engine after the walk) put the Nameless One one pixel past his position, down after a walk down the screen,
-- until his walk state cleared up to a second later and he hopped back up (player report, Dec 24 2026).
-- Two walks, down-left then back up-right; after each, 75 ticks (2.5 s at fps 30) of shown == engine position.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\smooth_rest.lua -Env @{PSTF_TEST_TICK='1'}
--      -Until 'smooth_rest: ok|TEST FAIL' -Close -Timeout 150
local id = PSTF_PartyId(0)
if id == -1 then
  PSTF_Note('TEST FAIL: no party leader')
  return
end
local x0, y0 = PSTF_SpritePos(id)
local legs = {{x0 - 150, y0 + 170}, {x0, y0}}
local leg, ticks, still, rest, off, worst = 0, 0, 0, 0, 0, ''
local px, py = x0, y0

local function walk()
  leg = leg + 1
  ticks, still, rest = 0, 0, 0
  local p = legs[leg]
  PSTF_EvalAs(id, 'MoveToPoint([' .. math.floor(p[1]) .. '.' .. math.floor(p[2]) .. '])', 1)
end
walk()

function pstfTestTick()
  ticks = ticks + 1
  local x, y, _, _, _, path = PSTF_SpritePos(id, 1)
  if ticks > 400 then
    PSTF_Note('TEST FAIL: walk ' .. leg .. ' never came to rest (at ' .. x .. ',' .. y .. ')')
    pstfTestTick = nil
    return
  end
  -- At rest: no path and the same pixel for 6 ticks (past the last step's slide).
  if path == 0 and x == px and y == py and ticks > 10 then still = still + 1 else still = 0 end
  px, py = x, y
  if still < 6 then return end
  rest = rest + 1
  local sx, sy = PSTF_SmoothShown(id)
  if sx ~= x or sy ~= y then
    off = off + 1
    if worst == '' then
      worst = 'walk ' .. leg .. ', ' .. rest .. ' ticks into the rest: drawn at ' .. sx .. ',' .. sy .. ', engine ' .. x .. ',' .. y
    end
  end
  if rest < 75 then return end
  if leg < #legs then
    walk()
    return
  end
  pstfTestTick = nil
  if off > 0 then
    PSTF_Note('TEST FAIL: drawn off its engine position on ' .. off .. ' resting ticks (' .. worst .. ')')
  else
    PSTF_Note('smooth_rest: ok, ' .. #legs .. ' walks, drawn where the engine has it on every resting tick')
  end
end
