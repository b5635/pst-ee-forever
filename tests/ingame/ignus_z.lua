-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test for issue #3 ("ignus appears to have a very high z index"): Ignus's self-lit whole-body
-- emissive capture is drawn in draw order into the shared emissive buffer, and a creature in front of him
-- never erases his pixels from it, so the composite used to put his unlit cover and glow film over the
-- foreground creature. The cover is now gated by the sprite info buffer's self-lit flag (CoverGate): it
-- applies where the last creature drawn at the pixel is the self-lit one, off where another creature is in
-- front. PSTF_LightMask reads the two buffers and the gate at an area point.
-- His drawn frame changes height with the animation, so the test scans for a pixel of his (flagged) rather
-- than assuming one; the occluded pixels are the member's torso over his legs and her head over his flame,
-- which always overlap when she stands 30 px south of him. The follow-up (blocking) step also asserts his
-- capture COLOUR sits under her there: the composite must paint none of it over a front creature.
-- Run: tools\launch.ps1 -Save 000000990 -Lua tests\ingame\ignus_z.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'ignus_z: ok|TEST FAIL' -Close -Timeout 300
-- Shots: pst_forever/logs/ignus_z_{lit,cover,walk_on}.bmp (all on; mode 8 = the cover mask in green; the
--      member standing in front of Ignus's body).
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) pstfTestTick = nil end
local function shot(name) PSTF_LightShot('pst_forever/logs/ignus_z_' .. name .. '.bmp', 1) end
local n, who, other = 0, -1, -1

local function pos(id)
  local p = {PSTF_SpritePos(id, 1)}
  return p[1], p[2]
end

-- PSTF_LightMask -> info r g b a, emis r g b a, gate, self, bloom (gate 0 = a creature drawn in front covers
-- the self-lit one there: his emissive cover is off; self 1 = the last creature drawn is the self-lit one;
-- bloom 0 = that capture texel is left out of the bloom source, so his halo does not show through her).
local function mask(ax, ay) return {PSTF_LightMask(ax, ay)} end

-- the first pixel of his going up from the feet that the buffer flags as self-lit, or -1
local function his_pixel(wx, wy)
  for dy = 20, 110, 10 do
    local v = mask(wx, wy - dy)
    if v[10] == 1 then return dy, v end
  end
  return -1, nil
end

