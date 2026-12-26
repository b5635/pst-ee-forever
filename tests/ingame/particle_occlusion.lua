-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test for creature-anchored occlusion of gore and statusfx particles (issue #2): a particle of a
-- creature that stands behind another is hidden where the front creature is opaque, and stays visible
-- everywhere else (its own body, the gaps, the floor). The map behind it is engine/occlusion.h: every
-- captured creature blit re-draws itself into a scratch buffer and writes its draw slot into a slot
-- buffer; the gore and statusfx shaders discard a particle pixel where a later slot is in front.
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\particle_occlusion.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'poccl: ok|TEST FAIL' -Close -Timeout 400
-- B = back (poisoned, bleeding, hit), F = front (+30 px y), C = a third affected owner:
--  1. draw order and the slot map: slot(F) > slot(B); a scan up B's column claims B on his head (F's head
--     does not reach it) and F on his torso (F covers him there) -- per creature, not one blob;
--  2. F and C claim their own bodies (the front creature's own effects stay);
--  3. A/B shots logs\poccl_{off,on}.bmp via PSTF_Occlusion(0/1): with the map off B's spray lies over F's
--     head (the issue's picture), with it on F's head is clean; compare with python tools\shot_diff.py;
--  4. crossing: F jumps behind B; the slots swap and B's column now claims B throughout;
--  5. cleanup: the poison expires on its own (10 s), the HP goes back over the bleed threshold, and the
--     party travels to0402 (AR0402) by its region: no particles or stains of the old area carry over.
-- Unobstructed particles are unchanged: tests\ingame\gore.lua, gore_drips.lua and statusfx.lua run without
-- a front creature in view.
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) pstfTestTick = nil end
local function note(msg) PSTF_Note('poccl: ' .. msg) end

local n, phase, wait = 0, 'setup', nil
local B, F, C, area0, travel_id

-- count what the slot map claims along a column x, from y0 down to y1 in steps of -10 (area px)
local function scan(x, y0, y1)
  local hit = {}
  for y = y0, y1, -10 do
    local slot = PSTF_OcclusionAt(x, y)
    hit[slot] = (hit[slot] or 0) + 1
  end
  local out = ''
  for slot, count in pairs(hit) do out = out .. string.format(' %d:%d', slot, count) end
  return hit, out
end

function pstfTestTick()
  n = n + 1
  if phase == 'setup' then
    if n == 3 then
      local ids = {}
      for s = 0, 7 do
        local id = PSTF_PartyId(s)
        if id ~= -1 then ids[#ids + 1] = id end
      end
      if #ids < 3 then return fail('need 3 party members') end
      B, F, C = ids[1], ids[2], ids[3]
      area0 = PSTF_AreaRes()
      local bx, by = PSTF_SpritePos(B)
      -- F stands +30 px lower on screen: drawn after B (the engine sorts by feet y), and F's head reaches
      -- B's torso, so B's particles crossing F's body have something to be hidden behind (+60 put F's head
      -- only at B's feet: a 10 px band, too little to tell from the animation frames)
      PSTF_EvalAs(F, string.format('JumpToPoint([%d.%d])', bx + 6, by + 30), 1)  -- F in front: drawn later
      note(string.format('B %X at %d,%d; F %X to %d,%d; C %X', B, bx, by, F, bx + 6, by + 30, C))
      return
    end
    if n == 14 then
      local bx, by = PSTF_SpritePos(B)
      local _, fy = PSTF_SpritePos(F)
      if not fy or fy < by + 15 then return fail('F did not move in front of B') end
      PSTF_StatusFxApply(B, 25, 1, 3, 10)  -- poisoned: venom drips from the chest (expires again before the travel)
      -- under 75 % HP so the bleeding drips run, but high enough that the poison's 1 damage a tick cannot
      -- kill them mid-test (a death cutscene would move the party and hold the world still)
      PSTF_SetHp(B, 30)
      PSTF_GoreHit(B, 3)                   -- blood spray at the body
      PSTF_GoreHit(F, 2)                   -- the front creature's own spray: it stays
      PSTF_StatusFxApply(C, 25, 1, 3, 10)
      PSTF_SetHp(C, 30)
      PSTF_GoreHit(C, 3)
      return
    end
    if n == 26 then
      local on, ready, captured, w, h = PSTF_Occlusion()
      if on ~= 1 or ready ~= 1 or captured <= 0 or w <= 0 then
        return fail(string.format('occlusion map not up: on %s ready %s captured %s %dx%s',
                                  tostring(on), tostring(ready), tostring(captured), tostring(w), tostring(h)))
      end
      local slotB = PSTF_OcclusionSlot(B)
      local slotF = PSTF_OcclusionSlot(F)
      local slotC = PSTF_OcclusionSlot(C)
      if slotB < 0 or slotF < 0 or slotC < 0 then
        return fail(string.format('no draw slot: B %d F %d C %d', slotB, slotF, slotC))
      end
      if slotF <= slotB then return fail(string.format('F (front) drawn before B: slots %d %d', slotF, slotB)) end
      local fx, fy = PSTF_SpritePos(F)
      local hitF, outF = scan(fx, fy - 20, fy - 130)
      local bx, by = PSTF_SpritePos(B)
      -- B's column from below his feet: F stands +30 px in front, so F's head covers B's torso and legs
      local hitB, outB = scan(bx, by + 10, by - 120)
      local cx, cy = PSTF_SpritePos(C)
      local hitC, outC = scan(cx, cy - 20, cy - 130)
      note(string.format('slots B %d F %d C %d; map %dx%d %d captured', slotB, slotF, slotC, w, h, captured))
      note('B column:' .. outB)
      note('F column:' .. outF)
      note('C column:' .. outC)
      if (hitF[slotF] or 0) < 4 then return fail('F does not claim his own body:' .. outF) end
      if (hitB[slotB] or 0) < 2 then return fail('B does not claim his head:' .. outB) end
      if (hitB[slotF] or 0) < 2 then return fail('F does not cover B (nothing hidden to test):' .. outB) end
      if (hitC[slotC] or 0) < 4 then return fail('C does not claim his own body:' .. outC) end
      for slot in pairs(hitB) do
        if slot ~= slotB and slot ~= slotF and slot ~= -1 then
          return fail(string.format('B column claims a third slot %d (C in the way?):%s', slot, outB))
        end
      end
      for slot in pairs(hitC) do
        if slot ~= slotC and slot ~= -1 then
          return fail(string.format('C column claims a third slot %d (someone in front?):%s', slot, outC))
        end
      end
      local particles = PSTF_GoreState()
      if particles < 10 then return fail('the hits left no particles: ' .. particles) end
      return
    end
    if n == 32 then
      PSTF_Occlusion(0)
      if PSTF_Occlusion() ~= 0 then return fail('PSTF_Occlusion(0) did not turn the map off') end
      return
    end
    if n == 36 then
      PSTF_LightShot('pst_forever/logs/poccl_off.bmp')
      return
    end
    if n == 37 then  -- the pair 2 ticks apart: the idle animations barely move, so what the shots
      PSTF_Occlusion(1)   -- differ by is the particles, not the creatures
      if PSTF_Occlusion() ~= 1 then return fail('PSTF_Occlusion(1) did not turn the map on') end
      return
    end
    if n == 38 then
      PSTF_LightShot('pst_forever/logs/poccl_on.bmp')
      phase = 'cross'
      return
    end
  elseif phase == 'cross' then
    if n == 60 then
      local bx, by = PSTF_SpritePos(B)
      PSTF_EvalAs(F, string.format('JumpToPoint([%d.%d])', bx + 6, by - 60), 1)  -- F now behind B
      return
    end
    if n == 76 then
      local slotB = PSTF_OcclusionSlot(B)
      local slotF = PSTF_OcclusionSlot(F)
      if slotF >= slotB then return fail(string.format('slots did not swap when F crossed behind: %d %d', slotF, slotB)) end
      local bx, by = PSTF_SpritePos(B)
      local hitB, outB = scan(bx, by + 10, by - 120)
      note('after crossing, B column:' .. outB)
      if (hitB[slotB] or 0) < 6 then return fail('B (now front) does not claim his column:' .. outB) end
      phase = 'travel'
      return
    end
  elseif phase == 'travel' then
    -- The venom runs while the poison does (10 s from n == 14): wait for it to expire on its own -- with
    -- the state go the venom loops and the damage, and the HP goes back over the bleed threshold, so
    -- after the travel the only particles that can exist are carried-over ones.
    if wait == nil then
      wait = 0
      return
    end
    wait = wait + 1
    if wait <= 400 then
      if wait % 5 == 0 then
        -- the watcher's own state bit (0x4000 = 16384, the poisoned condition): gone when the effect
        -- expires. The fx names come and go with the venom and the toxin damage bursts, the bit does not.
        local _, _, bits_b = PSTF_StatusFxOn(B)
        local _, _, bits_c = PSTF_StatusFxOn(C)
        if math.fmod(math.floor(bits_b / 16384), 2) ~= 1 and math.fmod(math.floor(bits_c / 16384), 2) ~= 1 then wait = 400 end
      end
      if wait > 700 then return fail('the poison did not expire in ' .. wait .. ' ticks') end
      return
    end
    if wait == 401 then
      local reg
      for id, _, name, x, y in string.gmatch(PSTF_Regions(), '(%-?%d+):(%a+):%-?%d+:%-?%d+:([^:]*):[^:]*:(%-?%d+),(%-?%d+);') do
        if name:lower() == 'to0402' then reg = {id = tonumber(id), x = tonumber(x), y = tonumber(y)} end
      end
      if not reg then return fail('no travel region to0402 in ' .. PSTF_AreaRes()) end
      PSTF_SetHp(B, 999)  -- over the bleed threshold: the drips stop
      PSTF_SetHp(C, 999)
      for i = 0, 5 do
        local id = PSTF_PartyId(i)
        if id and id ~= -1 then PSTF_EvalAs(id, string.format('JumpToPoint([%d.%d])', reg.x - 200 + 30 * i, reg.y + 140), 1) end
      end
      travel_id = reg.id
      area0 = PSTF_AreaRes()
      return
    end
    if wait == 446 then  -- the party has landed beside the region: click it, as a player would
      local x, y = PSTF_ObjectPoint(travel_id)
      PSTF_CenterAt(x, y)
      PSTF_ClickObject(travel_id, x, y)
      note('travel click on to0402')
    end
    if PSTF_AreaRes() ~= area0 then
      if PSTF_AreaRes() ~= 'AR0402' then return fail('the travel went to ' .. PSTF_AreaRes() .. ', not AR0402') end
      note('arrived in ' .. PSTF_AreaRes())
      phase, wait = 'clean', 0
      return
    end
    if wait > 1400 then return fail('the party did not travel in ' .. (wait - 401) .. ' ticks') end
    return
  elseif phase == 'clean' then
    wait = wait + 1
    if wait == 10 or wait == 30 then
      local particles, decals = PSTF_GoreState()
      local inst, sfparticles = PSTF_StatusFx()
      if wait == 30 then
        -- the sources were gone before the travel (the poison expired, the HP is over the bleed
        -- threshold): whatever is here now carried over. The poison state itself stays on the creatures
        -- until it expires -- that is the engine's business, not a carry-over.
        if particles ~= 0 or decals ~= 0 or sfparticles ~= 0 then
          return fail(string.format('particles carried over: gore %d decals %d, statusfx %d (inst %d)',
                                    particles, decals, sfparticles, inst))
        end
        note('nothing carried over into the new area')
        note('ok')
        pstfTestTick = nil
      end
    end
  end
end
