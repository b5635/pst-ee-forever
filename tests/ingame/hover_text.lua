-- SPDX-License-Identifier: GPL-2.0-or-later
-- Hover card vs the engine's own name/health text over the head ([tbc] hover_card, head_text, hover_subtitle) and the
-- Round title ([tbc] round_title). The mouse (injected: the engine's own pick) rests on Dak'kon's feet, then on a foe's.
--   1. defaults (card always, head_text 0, no subtitle): the card shows him, the engine's head text is hidden
--   2. hover_card 1 (fights only), out of a fight: no card, and still no head text (head_text 0)
--   3. head_text 1 with that: the engine's head text is back (the toggle check)
--   4. hover_card 2 + head_text 1: the card shows him, so the head text stays hidden (never both)
--   5. hover_subtitle 1: his class ("Fighter / Mage") under his name; hover_level 1: "Lv. N" after it (both off by default)
--   6. in a fight, defaults: card on the foe, no head text (also not on the way from the party member under the mouse);
--      no Round title; round_title 1 brings it
-- Values are put back with PSTF_OptSet at the end (it saves the ini).
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\hover_text.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_SHOT_DIR='<dir>'; PSTF_SHOT_EVERY_MS='700'} -Until 'hover_text: ok|TEST FAIL' -Close
local n, who, foe = 0, nil, nil
local failed = false
local function note(s) PSTF_Note('hover_text: ' .. s) end
local function fail(s) if not failed then failed = true PSTF_Note('TEST FAIL hover_text: ' .. s) end end
local function hover(id, center)
  if center then PSTF_CenterOn(id) end
  local x, y = PSTF_SpritePos(id, 1)
  PSTF_Input(('world %d %d'):format(x, y))
end
-- what was drawn since the last reset: shown, hidden
local function head(reset)
  local hook, shown, hidden, last, card, mode = PSTF_HeadText(reset and 1 or 0)
  return hook, shown, hidden, last, card, mode
end
local function expect(step, want_card, want_head)
  local hook, shown, hidden, last, card = head()
  local card_on = pstfHovOn() == true
  note(('%s: card %s, head texts shown %d hidden %d (last %d, card %d)'):format(step, tostring(card_on), shown, hidden, last, card))
  if hook ~= 1 then fail('no head text hook') end
  if card_on ~= want_card then fail(step .. ': card ' .. tostring(card_on)) end
  if want_head and shown == 0 then fail(step .. ': the engine head text never showed') end
  if not want_head and shown > 0 then fail(step .. ': the engine head text showed') end
  if not want_head and hidden == 0 then fail(step .. ': no head text was asked for (mouse not on him?)') end
end
function pstfTestTick()
  n = n + 1
  if n == 20 then who = PSTF_PartyId(1) hover(who, true) end
  if n > 20 and n < 165 and n % 5 == 0 then hover(who) end -- he may shuffle: keep the mouse on his feet
  if n == 45 then head(true) end
  if n == 80 then
    expect('defaults', true, false)
    if pstfHovSubOn() then fail('subtitle shows by default: ' .. tostring(pstfHov.sub)) end
    if pstfHovLvOn() then fail('level shows by default: ' .. pstfHovLv()) end
    PSTF_OptSet('tbc.hover_card', 1) head(true)
  end
  if n == 110 then expect('card in fights only, no fight, head_text 0', false, false) PSTF_OptSet('tbc.head_text', 1) head(true) end
  if n == 140 then expect('card in fights only, no fight, head_text 1', false, true) PSTF_OptSet('tbc.hover_card', 2) end
  if n == 145 then head(true) end
  if n == 160 then
    expect('card always, head_text 1', true, false)
    PSTF_OptSet('tbc.head_text', 0)
    PSTF_OptSet('tbc.hover_subtitle', 1)
    PSTF_OptSet('tbc.hover_level', 1)
  end
  if n == 165 then
    note('hover_subtitle 1: "' .. tostring(pstfHov.sub) .. '"')
    if not pstfHovSubOn() then fail('hover_subtitle 1 shows no class line') end
    PSTF_OptSet('tbc.hover_subtitle', 0)
    note('hover_level 1: "' .. pstfHovLv() .. '"')
    if not pstfHovLvOn() or not pstfHovLv():find('^Lv%. %d') then fail('hover_level 1 shows no level') end
    PSTF_OptSet('tbc.hover_level', 0)
  end
  if n == 170 then foe = PSTF_MakeEnemyNearest() end
  if n == 215 then hover(foe, true) end
  if n > 215 and n < 270 and n % 5 == 0 then hover(foe) end
  if n == 213 then head(true) end -- from before the mouse leaves the party member under it: no flash on the way
  if n == 270 then
    expect('fight', true, false)
    if pstfTitle() ~= '' then fail('Round title shows by default: ' .. pstfTitle()) end
    PSTF_OptSet('tbc.round_title', 1)
  end
  if n == 290 then
    local t = pstfTitle()
    note('round_title 1: "' .. t .. '"')
    if not t:find('^Round %d') then fail('round_title 1 shows no Round title') end
    PSTF_OptSet('tbc.round_title', 0)
  end
  if n == 300 then
    if not failed then note('ok') end
    pstfTestTick = nil
  end
end
