-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test: area animations light the scene ([lighting] anim_lights, data/animlights.tsv). AR0202 (Mortuary preparation
-- room) has wall torches (AR0202F1). Checks: the torches get lights, the engine draws them (shown > 0), each light stands at
-- its animation's flame (row dx/dy, at least z 40 down, raised in front of the wall the flame is on), some pool lights of the GemRB pipeline were replaced, and with
-- anim_lights 0 (PSTF_LightSet) there are no animation lights: the toggle check.
-- Shots: pst_forever\logs\anim_light_{on,off}.bmp (full size, the torch at the centre), compare with tools/shot_diff.py.
-- Run: tools\launch.ps1 -Save 000700012 -Lua tests\ingame\lighting_anim.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'}
--      -Until 'lighting_anim: ok|TEST FAIL' -Close
local n = 0

local function fail(msg)
  PSTF_Note('TEST FAIL: lighting_anim: ' .. msg)
  pstfTestTick = nil
end

local function field(s, k) return tonumber(string.match(s, k .. '=(%d+)')) end

function pstfTestTick()
  n = n + 1
  if n == 10 then
    PSTF_EvalAs(PSTF_PartyId(0), 'JumpToPoint([1000.2480])', 1)
    PSTF_EvalAs(PSTF_PartyId(0), 'Explore()')
  end
  if n >= 10 and n % 5 == 0 then PSTF_CenterAt(1002, 2224) end  -- the torch's flame
  if n == 40 then
    local s = PSTF_LightAnim()
    PSTF_Note('lighting_anim: on: ' .. s)
    local lights, shown, pools = field(s, 'lights'), field(s, 'shown'), field(s, 'pools')
    if field(s, 'rows') < 100 then return fail('animlights.tsv not loaded: ' .. s) end
    if not s:find('AR0202F1') then return fail('no torch light in AR0202: ' .. s) end
    if lights < 5 then return fail('only ' .. lights .. ' animation lights') end
    if shown == 0 then return fail('no torch is drawn by the engine') end
    if pools == 0 then return fail('no pool light was replaced by a torch') end
    if field(s, 'seated') == 0 then return fail('no light raised in front of its wall') end
    for i = 0, lights - 1 do
      local x, y, z, r, st, on, bam = string.match(PSTF_LightAnim(i), '(%-?%d+) (%-?%d+) (%d+) (%d+) ([%d.]+) (%d) (%w+)')
      if bam == 'AR0202F1' and (tonumber(z) < 40 or tonumber(r) ~= 220) then
        return fail('torch light ' .. i .. ' is not the table row: z ' .. z .. ' radius ' .. r)
      end
      -- the torch in view hangs on a vat that is 58 px up at its flame: raised to 70 so the wall does not block it
      if tonumber(x) == 1002 and tonumber(z) < 70 then return fail('the torch at 1002 is behind its wall: z ' .. z) end
    end
  end
  if n == 120 then  -- the camera has settled and the area title is gone
    PSTF_LightShot('pst_forever/logs/anim_light_on.bmp', 1)
  end
  if n == 130 then PSTF_LightSet('anim_lights', 0) end  -- a shot is read at the end of a later frame
  if n == 160 then
    local s = PSTF_LightAnim()
    PSTF_Note('lighting_anim: off: ' .. s)
    if field(s, 'lights') ~= 0 then return fail('anim_lights=0 still has animation lights: ' .. s) end
    PSTF_LightShot('pst_forever/logs/anim_light_off.bmp', 1)
  end
  if n == 170 then PSTF_LightSet('anim_lights', 1) end
  if n == 200 then
    local s = PSTF_LightAnim()
    if field(s, 'lights') == 0 then return fail('anim_lights=1 again brought no lights back: ' .. s) end
    PSTF_Note('lighting_anim: ok')
    pstfTestTick = nil
  end
end
