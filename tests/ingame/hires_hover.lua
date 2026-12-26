-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test: an HD area animation next to a highlighted container keeps its picture. AR0202 (Mortuary preparation
-- room): the torch AR0202F1 behind the 2nd shelf. While the mouse is over the shelf, the engine queues the highlight in its
-- FBO scratch surface; our extra flush before the HD replacement used to leave that surface's texture current, the torch's
-- quad sampled it, the engine picture came out empty and the HD shader erased the flame as "behind a wall".
-- Checks: with the mouse on the shelf, every logged HD effect draw has an engine picture (empty=0) and some re-draws were
-- put right (texfix>0). Then the same with the fix off (PSTF_HiresEffects 4th argument 0) must give empty draws: the toggle check.
-- Shots: pst_forever\logs\hires_hover_{fixed,old}.bmp (torch at about 1470,570 of the full-size shot).
-- Run: tools\launch.ps1 -Save 000700012 -Lua tests\ingame\hires_hover.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'}
--      -Until 'hires_hover: ok|TEST FAIL' -Close
local n, pt = 0, nil

local function fail(msg)
  PSTF_Note('TEST FAIL: hires_hover: ' .. msg)
  pstfTestTick = nil
end

local function field(s, k) return tonumber(string.match(s, k .. '=(%d+)')) end

local base = {}
local function since(s)
  return field(s, 'logged') - (base.logged or 0), field(s, 'empty') - (base.empty or 0), field(s, 'texfix') - (base.texfix or 0)
end

function pstfTestTick()
  n = n + 1
  if n == 20 then
    for id, kind, rest in PSTF_Regions():gmatch('(%-?%d+):(%a+):([^;]*);') do
      if kind == 'box' and rest:find('2nd Shelf') then pt = {PSTF_ObjectPoint(tonumber(id))} end
    end
    if not pt then return fail('no 2nd Shelf container: not AR0202?') end
    PSTF_EvalAs(PSTF_PartyId(0), 'JumpToPoint([1000.2480])', 1)
    PSTF_EvalAs(PSTF_PartyId(0), 'Explore()')
  end
  if n >= 20 and n % 5 == 0 then PSTF_CenterAt(910, 2260) end
  if n == 40 then PSTF_Input('world ' .. pt[1] .. ' ' .. pt[2]) end  -- the shelf lights up
  if n == 70 then
    local s = PSTF_HiresEffects()
    if field(s, 'on') ~= 1 then return fail('HD effects and animations are off: ' .. s) end
    base = {logged = field(s, 'logged'), empty = field(s, 'empty'), texfix = field(s, 'texfix')}
    PSTF_HiresEffects(1, 20, 1, 1)
  end
  if n == 100 then
    local logged, empty, fixed = since(PSTF_HiresEffects())
    PSTF_LightShot('pst_forever/logs/hires_hover_fixed.bmp', 1)
    PSTF_Note(string.format('hires_hover: fixed: %d draws logged, %d empty, %d re-draws put right', logged, empty, fixed))
    if logged < 20 then return fail('only ' .. logged .. ' HD effect draws: no torch in view?') end
    if empty > 0 then return fail(empty .. ' HD effect draws had an empty engine picture') end
    if fixed == 0 then return fail('no re-draw needed its texture put back: the shelf was not highlighted?') end
    local s = PSTF_HiresEffects()
    base = {logged = field(s, 'logged'), empty = field(s, 'empty'), texfix = field(s, 'texfix')}
    PSTF_HiresEffects(1, 20, 1, 0)  -- the old re-draw
  end
  if n == 130 then
    local logged, empty = since(PSTF_HiresEffects(-1, 0, 1, 1))
    PSTF_LightShot('pst_forever/logs/hires_hover_old.bmp', 1)
    PSTF_Note(string.format('hires_hover: old: %d draws logged, %d empty', logged, empty))
    -- The Linux engine leaves the picture on the other surface too: the old way loses nothing there.
    local windows = string.match(PSTF_ScratchQuad(), 'base=14601AEC0')
    if windows and empty == 0 then return fail('the old re-draw lost no picture: the test no longer sees the bug') end
    PSTF_Note('hires_hover: ok')
    pstfTestTick = nil
  end
end
