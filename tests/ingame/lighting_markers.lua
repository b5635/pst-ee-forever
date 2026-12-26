-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test: the selection and hover circles are not lit. The engine draws them (CGameSprite::RenderMarkers) into the world
-- before the lighting composite, so the composite lit them like the floor: the night, a creature's shadow and the fog lay over
-- its own circle. Now each mark draw is copied and its pixels go back as drawn after the composite (lighting_logic MarkWeight).
-- Proves the condition (mark draws come before the composite), the old way (marks off: the lit picture changes the circle's
-- pixels at night) and the fix (on: the circle's pixels show exactly as the engine drew them, but where his feet cover it).
-- Out of a fight (PSTF_TBC_NOFIGHT): the selection circle is the thing shown, and a turn-based fight draws its own rings over it.
-- Run: tools\launch.ps1 -Save 000000166 -Lua tests\ingame\lighting_markers.lua -Env @{PSTF_TEST_TICK='1';
--      PSTF_TBC_NOFIGHT='1'} -Until 'lighting_markers: ok|TEST FAIL' -Close
--      (000000166 = the night save of lighting_night.lua; any save with the lighting pack works, at night the A/B is plainest)
-- Shots: pst_forever/logs/markers_{on,off,vanilla}.bmp (python -I tools/shot_diff.py on vanilla: the circle is the same).
-- Probe: PSTF_LightMarkers([on]) -> before, after, kept, mark px, shown px, on (log 'lighting: marks: ...').
local n, id = 0, -1
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) PSTF_HoverAt(-1, -1) PSTF_LightMarkers(1) pstfTestTick = nil end
local on = {}

function pstfTestTick()
  n = n + 1
  if n == 10 then
    id = PSTF_PartyId(0)
    PSTF_CenterOn(id)
    PSTF_LightMarkers(1)
  end
  if n >= 20 and n <= 60 and id ~= -1 then  -- his circle shows (hovered: the engine draws it whether he is selected or not)
    local x, y = PSTF_SpritePos(id, 1)
    PSTF_HoverAt(math.floor(x), math.floor(y))
  end
  if n == 26 then PSTF_LightMarkers() end  -- asks for the pixel count on the next frame
  if n == 30 then
    local before, after, kept, px, shown = PSTF_LightMarkers()
    on = {before = before, after = after, kept = kept, px = px, shown = shown}
    PSTF_Note(string.format('lighting_markers: on: %d mark draws before the composite, %d after, %d kept; %d px, %d shown',
      before, after, kept, px, shown))
    if before <= 0 then return fail('no mark draw came before the composite: nothing here to keep unlit') end
    if kept <= 0 then return fail('the mark draws were not copied') end
    if px < 50 then return fail('his circle left only ' .. px .. ' px in the mark buffer') end
    if shown < px * 0.6 then return fail(string.format('only %d of %d circle px show as drawn', shown, px)) end
    PSTF_LightShot('pst_forever/logs/markers_on.bmp', 1)
    PSTF_LightMarkers(0)
  end
  if n == 36 then PSTF_LightMarkers() end
  if n == 40 then
    local before, _, kept, px, shown = PSTF_LightMarkers()
    PSTF_Note(string.format('lighting_markers: off (the old way): %d before, %d kept; %d px, %d shown', before, kept, px, shown))
    if px < 50 then return fail('marks off: the circle was not copied for the count') end
    if shown > px * 0.3 then
      return fail(string.format('marks off: %d of %d circle px are as drawn, the lighting should change them here', shown, px))
    end
    PSTF_LightShot('pst_forever/logs/markers_off.bmp', 1)
    PSTF_LightMarkers(1)
    PSTF_LightDebug(4)
  end
  if n == 44 then PSTF_LightShot('pst_forever/logs/markers_vanilla.bmp', 1) PSTF_LightDebug(0) end
  if n == 62 then
    PSTF_HoverAt(-1, -1)
    PSTF_Note('lighting_markers: ok')
    pstfTestTick = nil
  end
end
