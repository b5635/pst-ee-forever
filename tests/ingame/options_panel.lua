-- SPDX-License-Identifier: GPL-2.0-or-later
-- The in-game options window ([menu] ingame_options), the game's own UI art in 9-slices, driven by real mouse input
-- (PSTF_Input): the button on the options screen and the main menu row, the window and its art draw, the Start page's
-- preset gems, a page button,
-- the lighting before/after preview, a gem click (saved and applied at once, then put back), the combat video
-- preview, a slider drag, Escape. Every value is put back. Shots with PSTF_SHOT_DIR.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\options_panel.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1';
--      PSTF_SHOT_DIR='<dir>'; PSTF_SHOT_EVERY_MS='700'} -Until 'options_panel: ok|TEST FAIL' -Close
-- menu.ingame_options=0 fails it at once (no PSTF_OptState): the toggle check.
local n = 0
local fails = 0
local keep = {}
local function fail(msg) fails = fails + 1; PSTF_Note('TEST FAIL: options_panel: ' .. msg) end
local function win() return PSTF_OptWin() end
local function field(s, i) local k = 0; for v in string.gmatch(s, '%S+') do k = k + 1; if k == i then return v end end end
local function click(id)
  local x, y = PSTF_OptHit(id)
  if x < 0 then fail('no click target ' .. id); return false end
  PSTF_Input(string.format('move %d %d; wait 60; click 1; wait 60', x, y))
  return true
end
local steps = {
  {20, function()
    if not PSTF_OptState then fail('no PSTF_OptState: the window is off'); return 'stop' end
    local sw, sh = Infinity_GetScreenSize()
    PSTF_Note('options_panel: UI size ' .. sw .. 'x' .. sh)
    for _, res in ipairs({'int_10', 'int_01', 'int_02'}) do  -- the window's clicks: each one really plays
      if PSTF_PlaySound(res, 6) <= 0 then fail('click sound ' .. res .. ' does not play') end
    end
    e:GetActiveEngine():SelectEngine(optionsScreen)
  end},
  {200, function()
    if not Infinity_IsMenuOnStack('ESC_MENU') then fail('the options screen did not open') end
    local found = false
    for _, b in ipairs(OptionsButtons or {}) do if b.menu == 'PSTF_OPTIONS' then found = true end end
    if not found then fail('no PST Forever row in the main menu Options list') end
    Infinity_PushMenu('PSTF_OPTIONS')
  end},
  {320, function()
    local s = win()
    if field(s, 1) ~= '1' or tonumber(field(s, 4)) < 20 or tonumber(field(s, 6)) < 10 then fail('window not drawn: ' .. s) end
    if field(s, 9) ~= '1' then fail('the art did not load: ' .. s) end
    if field(s, 2) ~= 'start' then fail('the window did not open on the Start page: ' .. s) end
    for _, p in ipairs({'vanilla', 'graphics', 'recommended'}) do  -- the presets' gems (not clicked: they set every option)
      if PSTF_OptHit('tog:preset:' .. p) < 0 then fail('no gem for the preset ' .. p) end
    end
    click('nav:combat')
  end},
  {440, function()
    if field(win(), 8) ~= '1' then fail('the combat video shows no frame: ' .. win()) end
    click('nav:light')
  end},
  {600, function()
    local s = win()
    if field(s, 2) ~= 'light' then fail('the page button did not open the lighting page: ' .. s) end
    if field(s, 8) ~= '1' then fail('no before/after picture: ' .. s) end
    keep.shadows = PSTF_OptGet('lighting.key_shadows')
    click('tog:lighting.key_shadows')
  end},
  {740, function()
    local v, live = PSTF_OptGet('lighting.key_shadows')
    if v == keep.shadows then fail('the gem click did not save') end
    if live ~= 1 then fail('creature shadows should apply at once') end
    click('tog:lighting.key_shadows')
  end},
  {880, function()
    if PSTF_OptGet('lighting.key_shadows') ~= keep.shadows then fail('creature shadows not put back') end
    click('nav:combat')
  end},
  {1020, function()
    if field(win(), 2) ~= 'combat' then fail('no combat page') end
    click('card:tbc.enabled')
  end},
  {1120, function()
    keep.radius = PSTF_OptGet('tbc.start_radius')
    local x, y = PSTF_OptHit('sld:1')
    if x < 0 then fail('no slider on the open card'); return end
    PSTF_Input(string.format('move %d %d; wait 60; down 1; wait 60; move %d %d; wait 60; move %d %d; wait 60; up 1',
      x, y, x - 60, y, x - 400, y))
  end},
  {1300, function()
    if PSTF_OptGet('tbc.start_radius') ~= '100' then fail('the slider drag gave ' .. PSTF_OptGet('tbc.start_radius')) end
    PSTF_OptSet('tbc.start_radius', tonumber(keep.radius))
  end},
  {1520, function()
    PSTF_Input('key escape; wait 60')
  end},
  {1640, function()
    if Infinity_IsMenuOnStack('PSTF_OPTIONS') then fail('Escape did not close the window') end
    PSTF_Note('options_panel: ' .. PSTF_OptState() .. ' / ' .. win())
    if PSTF_OptPending() ~= 0 then fail('keys still wait for a restart: ' .. PSTF_OptPending()) end
    if fails == 0 then PSTF_Note('options_panel: ok') end
    return 'stop'
  end},
}
local at = 1
function pstfDlgTest()
  n = n + 1
  local s = steps[at]
  if s and n >= s[1] then
    at = at + 1
    if s[2]() == 'stop' then pstfDlgTest = nil end
  end
end
