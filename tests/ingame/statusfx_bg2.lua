-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test for `[statusfx] bg2` (Baldur's Gate II's own engine visual effects for horror and confusion).
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\statusfx_bg2.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'statusfx_bg2: ok|TEST FAIL' -Close -Timeout 240
-- Three party members get horror (op 24), confusion (op 128) and poison (op 25). The two states must be engine
-- VVCs PFG2HORR / PFG2CONF: the module reports H1 C1, the lighting module sees their glow draws and effect lights,
-- and with [hires] effects the HD .HDS frames are what is drawn. Poison stays the old acid effect. Switching
-- `statusfx.bg2` off live removes the VVCs and brings the PST Forever particles back; switching it on brings the
-- engine effects back, while poison stays the same. Shots: statusfx_bg2_{on,off,on2}.bmp
local function fail(msg)
  if PSTF_OptSet then PSTF_OptSet('statusfx.bg2', 1) end
  PSTF_Note('TEST FAIL: ' .. msg)
  pstfTestTick = nil
end
local function has(list, name) return (',' .. list .. ','):find(',' .. name .. ',', 1, true) ~= nil end
local function on(id) local names, parts = PSTF_StatusFxOn(id) return names or '', parts or 0 end
local function style() return PSTF_StatusFxBg2 and PSTF_StatusFxBg2() or '' end
local function count(s, key) return tonumber(s:match(key .. ' (%d+)')) or -1 end
local function hd()
  local s = PSTF_HiresDrawn and PSTF_HiresDrawn('PFG2') or 'none'
  return tonumber(s:match('PFG2HORR=(%d+)')) or 0, tonumber(s:match('PFG2CONF=(%d+)')) or 0, s
end

local n, fear, conf, pois = 0, nil, nil, nil
local base_glows, base_hits, base_lights
local lights_on = 0

function pstfTestTick()
  n = n + 1
  if n == 3 then
    if not PSTF_OptSet then return fail('PSTF_OptSet is missing (the options panel is off)') end
    if not PSTF_StatusFxBg2 then return fail('PSTF_StatusFxBg2 is missing') end
    local party = {}
    for s = 0, 7 do
      local id = PSTF_PartyId(s)
      if id ~= -1 then party[#party + 1] = id end
    end
    if #party < 3 then return fail('need 3 party members, have ' .. #party) end
    fear, conf, pois = party[1], party[2], party[3]
    if PSTF_OptSet('statusfx.bg2', 1) ~= 1 then return fail('statusfx.bg2 is not live') end
    if not PSTF_LightFx then return fail('the lighting module is off') end
    base_glows, base_hits, base_lights = PSTF_LightFx()
    PSTF_CenterOn(fear)
    return
  end
  if n == 8 then
    PSTF_StatusFxApply(fear, 24, 0, 0, 30)
    PSTF_StatusFxApply(conf, 128, 0, 0, 30)
    PSTF_StatusFxApply(pois, 25, 1, 3, 30)
    return
  end
  if n == 30 then
    local s = style()
    local ff, fc, fp = on(fear), on(conf), on(pois)
    local glows, hits, lights = PSTF_LightFx()
    lights_on = lights
    PSTF_Note(string.format('statusfx_bg2: %s; lights base %d/%d/%d, rings %d/%d/%d', s, base_glows, base_hits, base_lights,
      glows, hits, lights))
    if not s:find('bg2 1', 1, true) or not s:find('assets 1', 1, true) then return fail('style/assets off: ' .. s) end
    if not s:find('vvc 1', 1, true) or not s:find('bam 1', 1, true) then return fail('BG2 VVC or BAM missing: ' .. s) end
    if not s:find('H1', 1, true) or not s:find('C1', 1, true) then return fail('not one horror and one confusion ring: ' .. s) end
    if has(ff, 'fear') or has(fc, 'confuse') then
      return fail('statusfx fear/confusion particles are still on under bg2: "' .. ff .. '" "' .. fc .. '"')
    end
    if not has(fp, 'acid') then return fail('poison should stay the old acid effect: "' .. fp .. '"') end
    if glows <= base_glows or hits <= base_hits or lights <= base_lights then
      return fail('the BG2 rings did not add glow draws/effect lights: base ' .. base_glows .. '/' .. base_hits .. '/' ..
        base_lights .. ', now ' .. glows .. '/' .. hits .. '/' .. lights)
    end
    if count(s, 'hires') == 1 then
      local h, c, drawn = hd()
      if h == 0 or c == 0 then return fail('the HD BG2 effect frames were not drawn: ' .. drawn) end
    end
    PSTF_LightShot('pst_forever/logs/statusfx_bg2_on.bmp')
    return
  end
  if n == 60 then
    if PSTF_OptSet('statusfx.bg2', 0) ~= 1 then return fail('statusfx.bg2 did not switch off live') end
    return
  end
  if n == 75 then
    local s = style()
    local ff, fc, fp = on(fear), on(conf), on(pois)
    local glows, hits, lights = PSTF_LightFx()
    if s:find('bg2 1', 1, true) or s:find('H1', 1, true) or s:find('C1', 1, true) then
      return fail('BG2 rings still reported with statusfx.bg2=0: ' .. s)
    end
    if not has(ff, 'fear') or not has(fc, 'confuse') then
      return fail('PST Forever effects did not come back: "' .. ff .. '" "' .. fc .. '"')
    end
    if not has(fp, 'acid') then return fail('poison changed with bg2: "' .. fp .. '"') end
    if lights_on > 0 and lights >= lights_on then
      return fail('the engine effect lights did not go away with the rings: ' .. glows .. '/' .. hits .. '/' .. lights)
    end
    PSTF_LightShot('pst_forever/logs/statusfx_bg2_off.bmp')
    return
  end
  if n == 90 then
    if PSTF_OptSet('statusfx.bg2', 1) ~= 1 then return fail('statusfx.bg2 did not switch on live') end
    return
  end
  if n == 105 then
    local s = style()
    local ff, fc, fp = on(fear), on(conf), on(pois)
    local glows, hits, lights = PSTF_LightFx()
    if not s:find('bg2 1', 1, true) or not s:find('H1', 1, true) or not s:find('C1', 1, true) then
      return fail('BG2 rings did not come back: ' .. s)
    end
    if has(ff, 'fear') or has(fc, 'confuse') then
      return fail('PST Forever fear/confusion particles are still on: "' .. ff .. '" "' .. fc .. '"')
    end
    if not has(fp, 'acid') then return fail('poison changed with bg2 on: "' .. fp .. '"') end
    if lights <= base_lights then
      return fail('the BG2 effect lights did not come back: ' .. glows .. '/' .. hits .. '/' .. lights)
    end
    PSTF_LightShot('pst_forever/logs/statusfx_bg2_on2.bmp')
    PSTF_Note('statusfx_bg2: ok')
    pstfTestTick = nil
  end
end
