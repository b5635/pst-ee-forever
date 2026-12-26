-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test for HD creature sprites ([hires] sprites=1): the unarmed Nameless One walks, runs and stands on his
-- .HDS frames, nothing fails to load, and switching them off stops our draws. Full-size shots in pst_forever\logs:
-- hds_<walk|run|stand>_<hd|sd>.bmp, the sd one a frame after the hd one (PSTF_HiresSprites(0)).
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\hires_sprites.lua -Env @{PSTF_TEST_TICK='1';
--      PSTF_TBC_NOFIGHT='1'} -Until 'hires_sprites: ok|TEST FAIL' -Close
local n, tno, sx, sy = 0, nil, 0, 0

local function fail(msg)
  PSTF_Note('TEST FAIL: ' .. msg)
  pstfTestTick = nil
end

local function field(s, k) return tonumber(string.match(s, k .. '=(%-?%d+)')) end

-- A shot reads the frame on screen: switch, let frames pass, shoot.
local function pair(at, name)
  if n == at then PSTF_LightShot('pst_forever/logs/hds_' .. name .. '_hd.bmp', 1) PSTF_HiresSprites(0) end
  if n == at + 1 then PSTF_LightShot('pst_forever/logs/hds_' .. name .. '_sd.bmp', 1) PSTF_HiresSprites(1) end
end

local before
function pstfTestTick()
  n = n + 1
  if n == 5 then
    PSTF_EvalAs(PSTF_PartyId(0), 'SelectWeaponAbility(10,0)')  -- fists: each weapon set has its own BAMs
  end
  if n == 30 then
    tno = PSTF_PartyId(0)
    sx, sy = PSTF_SpritePos(tno)
    PSTF_CenterOn(tno)
    before = PSTF_HiresSprites()
    if field(before, 'on') ~= 1 then return fail('HD sprites are off: ' .. before) end
    PSTF_EvalAs(tno, string.format('MoveToPoint([%d.%d])', sx + 160, sy + 60))
  end
  pair(60, 'walk')
  if n == 180 then PSTF_Input(string.format('world %d %d; wait 60; click 1', sx - 160, sy + 100)) end  -- Always Run
  pair(205, 'run')
  if n == 205 then
    local s = PSTF_HiresSprites()
    PSTF_Note('moving on ' .. (string.match(s, 'last=(%w+)') or '?'))
    -- The replacement re-draws the engine's quad after a batch flush: it needs the scratch-surface
    -- region from the engine's own reference (0.1.9 crashed writing it to address 0).
    local q = PSTF_ScratchQuad()
    if not (string.match(q, 'base=14601AEC0') or string.match(q, 'base=%x+BE0 ')) then  -- Torment.exe | the Linux game (F18BE0)
      return fail('scratch quad: ' .. q) end
  end
  if n == 395 then PSTF_CenterOn(tno) end
  pair(400, 'stand')
  if n == 410 then
    local s = PSTF_HiresSprites()
    if field(s, 'draws') <= field(before, 'draws') then return fail('no HD sprite drawn: ' .. s) end
    if field(s, 'failed') ~= 0 or field(s, 'mismatch') ~= 0 then return fail('frames refused: ' .. s) end
    if field(s, 'loads') < 10 then return fail('the walk used fewer than 10 HD frames: ' .. s) end
    PSTF_HiresSprites(0)
  end
  if n == 415 then before = PSTF_HiresSprites() end
  if n == 430 then
    local s = PSTF_HiresSprites()
    if field(s, 'draws') ~= field(before, 'draws') then return fail('still drawing with sprites off: ' .. s) end
    PSTF_Note('hires_sprites: ok ' .. PSTF_HiresSprites(1) .. ' ' .. PSTF_ScratchQuad())
    pstfTestTick = nil
  end
end
