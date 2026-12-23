-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test: three small UI additions (AR0202, the Mortuary preparation room with its shelves).
-- 1. Baldur.lua "Allow Spacebar In Dialog" from the in-game panel: the engine's field and Baldur.lua's store change.
-- 2. Reveal details ([menu] reveal_button): a real click on the magnifier above the bar turns the engine's highlight on,
--    the containers are outlined (container colours: the darker grey when empty), a second click turns it off.
-- 3. The engine's Quickloot bar toggles without moving the combat mode button: it stays at its own place in both
--    layouts (BG3: left of the centred 690 px bar; classic: right of it, clear of the wider formations bar too). The classic group (hotbar,
--    turn strip, End Turn) lifts above the open bar so none of it is obscured; the Reveal magnifier sits right of
--    the plaque, centre on the bar's (above it only on a screen too narrow). Skipped with turn-based combat off.
-- 4. The Empty hint's menu side: with pstfCtnEmpty set the way the DLL's tick sets it, the label in PSTF_REVEAL says
--    'Empty' beside the cursor, and hides again when pstfCtnEmpty is cleared; with the container colours off a hint
--    up is gone too (the stuck-hint fix: the hint has its own tick, so the next tick clears it even with the
--    colours off). The engine's own hover (the real cursor over an empty container) is checked in game by hand: log
--    `locks: container X empty under the cursor: ...`.
-- Container colours toggle check: with PSTF_ContainerColors(0) every outline is the engine's own colour.
-- Run: tools\launch.ps1 -Save 000700012 -Lua tests\ingame\qol_ui.lua -Env @{PSTF_TEST_TICK='1'; PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1';
--      PSTF_SHOT_DIR='<dir>'; PSTF_SHOT_EVERY_MS='1000'} -Until 'qol_ui: ok|TEST FAIL' -Close
-- Classic bar: the same under tools\with_ini.ps1 -Set 'tbc.bg3_layout=0'; no turn-based combat: -Set 'tbc.enabled=0'.
-- The Empty hint's tick is its own ("container hint", registered with the container colours, not with the rolls):
-- the same run under tools\with_ini.ps1 -Set 'locks.rolls=0' still passes, and n == 95/110 then prove the hint
-- clears (pstfCtnEmpty set, colours off, the hint gone) without the rolls' Tick.
local n, old_space, cc0, mode0, done = 0, nil, nil, nil, false
local SPACE = 'lua:Game Options/Allow Spacebar In Dialog'

local function fail(msg)
  PSTF_Note('TEST FAIL: qol_ui: ' .. msg)
  if old_space then PSTF_OptSet(SPACE, old_space) end
  done = true
end

local function overlap(a, b)
  return a[1] < b[1] + b[3] and b[1] < a[1] + a[3] and a[2] < b[2] + b[4] and b[2] < a[2] + a[4]
end

local function cc()
  local s = PSTF_ContainerColors()
  local on, calls, changed, id, items, eng, col = s:match('(%d) (%d+) (%d+) (%x+) (%-?%d+) (%x+) (%x+)')
  return {on = tonumber(on), calls = tonumber(calls), changed = tonumber(changed), items = tonumber(items), eng = eng, col = col}
end

-- the magnifier's spot, mirroring pstfRevealLayout: 986,0 34x34 over the bar; in the classic bar right of the
-- mode plaque (an 8 px gap instead of touching) with its centre on the Quickloot bar's centre, lifted 40 px above
-- the plaque only where the screen is too narrow for the two side by side
local function magnifierRect()
  local sw, sh = Infinity_GetScreenSize()
  local ox, oy = math.floor((sw - 1024) / 2), sh - 125
  if pstfBg3 == false and pstfModeAt then
    local gx = pstfModeAt[1] + pstfModeAt[3] + 8
    if gx + 34 <= sw - 2 then return {gx, oy - 10, 34, 34} end
    return {ox + 986, oy - 40, 34, 34}
  end
  return {ox + 986, oy, 34, 34}
end
local function revealPoint()
  local r = magnifierRect()
  return r[1] + 17, r[2] + 17