function pstfTestTick()
  n = n + 1
  if n == 3 then
    for s = 0, 7 do
      local id = PSTF_PartyId(s)
      if id ~= -1 then
        local _, _, _, _, ref = PSTF_SpritePos(id, 1)
        local name = ref and Infinity_FetchString(ref) or ''
        if name:find('Ignus', 1, true) then who = id elseif other == -1 then other = id end
      end
    end
    if who == -1 then return fail('Ignus not in the party') end
    if other == -1 then return fail('no second party member') end
    local x, y = pos(who)
    x, y = math.floor(x) + 120, math.floor(y) + 40  -- clear of the others
    PSTF_EvalAs(who, string.format('JumpToPoint([%d.%d])', x, y), 1)
    PSTF_EvalAs(other, string.format('JumpToPoint([%d.%d])', x, y + 30), 1)  -- in front (south), over him
    for s = 0, 7 do  -- the rest of the party clear of the probe points; no takeover (1): the follow camera
      local id = PSTF_PartyId(s) -- would pan to selected creatures and take Ignus off screen
      if id ~= -1 and id ~= who and id ~= other then
        PSTF_EvalAs(id, string.format('JumpToPoint([%d.%d])', x - 240, y + 160))
      end
    end
    C:Eval(string.format('MoveViewPoint([%d.%d],INSTANT)', x, y + 15))
    PSTF_LockCamera(who)  -- hold the framing: the follow camera eases elsewhere between runs otherwise
  end
  -- 0. the pair has to have landed where the test put them (a creature that ignores the jump fails here
  -- with its positions, not somewhere later with a confusing mask)
  if n == 20 then
    local wx, wy = pos(who)
    local ox, oy = pos(other)
    if math.abs(ox - wx) > 10 or math.abs(oy - (wy + 30)) > 10 then
      return fail(('pair did not land: Ignus %.0f,%.0f member %.0f,%.0f'):format(wx, wy, ox, oy))
    end
    shot('lit')
  end
  -- 1. the member in front of Ignus: his capture is still under her (alpha 1, his flame colour), but the
  -- gate is off there and the composite must paint none of it over her (issue #3 follow-up: blocking)
  if n == 24 then
    local wx, wy = pos(who)
    for _, dy in ipairs({10, 40}) do  -- her torso over his legs, her head over his flame
      local v = mask(wx, wy - dy)
      if not (v[2] >= 0 and v[2] < 2047.5) then
        return fail(('dy -%d pixel not the member: info g %.1f'):format(dy, v[2]))
      end
      if v[8] < 0.5 then return fail(('dy -%d no self-lit capture under the member (emis a %.2f)'):format(dy, v[8])) end
      if math.max(v[5], math.max(v[6], v[7])) < 0.1 then
        return fail(('dy -%d no self-lit colour under the member (emis %.3f %.3f %.3f)'):format(dy, v[5], v[6], v[7]))
      end
      if v[9] ~= 0 or v[10] ~= 0 then
        return fail(('dy -%d cover not gated off under the member (gate %.0f self %.0f)'):format(dy, v[9], v[10]))
      end
      if v[11] ~= 0 then return fail(('dy -%d his capture still feeds the bloom under the member (bloom %.0f)'):format(dy, v[11])) end
    end
  end
  if n == 26 then PSTF_LightDebug(8) end
  if n == 28 then shot('cover') PSTF_LightDebug(0) end
  -- 2. she steps away: a pixel of his keeps the flag, the capture and the cover; the floor beside is free
  if n == 30 then
    local wx, wy = pos(who)
    PSTF_EvalAs(other, string.format('JumpToPoint([%d.%d])', wx + 200, wy + 56), 1)
  end
  if n == 42 then
    local wx, wy = pos(who)
    local dy, v = his_pixel(wx, wy)
    if dy == -1 then return fail('no self-lit pixel of Ignus in the buffer while alone') end
    if v[2] < 2047.5 or v[9] ~= 1 or v[8] < 0.5 or v[11] ~= 1 then
      return fail(('Ignus pixel dy -%d wrong (info g %.1f gate %.0f emis a %.2f bloom %.0f)'):format(dy, v[2], v[9], v[8], v[11]))
    end
    local f = mask(wx + 60, wy + 10)
    if f[2] >= 0 or f[9] ~= 1 or f[8] >= 0.5 then
      return fail(('floor beside him not free (info g %.1f gate %.0f emis a %.2f)'):format(f[2], f[9], f[8]))
    end
  end
  -- 3. the member back over Ignus's body (drawn after him: the gate follows the draw order)
  if n == 46 then
    local wx, wy = pos(who)
    PSTF_EvalAs(other, string.format('JumpToPoint([%d.%d])', wx + 20, wy + 10), 1)
  end
  if n == 58 then
    local ox, oy = pos(other)
    local v = mask(ox, oy - 24)  -- her torso over his legs
    if v[9] ~= 0 or v[10] ~= 0 then return fail(('cover not gated over Ignus (gate %.0f self %.0f)'):format(v[9], v[10])) end
  end
  if n == 62 then shot('walk_on') end
  -- 4. Ignus walks in front of the member instead: his own pixels keep the cover and the flag
  if n == 66 then
    local wx, wy = pos(who)
    PSTF_EvalAs(other, string.format('JumpToPoint([%d.%d])', wx + 200, wy + 56), 1)
    PSTF_EvalAs(who, string.format('JumpToPoint([%d.%d])', wx, wy + 80), 1)
  end
  if n == 78 then
    local wx, wy = pos(who)
    local dy, v = his_pixel(wx, wy)
    if dy == -1 then return fail('no self-lit pixel of Ignus in the buffer after his walk') end
    if v[9] ~= 1 or v[8] < 0.5 then
      return fail(('Ignus in front lost his cover (dy -%d gate %.0f emis a %.2f)'):format(dy, v[9], v[8]))
    end
  end
  if n == 82 then
    PSTF_LockCamera(-1)
    PSTF_Note(string.format('ignus_z: ok (Ignus %d, in front %d)', who, other))
    pstfTestTick = nil
  end
end
