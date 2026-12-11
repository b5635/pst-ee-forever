-- SPDX-License-Identifier: GPL-2.0-or-later
-- Audit of every setting the in-game options panel shows: each one marked "takes effect at once" is switched
-- (a switch flipped, a number to its far end) while a turn-based fight runs, held 40 ticks with hits, gore and
-- status effects going on, then put back; each one marked "after a restart" must save and be put back. A setter
-- that faults turns its module off (log "faulted") or crashes the game: launch.ps1 stops at "CRASH (".
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\options_audit.lua -Env @{PSTF_TEST_TICK='1';
--      PSTF_TBC_AUTOPARTY='1'} -Until 'options_audit: ok|TEST FAIL' -Close -Timeout 900
-- Off-to-on direction: the same under tools\with_ini.ps1 -Set (every live switch 0), see docs in CLAUDE.md.
local function fail(msg) PSTF_Note('TEST FAIL: options_audit: ' .. msg) pstfTestTick = nil end
if not PSTF_OptRows then fail('no PSTF_OptRows: the options panel is off') return end

local rows = {}
for id, num, lo, hi, live in string.gmatch(PSTF_OptRows(0), '([^:;]+):(%d):(%-?%d+):(%-?%d+):(%d);') do
  rows[#rows + 1] = {id = id, num = num == '1', lo = tonumber(lo), hi = tonumber(hi), live = live == '1'}
end
PSTF_Note('options_audit: ' .. #rows .. ' rows')

local n, at, i, phase = 0, 0, 0, 'start'
local restart = {}
local enemy, fights = -1, 0
local flipped, saved, keep = 0, 0, nil
local HOLD = 40

local function other(r, v)
  if not r.num then return v == 1 and 0 or 1 end
  return v ~= r.hi and r.hi or r.lo
end

local function stir()  -- something for each module to draw or decide while the setting is switched
  if enemy >= 0 then
    if PSTF_GoreHit then PSTF_GoreHit(enemy, 2) end
    if PSTF_StatusFxHit then PSTF_StatusFxHit(enemy, 8, 6) end
  end
end

local function newFight()
  enemy = PSTF_MakeEnemyNearest()
  if enemy == -1 then fail('no creature to make hostile') return end
  PSTF_SetHp(enemy, 900, 900)
  local x, y = PSTF_SpritePos(enemy)
  C:Eval('MoveToPoint([' .. math.floor(x) .. '.' .. math.floor(y + 40) .. '])', 0)
  fights = fights + 1
  PSTF_Note('options_audit: fight ' .. fights .. ' against ' .. enemy)
end

function pstfTestTick()
  n = n + 1
  if n == 20 then newFight() end
  if n < 120 then return end
  if n % 300 == 0 and PSTF_TbcCurrent() == -1 then newFight() end
  if n % 10 == 0 then stir() end
  if phase == 'start' or (phase == 'back' and n - at >= 10) then
    i = i + 1
    while rows[i] and not rows[i].live do  -- restart rows: saved now, put back at once
      local r = rows[i]
      local v = tonumber((PSTF_OptGet(r.id))) or 0
      local st = PSTF_OptSet(r.id, other(r, v))
      if st ~= 2 then fail(r.id .. ': a restart setting gave status ' .. tostring(st)) return end
      PSTF_OptSet(r.id, v)
      if tonumber((PSTF_OptGet(r.id))) ~= v then fail(r.id .. ': not put back') return end
      saved = saved + 1
      restart[#restart + 1] = r.id
      i = i + 1
    end
    local r = rows[i]
    if not r then
      local pend = PSTF_OptPending()
      if pend ~= 0 then fail(pend .. ' setting(s) still differ from what runs') return end
      PSTF_Note('options_audit: after a restart: ' .. table.concat(restart, ' '))
      PSTF_Note(string.format('options_audit: %d live settings switched and put back, %d restart settings saved and put back, %d fights',
        flipped, saved, fights))
      PSTF_Note('options_audit: ok')
      pstfTestTick = nil
      return
    end
    keep = tonumber((PSTF_OptGet(r.id))) or 0
    local to = other(r, keep)
    local st = PSTF_OptSet(r.id, to)
    if st ~= 1 then fail(r.id .. ': marked live but gave status ' .. tostring(st)) return end
    PSTF_Note('options_audit: ' .. r.id .. ' ' .. keep .. ' -> ' .. to .. ' (fight ' .. tostring(PSTF_TbcCurrent() ~= -1) .. ')')
    phase, at = 'held', n
  elseif phase == 'held' and n - at >= HOLD then
    local r = rows[i]
    if PSTF_OptSet(r.id, keep) ~= 1 then fail(r.id .. ': could not put it back') return end
    if tonumber((PSTF_OptGet(r.id))) ~= keep then fail(r.id .. ': not put back') return end
    flipped = flipped + 1
    phase, at = 'back', n
  end
end