end

local function step()
  if done then return end
  n = n + 1
  if n == 20 and PSTF_PartyId then  -- (tbc probes; without turn-based combat the save's own view has the shelves)
    PSTF_EvalAs(PSTF_PartyId(0), 'JumpToPoint([1000.2480])', 1)
    PSTF_EvalAs(PSTF_PartyId(0), 'Explore()')
  end
  if n >= 20 and n % 5 == 0 and PSTF_PartyId then PSTF_CenterAt(910, 2260) end
  if n == 30 then  -- 1. space bar in dialogue
    old_space = tonumber((PSTF_OptGet(SPACE)))
    if old_space == nil then return fail('no panel row ' .. SPACE) end
    local want = old_space == 1 and 0 or 1
    if PSTF_OptSet(SPACE, want) ~= 1 then return fail('PSTF_OptSet did not apply it') end
    local got = tonumber((PSTF_OptGet(SPACE)))
    local ini = tonumber(Infinity_GetINIValue('Game Options', 'Allow Spacebar In Dialog', -1))
    PSTF_Note(string.format('qol_ui: space bar %d -> %d: engine %s, Baldur.lua %s', old_space, want, tostring(got), tostring(ini)))
    if got ~= want or ini ~= want then return fail('space bar option not applied') end
    PSTF_OptSet(SPACE, old_space)
    old_space = nil
    cc0 = cc()
    if cc0.on ~= 1 then return fail('container colours are off: ' .. PSTF_ContainerColors()) end
  end
  if n == 40 then  -- 2. Reveal details, a real click
    if worldScreen:HighlightEnabled() then return fail('highlight already on') end
    if not pstfRevealShown() then return fail('the Reveal details button is not shown') end
    local x, y = revealPoint()
    PSTF_Input(string.format('move %d %d; wait 100; click 1', x, y))
  end
  if n == 70 then
    if not worldScreen:HighlightEnabled() then return fail('the button click did not turn the highlight on') end
    local c = cc()
    PSTF_Note(string.format('qol_ui: highlight on: %d outlines (%d grey), last %d item(s) %s -> %s', c.calls - cc0.calls,
      c.changed - cc0.changed, c.items, c.eng, c.col))
    if c.calls - cc0.calls < 10 then return fail('no container outlines while highlighting') end
    local want = (c.items == 0 and c.eng == 'FFFF00') and '808080' or c.eng
    if c.col ~= want then return fail('outline colour ' .. c.col .. ' for ' .. c.items .. ' item(s), want ' .. want) end
    PSTF_ContainerColors(0)
    cc0 = cc()
  end
  if n == 90 then
    local c = cc()
    if c.col ~= c.eng then return fail('with container colours off the outline is ' .. c.col .. ', engine ' .. c.eng) end
    PSTF_ContainerColors(1)
    PSTF_Note(string.format('qol_ui: colours off: %d outlines, all the engine colour', c.calls - cc0.calls))
    local x, y = revealPoint()
    PSTF_Input(string.format('move %d %d; wait 100; click 1', x, y))
  end
  if n == 95 then  -- 4. the Empty hint's menu side (the engine's hover is checked in game by hand, see the header)
    if not Infinity_IsMenuOnStack('PSTF_REVEAL') then return fail('PSTF_REVEAL is not on the stack in the world') end
    if pstfEmptyOn() then return fail('the Empty hint is on with no cursor over a container') end
    pstfCtnEmpty = {on = 1, x = 400, y = 300}
    if not pstfEmptyOn() then return fail('pstfEmptyOn did not take the hint') end
    if not pstfEmptyTick() then return fail('pstfEmptyTick did not enable the label') end
    if pstfEmptyText() ~= 'Empty' then return fail('the hint text is ' .. tostring(pstfEmptyText())) end
    pstfCtnEmpty = nil
    pstfEmptyTick()
    if pstfEmptyOn() then return fail('the hint stayed on with pstfCtnEmpty cleared') end
    PSTF_Note('qol_ui: Empty hint logic ok: text ' .. pstfEmptyText() .. ', on and off with pstfCtnEmpty')
    -- the stuck-hint fix: a hint up when the colours go off must not stay (the DLL's tick clears it; checked at n == 110)
    pstfCtnEmpty = {on = 1, x = 400, y = 300}
    PSTF_ContainerColors(0)
  end
  if n == 110 then
    if pstfCtnEmpty ~= nil then return fail('the Empty hint stayed on with the container colours off') end
    PSTF_ContainerColors(1)
    PSTF_Note('qol_ui: colours off with a hint up: the hint is gone; colours back on')
  end
  if n == 120 then
    if worldScreen:HighlightEnabled() then return fail('a second click did not turn the highlight off') end
    if not pstfModeAt then
      PSTF_Note('qol_ui: no combat mode button (turn-based combat off): Quickloot step skipped')
      PSTF_Note('qol_ui: ok')
      done = true
      return
    end
    mode0 = {pstfModeAt[1], pstfModeAt[2]}
    worldScreen:StartGroundItems()  -- 3. the Quickloot bar
  end
  if n == 150 then
    local sw, sh = Infinity_GetScreenSize()
    local ql = pstfQuickLootRect(sw, sh)
    if not ql then return fail('the Quickloot bar did not open') end
    local m = pstfModeAt
    PSTF_Note(string.format('qol_ui: Quickloot %d,%d %dx%d, mode button %d,%d %dx%d', ql[1], ql[2], ql[3], ql[4], m[1], m[2], m[3], m[4]))
    if overlap(ql, m) then return fail('the mode button overlaps the Quickloot bar') end
    if mode0 and (m[1] ~= mode0[1] or m[2] ~= mode0[2]) then
      return fail(string.format('the mode button moved while the Quickloot bar was open: %d,%d -> %d,%d',
        mode0[1], mode0[2], m[1], m[2]))
    end
    -- the Reveal magnifier keeps a gap from the plaque (classic: right of it; BG3 has nothing near it)
    if pstfBg3 == false then
      local mag = magnifierRect()
      if overlap(mag, m) then return fail('the Reveal magnifier touches the mode button') end
      PSTF_Note(string.format('qol_ui: magnifier %d,%d %dx%d, mode button %d,%d: a gap between them',
        mag[1], mag[2], mag[3], mag[4], m[1], m[2]))
      -- the rest of the group lifts above the open bar: End Turn's bottom (derived from the hotbar top)
      -- stays clear of the bar's top, so nothing of it is obscured
      local rows = math.max(1, math.ceil(#pstfBar / 18))
      local etBottom = pstfBarTopY + 8 + rows * 44 + 42
      if etBottom > ql[2] then
        return fail(string.format('End Turn is still under the Quickloot bar: bottom %d, bar top %d', etBottom, ql[2]))
      end
      PSTF_Note(string.format('qol_ui: Quickloot open, End Turn bottom %d clears the bar top %d', etBottom, ql[2]))
    end
    worldScreen:StopGroundItems()
  end
  if n == 180 then
    local sw, sh = Infinity_GetScreenSize()
    if pstfQuickLootRect(sw, sh) then return fail('the Quickloot bar did not close') end
    local m = pstfModeAt
    local back = pstfBg3 and (m[2] == sh - 85 - 24) or (m[2] == sh - 128 + 2)
    if not back then return fail('the mode button did not go back: y ' .. m[2]) end
    if pstfBg3 == false then
      -- the group that lifted above the open bar is back in place
      local rows = math.max(1, math.ceil(#pstfBar / 18))
      if pstfBarTopY ~= sh - 128 - 8 - rows * 44 then
        return fail('the group did not come back down: hotbar top ' .. pstfBarTopY)
      end
    end
    PSTF_Note('qol_ui: ok')
    done = true
  end
end
-- with turn-based combat the tbc tick drives it (PSTF_TEST_TICK); without it, PSTF_DLG_TEST's per-frame call
pstfTestTick = step
function pstfDlgTest() if not PSTF_TbcState then step() end end
