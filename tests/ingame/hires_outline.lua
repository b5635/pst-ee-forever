-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test: sprite outlines and the highlight under the cursor on HD creatures (Baldur.lua "Use Sprite Outlines" and
-- "Use Character Highlights"). The engine draws both in the creature's own blit with its own shaders; our HD replacement
-- used to take that picture for the body and only scraps of the line were left.
-- Mouse on Dak'kon: the highlight's colour must show round him about as much as on the engine's own sprite's outline,
-- everybody else gets the dark rim. The old way (PSTF_HiresOutline(0)) must fail that count: the toggle check.
-- Shots: pst_forever\logs\hires_outline_{hd,old,sd,unlit}.bmp.
-- Run: tools\with_option.ps1 -Set 'Graphics/Use Sprite Outlines=1','Graphics/Use Character Highlights=1' -Run {
--      tools\launch.ps1 -Save 000000200 -Lua tests\ingame\hires_outline.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'}
--      -Until 'hires_outline: ok|TEST FAIL' -Close }
local n, before, new = 0, nil, nil

local function fail(msg)
  PSTF_Note('TEST FAIL: hires_outline: ' .. msg)
  pstfTestTick = nil
end
local function field(s, k) return tonumber(string.match(s, k .. '=(%-?%d+)')) end
local function shot(name) PSTF_LightShot('pst_forever/logs/hires_outline_' .. name .. '.bmp', 1) end

function pstfTestTick()
  n = n + 1
  if n == 20 then
    if tonumber(string.match(PSTF_HiresSprites(), 'on=(%d)')) ~= 1 then return fail('HD sprites are off') end
    PSTF_CenterOn(PSTF_PartyId(0))
    before = PSTF_HiresOutline(1)
  end
  if n == 30 then
    local x, y = PSTF_SpritePos(PSTF_PartyId(1))
    PSTF_Input('world ' .. x .. ' ' .. (y - 4))
  end
  if n == 60 then PSTF_HiresOutline(1, 1) end
  if n == 66 then
    shot('hd')
    new = PSTF_HiresOutline(0, 1)  -- the old way from here
    if field(new, 'highlights') <= field(before, 'highlights') then return fail('no highlight drawn: ' .. new) end
    if field(new, 'rims') <= field(before, 'rims') then return fail('no rim drawn: ' .. new) end
  end
  if n == 72 then
    shot('old')
    local got, old = field(PSTF_HiresOutline(1), 'px'), 0
    old = got
    PSTF_Note('hires_outline: highlight px now ' .. tostring(pstfOutlinePx) .. ', the old way ' .. old)
    if pstfOutlinePx < 300 then return fail('only ' .. pstfOutlinePx .. ' px of highlight round Dak\'kon') end
    if old * 4 > pstfOutlinePx then return fail('the old way shows ' .. old .. ' px: the test no longer sees the bug') end
    PSTF_HiresSprites(0)
  end
  if n == 65 then pstfOutlinePx = field(PSTF_HiresOutline(), 'px') end
  if n == 78 then shot('sd') PSTF_HiresSprites(1) PSTF_LightDebug(4) end
  if n == 84 then
    shot('unlit')
    PSTF_LightDebug(0)
    PSTF_Note('hires_outline: ok')
    pstfTestTick = nil
  end
end
