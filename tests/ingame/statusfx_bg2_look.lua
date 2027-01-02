-- SPDX-License-Identifier: GPL-2.0-or-later
-- Loop for the options window's statusfx_bg2 preview: the horror engine VVC and then the confusion engine VVC on
-- the Nameless One (the preview clips are silent, so this shows the art only). The state effects are applied
-- with short durations; the VVCs are removed when their STATE bit ends.
-- Run: tools\record_config_media.ps1 -Only statusfx_bg2
local n, who, shots, start = 0, -1, pstfShots, nil

function pstfTestTick()
  n = n + 1
  if shots then
    start = start or Infinity_GetClockTicks()
    PSTF_LightShot(string.format('pst_forever/logs/frames_%s/%06d.bmp', shots, Infinity_GetClockTicks() - start), 1)
  end
  if n == 3 then
    who = PSTF_PartyId(0)
    PSTF_CenterOn(who)
  elseif n == 20 then
    PSTF_StatusFxApply(who, 24, 0, 0, 1.5)   -- horror: panic while the ring is up
  elseif n == 120 then
    PSTF_StatusFxApply(who, 128, 0, 0, 3)    -- confusion: the birds
  elseif n == 220 then
    PSTF_Note('statusfx_bg2_look: ok')
    pstfTestTick = nil
  end
end
