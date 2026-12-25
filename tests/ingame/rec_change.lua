-- SPDX-License-Identifier: GPL-2.0-or-later
-- A changed recommended setting (core/rec_changes.h) in the in-game options window, by real clicks: the strip shows for
-- an old value, "Keep mine" ends it for good and leaves the value, "Use it" saves the new one and applies it at once;
-- the message log line comes once. The answers in config_tool.ini are put back.
-- Run: tools\with_ini.ps1 -Set 'lighting.highlight_keep=60','lighting.fx_soften=0','lighting.fx_boost=5','lighting.bloom_strength=25',
--      'lighting.key_shadow_strength=60','lighting.sprite_shadow_strength=75' -Run { tools\launch.ps1 -Save 000000126 -Lua
--      tests\ingame\rec_change.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'} -Until 'rec_change: ok|TEST FAIL' -Close }
-- With highlight_keep=0 there is nothing to offer and it fails at once: the toggle check.
local n, fails = 0, 0
local answered, told
local function fail(m) fails = fails + 1; PSTF_Note('TEST FAIL: rec_change: ' .. m) end
local function click(id)
  local x, y = PSTF_OptHit(id)
  if x < 0 then fail('no ' .. id) return end
  PSTF_Input(string.format('move %d %d; wait 60; click 1; wait 60', x, y))
end
local steps = {
  {20, function()
    local c; c, answered, told = PSTF_RecAnswers()
    c = PSTF_RecAnswers('', '')
    if c ~= 1 then fail('offers ' .. c .. ', want 1') return 'stop' end
  end},
  {300, function()
    local _, _, t = PSTF_RecAnswers()
    if t ~= 'lighting.highlight_keep=0' then fail('the message log line did not come: ' .. t) end
    e:GetActiveEngine():SelectEngine(optionsScreen)
  end},
  {450, function() Infinity_PushMenu('PSTF_OPTIONS') end},
  {600, function() PSTF_LightShot('pst_forever/logs/rec_change.bmp') click('rec_keep') end},
  {700, function()
    local c, a = PSTF_RecAnswers()
    if c ~= 0 or a ~= 'lighting.highlight_keep=0' then fail('Keep mine: ' .. c .. ' offers, answered ' .. a) end
    if PSTF_OptHit('rec_keep') >= 0 then fail('the strip is still there') end
    if PSTF_RecAnswers('', told) ~= 1 then fail('Keep mine changed the value') end
  end},
  {780, function() click('rec_use') end},
  {880, function()
    local c, a = PSTF_RecAnswers()
    if c ~= 0 or a ~= 'lighting.highlight_keep=0' then fail('Use it: ' .. c .. ' offers, answered ' .. a) end
    if PSTF_RecAnswers('', told) ~= 0 then fail('Use it did not save the value') end
    if PSTF_OptPending() ~= 0 then fail('the new value waits for a restart') end
  end},
}
function pstfDlgTest()
  n = n + 1
  local s = steps[1]
  if s and n >= s[1] then
    table.remove(steps, 1)
    if s[2]() == 'stop' then steps = {} end
  end
  if #steps == 0 then
    PSTF_RecAnswers(answered, told)
    if fails == 0 then PSTF_Note('rec_change: ok') end
    pstfDlgTest = nil
  end
end
