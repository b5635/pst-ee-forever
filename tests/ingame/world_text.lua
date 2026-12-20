-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test: [text] world_size. The texts over the world (the "?" info-point description and the other
-- floating world texts) go through CGameText::SetText, where our detour rewrites the font's base size: 14,
-- the size the interface texts use, with the switch on; the engine's own 10 with it off. The test clicks a
-- real info point (the party jumps next to it first) and reads the size field back through PSTF_WorldText,
-- then flips the switch with the live setter (PSTF_OptSet) and clicks again: the size must follow.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\world_text.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'world_text: ok|TEST FAIL' -Close
local n = 0
local trig, base

local function fail(msg)
  PSTF_Note('TEST FAIL: world_text: ' .. msg)
  pstfTestTick = nil
end

-- PSTF_WorldText() -> installed, on, last size, last zoom, count
local function wtext()
  local installed, on, size, zoom, count = PSTF_WorldText()
  return { installed = installed, on = on, size = size, zoom = zoom, count = count }
end

function pstfTestTick()
  n = n + 1
  if n == 10 then
    local w = wtext()
    if w.installed ~= 1 then return fail('the hook is not installed: [text] world_size off in the ini?') end
    if w.on ~= 1 then return fail('the switch runs off at start: ' .. tostring(w.on)) end
  end
  if n == 20 then
    local id, x, y = PSTF_NearestTrigger()
    if not id or id < 0 then return fail('no info point in this area: run on a save with a "?" spot') end
    trig = { id = id, x = x, y = y }
    PSTF_Note(string.format('world_text: info point %X at %d,%d', id, x, y))
    PSTF_EvalAs(PSTF_PartyId(0), string.format('JumpToPoint([%d.%d])', x - 60, y + 40), 1)
  end
  if n == 55 then PSTF_CenterAt(trig.x, trig.y) end
  if n == 60 then base = wtext().count end
  -- A real mouse click: the engine's own handler (CChitin::ProcessEvents -> OnActionButtonUp) sets the
  -- button state CGameTrigger::OnActionButton checks; PSTF_ClickObject alone does not reach the text.
  if n == 65 then PSTF_Input('world ' .. trig.x .. ' ' .. trig.y .. '; wait 250; click 1') end
  if n == 95 then
    local w = wtext()
    if w.count <= base then return fail('the click set no world text: the info point did not answer?') end
    if w.size ~= 14 then return fail(string.format('the examine text font size is %d, not 14 (zoom %d): the detour did not run', w.size, w.zoom)) end
    if PSTF_OptSet('text.world_size', 0) ~= 1 then return fail('the live switch gave a status other than 1: not registered live?') end
  end
  if n == 105 then PSTF_Input('world ' .. trig.x .. ' ' .. trig.y .. '; wait 250; click 1') end
  if n == 135 then
    local w = wtext()
    if w.size ~= 10 then return fail(string.format('with the switch off the size is %d, not 10: the live setter did not reach the detour', w.size)) end
    if PSTF_OptSet('text.world_size', 1) ~= 1 then return fail('the switch did not go back on') end
  end
  if n == 145 then
    PSTF_Input('world ' .. trig.x .. ' ' .. trig.y .. '; wait 250; click 1')
  end
  if n == 175 then
    local w = wtext()
    if w.size ~= 14 then return fail('the switch back on did not reach the detour: size ' .. tostring(w.size)) end
    PSTF_Note(string.format('world_text: ok (sizes 14 / 10 / 14, %d SetText calls)', w.count))
    pstfTestTick = nil
  end
end