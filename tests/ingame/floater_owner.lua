-- SPDX-License-Identifier: GPL-2.0-or-later
-- Overhead text that no creature owns (engine/floater_owner.h): an ambush of Planescape Torment: Encounters shows its
-- line from the area script. Needs that mod installed. Without the fix about 1 run in 17 crashes at Torment.exe+161F0A.
-- Run: tools\launch.ps1 -Save 000000990 -Lua tests\ingame\floater_owner.lua
--      -Env @{PSTF_DLG_TEST='1'} -Until 'floater_owner: ok|TEST FAIL|CRASH \(' -Close -Timeout 60
-- Checks: the party lands in an ambush area; the line is drawn past the creature check; the game is up 2 s later.
local function done(msg) PSTF_Note(msg) pstfDlgTest = nil end
local t0, step, ts, home = Infinity_GetClockTicks(), 0, 0, nil
function pstfDlgTest()
  local now = Infinity_GetClockTicks()
  if step == 0 and now - t0 > 2000 then
    home = PSTF_AreaRes()
    PSTF_EvalAs(PSTF_PartyId(0), 'SetGlobal("XQ_GO","GLOBAL",1)', 1)
    step, ts = 1, now
  elseif step == 1 and PSTF_AreaRes() ~= home then
    step, ts = 2, now
  elseif step == 1 and now - ts > 15000 then
    done('TEST FAIL: no ambush (is Planescape Torment: Encounters installed?)')
  elseif step == 2 and now - ts > 3000 then
    local n = PSTF_FloaterOwners()
    if n > 0 then done('floater_owner: ok, ' .. n .. ' draws in ' .. PSTF_AreaRes())
    -- The Linux engine asks "is there an owner at all?" itself (lin 5AE46C) and never had the crash.
    elseif not string.match(PSTF_ScratchQuad(), 'base=14601AEC0') then done('floater_owner: ok, no owner to look up in ' .. PSTF_AreaRes())
    else done('TEST FAIL: the line was not drawn past the creature check') end
  end
end
