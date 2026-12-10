-- SPDX-License-Identifier: GPL-2.0-or-later
-- Holds the camera on one spot of the area for a while, for a recording of the options window's preview clips
-- (tools\record_config_media.ps1 writes a copy with a prefix line). Nothing else happens; the area plays on.
--   pstfHold = {x = 922, y = 693, ticks = 240}   area px of the spot, world ticks to stay (default: the party leader, 240)
-- Ends with 'cfg_hold: ok'.
local hold = pstfHold or {}
local n = 0
function pstfTestTick()
  n = n + 1
  if n % 10 == 1 then
    if hold.x then PSTF_CenterAt(hold.x, hold.y) else PSTF_CenterOn(PSTF_PartyId(0)) end
  end
  if n == 2 then PSTF_Note('cfg_hold: holding at ' .. tostring(hold.x) .. ',' .. tostring(hold.y)) end
  if n >= (hold.ticks or 240) then
    PSTF_Note('cfg_hold: ok')
    pstfTestTick = nil
  end
end
