-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test: another mod's areas and creatures (needs the mod Blizzard in Baator: areas ARG-xx, bodies F102..F12A).
-- Run: tools\launch.ps1 -Save 000700191 -Lua tests\ingame\mod_areas.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'}
--      -Until 'mod_areas: ok|TEST FAIL' -Close -Timeout 100
-- 1. its seated creature F124 (g-bb154) does not burn like Ignus, RESDATA [36]; its Ice Devil F110 (g-bb169) bleeds, it is no drone [16].
-- 2. in every area the lighting knows where it is (ResName: a hyphen is a letter like any other), and the light map is built without the
--    engine reading past a 24 bit picture. By itself that read crashes now and then; here the picture is put behind a page no one may
--    read, so it does every time. Prefix lines: pstfEdgeOff = true = the old reads; pstfAreas = {..}; pstfNoCreatures = true = part 2 only; pstfShots = 'DIR/' = pictures
--    with and without our lighting (env PSTF_CMD_DIR set).
local areas = pstfAreas or {'arg-ep', 'arg-r1', 'arg-p3', 'arg-ep', 'arg-r1', 'arg-p3', 'arg-p4'}  -- p4 last: its own scene lets nobody go
local n, i, t0, phase, before, builds, guarded, forced = 0, 0, 0, 'start', 0, 0, 0, false

local function now() return Infinity_GetClockTicks() / 1000 end
local function fail(msg)
  PSTF_Note('TEST FAIL: mod_areas: ' .. msg)
  pstfDlgTest = nil
end
local function next_phase(p) phase, t0 = p, now() end
local function hand_lights() return (select(7, PSTF_LightFx())) end
local function spawn(cre, dx)
  local x, y = PSTF_SpritePos(PSTF_PartyId(0))
  PSTF_EvalAs(PSTF_PartyId(0), string.format('CreateCreature("%s",[%d.%d],0)', cre, x + dx, y - 40))
end

function pstfDlgTest()
  n = n + 1
  if phase == 'start' and n == 60 then
    PSTF_CenterOn(PSTF_PartyId(0))
    if pstfEdgeOff then PSTF_LightMapEdge(0) end
  end
  if phase == 'start' and n == 120 and pstfNoCreatures then next_phase('go') end
  if phase == 'start' and n == 120 then
    before = hand_lights()
    spawn('g-bb154', -90)
    next_phase('sits')
  elseif phase == 'sits' and now() - t0 > 1.5 then
    local id = PSTF_FindActor('g-bb154')
    PSTF_Note(string.format('mod_areas: F124 is %s, creature lights %d before, %d with it', tostring(id), before, hand_lights()))
    if not id or id < 0 then return fail('g-bb154 was not made: is Blizzard in Baator installed?') end
    if hand_lights() ~= before then return fail('F124 lights the ground like Ignus') end
    spawn('g-bb169', 90)
    next_phase('devil')
  elseif phase == 'devil' and now() - t0 > 1.0 then
    local id = PSTF_FindActor('g-bb169')
    if not id or id < 0 then return fail('g-bb169 was not made') end
    PSTF_GoreHit(id, 3)  -- the log line names the material
    next_phase('go')
  elseif phase == 'go' and now() - t0 > 0.3 then
    if i == #areas then
      if PSTF_LightMapEdge and not pstfEdgeOff and PSTF_LightMapEdge() < 1 then return fail('no light map had a last row to keep off') end
      if PSTF_LightMapEdge and guarded < 1 then return fail('no light map could be put behind the page') end
      PSTF_Note(string.format('mod_areas: ok, %d areas, %d light maps behind the page', i, guarded))
      pstfDlgTest = nil
      return
    end
    i = i + 1
    C:MoveToArea(areas[i])
    next_phase('there')
  elseif phase == 'there' and now() - t0 > 2.0 then
    local want = string.upper(areas[i])
    if string.upper(PSTF_AreaRes()) ~= want then return fail('still in ' .. PSTF_AreaRes() .. ', not ' .. want) end
    local s = PSTF_LightState()
    if not string.find(s, 'area=' .. want .. ' ', 1, true) then return fail(want .. ' is lit as another area: ' .. s) end
    local moved, b, w, h = 0, 0, 0, 0
    if PSTF_LightMapEdge then moved, b, w, h = PSTF_LightMapEdge() end
    PSTF_Note(string.format('mod_areas: %s: %s | light map built %d times, %dx%d, points moved %d', want, s, b, w, h, moved))
    if PSTF_LightMapEdge and b <= builds then return fail(want .. ': no light map was built (is the lighting still on?)') end
    builds = b
    -- an 8 bit light map cannot be read past, and arg-p4 leaves the world screen for its own scene: nothing to force there
    forced = PSTF_LightMapEdge and e:GetActiveEngine() == e:GetEngineWorld() and select(5, PSTF_LightMapEdge(pstfEdgeOff and 0 or 1, 1)) == 1
    if forced then guarded = guarded + 1 end
    next_phase('edge')
  elseif phase == 'edge' and now() - t0 > 0.3 then
    if forced then
      local _, b = PSTF_LightMapEdge()
      if b <= builds then
        return fail(areas[i] .. ': reading past the light map stopped the lighting')
      end
      builds = b
    end
    if pstfShots then
      PSTF_Shot(pstfShots .. string.upper(areas[i]) .. '_lit.bmp')
      next_phase('dark')
    else
      next_phase('go')
    end
  elseif phase == 'dark' and now() - t0 > 0.2 then
    PSTF_LightDebug(4)
    next_phase('off')
  elseif phase == 'off' and now() - t0 > 0.2 then
    PSTF_Shot(pstfShots .. string.upper(areas[i]) .. '_off.bmp')
    next_phase('on')
  elseif phase == 'on' and now() - t0 > 0.2 then
    PSTF_LightDebug(0)
    next_phase('go')
  end
end
