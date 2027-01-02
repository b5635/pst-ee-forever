-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test for confusion's status visual (issue #7, `[statusfx] confusion`).
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\statusfx_confusion.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'statusfx_confusion: ok|TEST FAIL' -Close -Timeout 240
-- 1. The real Confusion spell (SPWI402, saves made hopeless) on two party members: STATE 0x80000000 on both, the
--    engine's PFG2CONF ring on both, and the spell's pulsing colour glow (op 9) gone at once.
-- 2. One of them loses the spell early (PSTF_Unapply): its ring stops, the other's keeps going.
-- 3. `statusfx.confusion` switched off from the options panel (live): the ring stops while the state stays;
--    switched on again: it comes back. That is the toggle check.
-- Shots: pst_forever/logs/statusfx_confusion_{on,one,off}.bmp
local function fail(msg)
  if PSTF_OptSet then PSTF_OptSet('statusfx.confusion', 1) end
  PSTF_Note('TEST FAIL: ' .. msg)
  pstfTestTick = nil
end
local n, a, b, late, ready = 0, nil, nil, 0, 0
local own = {}  -- the glow a creature has anyway (Dak'kon's blade)
local function glows() return PSTF_HasEffect(a, 9, 1) ~= own[a] or PSTF_HasEffect(b, 9, 1) ~= own[b] end
local function on(id) local names, parts, bits = PSTF_StatusFxOn(id) return names or '', parts or 0, bits or 0 end
local function has(list, name) return (',' .. list .. ','):find(',' .. name .. ',', 1, true) ~= nil end
local function confused(id) return math.floor(PSTF_State(id, 1) / 0x80000000) % 2 == 1 end
local function bg2(quiet) local s = PSTF_StatusFxBg2 and PSTF_StatusFxBg2(quiet and 1 or 0) or '' return tonumber(s:match('H(%d+)')) or 0, tonumber(s:match('C(%d+)')) or 0, s end

function pstfTestTick()
  n = n + 1
  if n == 3 then
    local party = {}
    for s = 0, 7 do
      local id = PSTF_PartyId(s)
      if id ~= -1 then party[#party + 1] = id end
    end
    if #party < 3 then return fail('need 3 party members, have ' .. #party) end
    a, b = party[2], party[3]
    PSTF_OptSet('statusfx.confusion', 1)
    PSTF_EvalAs(a, 'ChangeStat(Myself,SAVEVSSPELL,30,SET)')
    PSTF_EvalAs(b, 'ChangeStat(Myself,SAVEVSSPELL,30,SET)')
    return
  end
  if n == 8 then
    own[a], own[b] = PSTF_HasEffect(a, 9, 1), PSTF_HasEffect(b, 9, 1)
    PSTF_EvalAs(a, 'ApplySpellRES("SPWI402",Myself)')
    PSTF_EvalAs(b, 'ApplySpellRES("SPWI402",Myself)')
    return
  end
  -- The confusion comes a few seconds after the spell's first effects: wait for it and for the rings to fill.
  -- The spell has several glow pulses, one starting after the other, each about 250 ticks long; each is cut as it starts,
  -- so none is left soon after the last has begun.
  if n == 30 and late < 400 then
    late = late + 1
    local _, c = bg2(1)
    local rings = confused(a) and confused(b) and c >= 2
    ready = rings and not glows() and ready + 1 or 0
    if ready < 6 then n = 29 return end
  end
  if n == 30 then
    local fa, pa = on(a)
    local fb, pb = on(b)
    local h, c, style = bg2()
    PSTF_Note(string.format('statusfx_confusion: A "%s" %d particles, B "%s" %d particles, %s', fa, pa, fb, pb, style))
    PSTF_StatusFxEffects(a)  -- logged: what the spell put on
    PSTF_StatusFxEffects(b)
    PSTF_Note(string.format('statusfx_confusion: glow A %d B %d after %d ticks', PSTF_HasEffect(a, 9, 1), PSTF_HasEffect(b, 9, 1), late))
    if not confused(a) or not confused(b) then return fail('Confusion did not confuse both (saves?)') end
    if c ~= 2 or h ~= 0 then return fail('no engine BG2 confusion ring on both creatures: ' .. style) end
    if pa > 0 or pb > 0 or has(fa, 'confuse') or has(fb, 'confuse') then
      return fail('statusfx confusion particles are still on under bg2: ' .. fa .. ' ' .. fb)
    end
    if glows() then
      return fail("Confusion's pulsing glow still runs (it should end at once with the rings on)")
    end
    PSTF_LightShot('pst_forever/logs/statusfx_confusion_on.bmp')
    PSTF_Unapply(a, 'SPWI402')  -- removed early
    return
  end
  if n == 40 then
    local fa = on(a)
    local _, c, style = bg2()
    if confused(a) then return fail('PSTF_Unapply did not end the confusion') end
    if c ~= 1 then return fail('the other engine BG2 confusion ring is off too: ' .. style) end
    if has(fa, 'confuse') then return fail('statusfx confusion particle still on after the spell ended') end
    PSTF_LightShot('pst_forever/logs/statusfx_confusion_one.bmp')
    if PSTF_OptSet('statusfx.confusion', 0) ~= 1 then return fail('statusfx.confusion is not live') end
    return
  end
  if n == 50 then
    local _, c, style = bg2()
    if not confused(b) then return fail('switching the visual off changed the confusion itself') end
    if c ~= 0 then return fail('engine BG2 confusion ring still on with statusfx.confusion=0: ' .. style) end
    PSTF_LightShot('pst_forever/logs/statusfx_confusion_off.bmp')
    PSTF_OptSet('statusfx.confusion', 1)
    return
  end
  if n == 60 then
    local _, c, style = bg2()
    if c ~= 1 then return fail('engine BG2 confusion ring did not come back with statusfx.confusion=1: ' .. style) end
    PSTF_Unapply(b, 'SPWI402')
    PSTF_Note('statusfx_confusion: ok')
    pstfTestTick = nil
  end
end
