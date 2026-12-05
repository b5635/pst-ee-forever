-- SPDX-License-Identifier: GPL-2.0-or-later
-- Conditions ([tbc] conditions, src/modules/tbc/conditions.h) and the paralysis pulse ([statusfx] paralysis).
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\conditions.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1';
--      PSTF_SHOT_DIR='<dir>'; PSTF_SHOT_EVERY_MS='400'} -Until 'conditions: ok|TEST FAIL' -Close
-- 1. Hold (op 109), sleep (op 39) and stun (op 45) for 8 s on three party members, with no spell behind them: "Paralyzed",
--    "Unconscious", "Stunned" over them, the same on the hover card; only the paralyzed one pulses.
-- 2. They run out: each name is shown struck through, the pulse ends.
-- 3. A Hive bystander, no fight: the hold shows over it too.
-- 4. Horror (SPWI213) on a member whose saves are hopeless: "Panic", and no line with the spell's own name.
-- Shots: pst_forever/logs/cond_{on,low,off}.bmp, the hover card in PSTF_SHOT_DIR.
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) pstfTestTick = nil end
local n, party = 0, {}
local want = {}      -- id -> its line's text
local on, off = {}, {}
local thug, horror, ended = -1, nil, nil
local PANIC = '@59826'

local function scan()
  for i = 1, 24 do
    local shown, x, y, a, strike, kind, cnt, t = PSTF_CombatText(i)
    if shown == 1 and (kind == 5 or kind == 6) then
      local id = select(8 + 2 * 4, PSTF_CombatText(i))
      local key = id .. t
      if kind == 5 then on[key] = true elseif strike >= 1 then off[key] = true end
    end
  end
end
local function shot(name) PSTF_LightShot('pst_forever/logs/cond_' .. name .. '.bmp') end

function pstfTestTick()
  n = n + 1
  if n == 3 then
    for s = 0, 7 do
      local id = PSTF_PartyId(s)
      if id ~= -1 then party[#party + 1] = id end
    end
    if #party < 4 then return fail('need four party members') end
    return
  end
  if n > 3 then scan() end
  if n == 40 then  -- a creature just met is quiet for a second
    PSTF_StatusFxApply(party[1], 109, 0, 2, 8)
    PSTF_StatusFxApply(party[2], 39, 0, 0, 8)
    PSTF_StatusFxApply(party[3], 45, 0, 0, 8)
    want = {[party[1]] = 'Paralyzed', [party[2]] = '@106753', [party[3]] = '@59830'}
    return
  end
  if n == 56 then shot('on') end
  if n == 64 then
    for id, t in pairs(want) do
      if not on[id .. t] then return fail('no line "' .. t .. '" over ' .. string.format('%X', id)) end
    end
    local c1, c2, c3 = PSTF_Conditions(party[1]), PSTF_Conditions(party[2]), PSTF_Conditions(party[3])
    if not c1:find('^#Paralyzed ') then return fail('card of the paralyzed one: ' .. c1) end
    if not c2:find('^#Unconscious ') then return fail('card of the sleeper: ' .. c2) end
    if not c3:find('^#Stunned ') then return fail('card of the stunned one: ' .. c3) end
    local is, count, marks, frames, ids = PSTF_StatusFxPulse()
    if count ~= 1 or ids ~= tostring(party[1]) then return fail('pulse on "' .. ids .. '", wanted the paralyzed one only') end
    if marks == 0 or frames == 0 then return fail('the pulse is not drawn: marks ' .. marks .. ' frames ' .. frames) end
    local x, y = PSTF_SpritePos(party[1])
    PSTF_HoverAt(math.floor(x), math.floor(y))
    return
  end
  if n == 68 then shot('low') end
  if n == 110 then
    if not (pstfHov and pstfHov.on and pstfHov.icons and pstfHov.icons[1]) then return fail('no status under the health bar') end
    if pstfHovIconName(1) ~= 'Paralyzed' then return fail('health bar status: ' .. tostring(pstfHovIconName(1))) end
    PSTF_HoverAt(-1, -1)
    return
  end
  if n > 110 and not ended then  -- the effects run out on the world clock (8 s)
    local missing
    for id, t in pairs(want) do if not off[id .. t] then missing = t end end
    if missing then
      if n > 800 then return fail('"' .. missing .. '" was not struck through when it ended') end
      return
    end
    ended = n
    local _, count = PSTF_StatusFxPulse()
    if count ~= 0 then return fail('the pulse goes on after the paralysis') end
    shot('off')
    thug = PSTF_MakeEnemyNearest()  -- NOFIGHT: no fight starts
    if thug == -1 then return fail('no bystander') end
    PSTF_StatusFxApply(thug, 109, 0, 2, 20)
    horror = party[4]
    PSTF_EvalAs(horror, 'ChangeStat(Myself,SAVEVSSPELL,30,SET)')
    return
  end
  if ended and n == ended + 10 then PSTF_EvalAs(horror, 'ApplySpellRES("SPWI213",Myself)') return end
  if ended and n == ended + 70 then
    if not on[thug .. 'Paralyzed'] then return fail('no line over the paralyzed bystander') end
    local _, _, _, _, ids = PSTF_StatusFxPulse()
    if ids ~= tostring(thug) then return fail('pulse on "' .. ids .. '", wanted the bystander') end
    if not on[horror .. PANIC] then return fail('Horror: no "Panic" line') end
    for key in pairs(on) do
      if key:sub(1, #tostring(horror)) == tostring(horror) and key ~= horror .. PANIC then return fail('Horror said more: ' .. key) end
    end
    PSTF_Note('conditions: ok')
    pstfTestTick = nil
  end
end
