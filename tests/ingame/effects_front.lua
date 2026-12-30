-- SPDX-License-Identifier: GPL-2.0-or-later
-- Every effect of ours that belongs to a creature stays behind whoever stands in front of that creature (engine/occlusion.h):
-- venom and blood, electric arcs, frost, Block's shield of light (tbc). In front: the Nameless One, then Ignus (self-lit: he
-- was in no creature map before). Each effect is shot twice a few frames apart, map off (the old look) and on.
-- tools\launch.ps1 -Save 000000126 -Lua tests\ingame\effects_front.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'}
--   -Until 'effects_front: ok|TEST FAIL' -Close -Timeout 150     (again under with_ini.ps1 -Set 'lighting.enabled=0'
--   with PSTF_CMD_DIR='<any empty folder>' in -Env: it brings PSTF_Shot, the lighting's own shots are gone then)
-- Then python -I tools/front_check.py: over the one in front the effect must be gone. Shots logs\front_<who>_<fx>_{off,on}.bmp.
local n, held, fronts, i, e, at, hx, hy = 0, nil, {}, 1, 1, nil, 0, 0
local fx = {'none', 'venom', 'shock', 'frost', 'ward'}
local function fail(m) PSTF_Note('TEST FAIL: ' .. m) pstfDlgTest = nil end
local function put(id, dx, dy) PSTF_EvalAs(id, string.format('JumpToPoint([%d.%d])', hx + dx, hy + dy), 1) end
local spots, try = {{0, 22}, {10, 26}, {-10, 26}, {16, 20}, {-16, 20}, {0, 34}}, 1
local function shot(w)  -- PSTF_LightShot is the lighting module's: PSTF_Shot when that is off
  local path = 'pst_forever/logs/front_' .. fronts[i][1] .. '_' .. fx[e] .. '_' .. w .. '.bmp'
  if PSTF_LightShot then PSTF_LightShot(path, 1) else PSTF_Shot(path) end
end
local function start()
  local f = fx[e]
  if f == 'venom' then PSTF_StatusFxPlay(held, 'toxin') PSTF_StatusFxPlay(held, 'corrode') PSTF_GoreHit(held, 3)
  elseif f == 'ward' then PSTF_GroundFx(5, held)
  elseif f ~= 'none' then PSTF_StatusFxPlay(held, f) end
end
function pstfDlgTest()
  n = n + 1
  if n == 10 then
    local names, s = {}, 0
    for v in PSTF_PartyNames():gmatch('[^,]+') do names[v] = PSTF_PartyId(s) s = s + 1 end
    held = names.Dakkon or names.Annah
    for _, w in ipairs({'Nameless', 'Ignus'}) do if names[w] then fronts[#fronts + 1] = {w, names[w]} end end
    if not held or #fronts < 2 then return fail('needs Dak\'kon or Annah, the Nameless One and Ignus') end
    hx, hy = PSTF_SpritePos(held)
    hx, hy = math.floor(hx), math.floor(hy)
    for k, f in ipairs(fronts) do put(f[2], -200 - 40 * k, 60) end
    PSTF_CenterOn(held)
    at = 150
  end
  if not at or n < at then return end
  local t, f = n - at, fronts[i]
  if t == 0 then put(f[2], spots[try][1], spots[try][2])
  elseif t == 150 then
    hx, hy = PSTF_SpritePos(held) hx, hy = math.floor(hx), math.floor(hy)
    local x, y = PSTF_SpritePos(f[2])
    if math.abs(x - hx) > 24 or y - hy < 4 or y - hy > 40 then
      try = try + 1
      if not spots[try] then return fail(f[1] .. ' found no spot in front') end
      at = n + 1
      return
    end
    PSTF_Note(string.format('effects_front: %s stands %d,%d px in front', f[1], x - hx, y - hy))
  elseif t == 160 then start()
  elseif t == 215 then PSTF_Occlusion(0)
  elseif t == 219 then shot('off') PSTF_Occlusion(1)
  elseif t == 223 then
    shot('on')
    if fx[e] ~= 'none' then
      local b, o = PSTF_OcclusionSlot(held), PSTF_OcclusionSlot(f[2])
      local x, y = PSTF_SpritePos(f[2])
      local his = 0
      for d = 15, 65, 10 do if PSTF_OcclusionAt(x, y - d) == o then his = his + 1 end end
      PSTF_Note(string.format('effects_front: %s %s: slots %d behind, %d in front, %d of 6 points his', f[1], fx[e], b, o, his))
      if b < 0 or o <= b or his < 3 then return fail(f[1] .. ' is not in the map in front') end
    end
  elseif t == 520 then
    e = e + 1
    at = n - 159
    if e > #fx then
      put(f[2], -200 - 40 * i, 60)
      e, i, try, at = 1, i + 1, 1, n + 100
      if i > #fronts then PSTF_Note('effects_front: ok') pstfDlgTest = nil end
    end
  end
end
