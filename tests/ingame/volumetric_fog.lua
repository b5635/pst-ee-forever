-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test: the volumetric ground fog ([atmosphere] volumetric, volumetric_light). Ignus burns in the fog with two of the party
-- beside him. Checks (PSTF_LightAir): the fog is drawn as layers, his light and at least one more creature's shadow are in it, it covers about
-- as much of the picture as the flat fog, creatures stand out of it, no hard edges; volumetric 0 = the flat fog again (the toggle check).
-- Run: tools\launch.ps1 -Save 000000990 -Lua tests\ingame\volumetric_fog.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'}
--      -Until 'volumetric_fog: ok|TEST FAIL' -Close -Timeout 90
-- Shots, full size: pst_forever\logs\vol_<name>_{flat,on,noshadow,nolight,share,share_flat}.bmp. Prefix pstfVol = {name = 'x', at = {x, y}, zoom = 0.5,
-- strength = 100, ignus = false}: look somewhere else, with any save (ignus = false: nobody is moved, no shadow is asked for).
local o = pstfVol or {}
local name, n, flat = o.name or 'ignus', 0, nil
local function fail(msg) PSTF_Note('TEST FAIL: volumetric_fog: ' .. msg) pstfTestTick = nil end
local function shot(what) PSTF_LightShot('pst_forever/logs/vol_' .. name .. '_' .. what .. '.bmp', 1) end
local function called(id)
  local _, _, _, _, ref = PSTF_SpritePos(id, 1)
  return ref and Infinity_FetchString(ref) or ''
end
local function read()
  local v = {PSTF_LightAir()}
  return {fog = v[4], share = v[6], body = v[7], ms = v[8], light = v[9], hard = v[10], on = v[11], lights = v[12], shadowed = v[13], own = v[14]}
end
function pstfTestTick()
  n = n + 1
  if n == 3 then
    PSTF_EvalAs(PSTF_PartyId(0), 'Explore()')
    PSTF_LightSet('ground_fog', 1) PSTF_LightSet('ground_fog_strength', o.strength or 100)
    if o.ignus ~= false then
      local ignus, others = nil, {}
      for s = 0, 7 do
        local id = PSTF_PartyId(s)
        if id ~= -1 then
          if called(id):find('Ignus') then ignus = id elseif #others < 2 then others[#others + 1] = id end
        end
      end
      if not ignus or #others < 2 then return fail('needs Ignus and two more in the party') end
      local x, y = PSTF_SpritePos(ignus, 1)
      PSTF_EvalAs(others[1], string.format('JumpToPoint([%d.%d])', x + 70, y + 8), 1)
      PSTF_EvalAs(others[2], string.format('JumpToPoint([%d.%d])', x - 55, y + 40), 1)
      o.at = {x, y}
    end
  end
  if n == 10 and o.zoom then PSTF_Zoom(o.zoom) end
  if n == 12 then if o.at then PSTF_CenterAt(o.at[1], o.at[2]) else PSTF_CenterOn(PSTF_PartyId(0)) end end
  if n == 34 then PSTF_LightDebug(12) end  -- the fog's share alone, in red
  if n == 36 then shot('share') PSTF_LightSet('volumetric', 0) end
  if n == 38 then shot('share_flat') PSTF_LightDebug(0) end
  if n == 43 then PSTF_LightAir() shot('flat') end
  if n == 46 then
    flat = read()
    if flat.on ~= 0 then return fail('volumetric 0 still draws layers') end
    PSTF_LightSet('volumetric', 1)
  end
  if n == 49 then PSTF_LightAir() shot('on') end
  if n == 52 then
    local v = read()
    PSTF_Note(string.format('volumetric_fog: %s: fog %.3f (flat %.3f), on creatures %.3f (%.3f), hard %.1f (%.1f), %d lights, %d shadowed, %.3f ms (flat fog and haze %.3f)',
      name, v.fog, flat.fog, v.body, flat.body, v.hard, flat.hard, v.lights, v.shadowed, v.own, flat.ms))
    if v.on ~= 1 then return fail('the layers are not drawn') end
    if v.lights < 1 then return fail('no light in the fog') end
    if o.ignus ~= false and v.shadowed < 1 then return fail('nobody throws a shadow into the fog') end
    if v.fog < flat.fog * 0.7 or v.fog > flat.fog * 1.6 + 0.02 then return fail('not as much fog as the flat one has') end
    if v.body > flat.body * 1.5 + 0.02 then return fail('creatures drown in it') end
    -- Fog behind a tall thing ends at its outline, so there are some more steps than in the flat fog (measured: up to 16 more).
    if v.hard > flat.hard + 25 then return fail('hard edges in the fog') end
    PSTF_LightSet('sprite_occlusion', 0)
  end
  if n == 55 then shot('noshadow') end
  if n == 57 then PSTF_LightSet('sprite_occlusion', 1) PSTF_LightSet('volumetric_light', 0) end
  if n == 60 then shot('nolight') end
  if n == 63 then
    PSTF_LightSet('volumetric_light', 100) PSTF_LightSet('ground_fog_strength', 100)
    PSTF_Note('volumetric_fog: ok')
    pstfTestTick = nil
  end
end
