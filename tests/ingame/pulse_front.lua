-- SPDX-License-Identifier: GPL-2.0-or-later
-- The paralysis glow stays behind a creature that stands in front of the paralyzed one ([statusfx] paralysis, kPulseMaskFs).
-- The first member is held (op 109); the Nameless One, Morte and Ignus (or whoever of them is there) step in front one after
-- another. Old way first (PSTF_StatusFxPulse(1, 0): nobody takes pixels from the glow), then the new one. Behind it: nobody does.
-- tools\launch.ps1 -Save 000000126 -Lua tests\ingame\pulse_front.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'}
--   -Until 'pulse_front: ok|TEST FAIL' -Close -Timeout 150
-- Shots: pst_forever/logs/pulse_front_<n>_{old,new}.bmp
local n, held, fronts, i, at, hx, hy = 0, nil, {}, 1, nil, 0, 0
local function fail(m) PSTF_Note('TEST FAIL: ' .. m) pstfTestTick = nil end
local function put(id, dx, dy) PSTF_EvalAs(id, string.format('JumpToPoint([%d.%d])', hx + dx, hy + dy), 1) end
local function mask() return PSTF_StatusFxPulseMask(hx - 45, hy - 90, 90, 100) end
local function shot(w) PSTF_LightShot('pst_forever/logs/pulse_front_' .. i .. '_' .. w .. '.bmp', 1) end
local oldHeld
-- A jump lands on the nearest free spot, so look where he really stands: want = 1 in front (lower on the screen), -1 behind.
local spots, try = {{0, 22}, {10, 26}, {-10, 26}, {16, 20}, {-16, 20}, {0, 34}, {0, 42}}, 1
local function stands(id, want)
  hx, hy = PSTF_SpritePos(held)
  hx, hy = math.floor(hx), math.floor(hy)
  local x, y = PSTF_SpritePos(id)
  local dx, dy = x - hx, (y - hy) * want
  if math.abs(dx) <= 24 and dy >= 4 and dy <= 45 then try = 1 return true end
  try = try + 1
  if spots[try] then put(id, spots[try][1], spots[try][2] * want) n = n - 40 end
  return false
end
function pstfTestTick()
  n = n + 1
  if n == 3 then
    local names, s = {}, 0
    for v in PSTF_PartyNames():gmatch('[^,]+') do names[v] = PSTF_PartyId(s) s = s + 1 end
    held = names.Dakkon or names.Annah
    for _, w in ipairs({'Nameless', 'Morte', 'Ignus'}) do if names[w] then fronts[#fronts + 1] = {w, names[w]} end end
    if not held or #fronts < 2 then return fail('needs Dak\'kon or Annah, the Nameless One and Morte') end
    hx, hy = PSTF_SpritePos(held)
    hx, hy = math.floor(hx), math.floor(hy)
    PSTF_StatusFxApply(held, 109, 0, 2, 300)
    for k, f in ipairs(fronts) do put(f[2], -150 - 40 * k, 60) end
    PSTF_CenterOn(held)
    at = 60
    return
  end
  if not at or n < at then return end
  local t, f = n - at, fronts[i]
  if t == 0 then PSTF_StatusFxPulse(1, 0) put(f[2], spots[1][1], spots[1][2])
  elseif t == 40 then
    if not stands(f[2], 1) then
      if not spots[try] then return fail(f[1] .. ' found no spot in front') end
      return
    end
    local h, c = mask()
    oldHeld = h
    if h < 200 then return fail('the held one is not in the mask: ' .. h) end
    if c ~= 0 then return fail('old way: somebody took pixels') end
    shot('old')
    PSTF_StatusFxPulse(1, 1)
  elseif t == 44 then
    local h, c = mask()
    shot('new')
    PSTF_Note(string.format('pulse_front: %s in front: glow on %d px before, %d now, %d px are his', f[1], oldHeld, h, c))
    if c < 200 or h > oldHeld * 0.9 then return fail(f[1] .. ' in front does not cover the glow') end
    put(f[2], spots[1][1], -spots[1][2])  -- now behind it
  elseif t == 84 then
    if not stands(f[2], -1) then
      if not spots[try] then return fail(f[1] .. ' found no spot behind') end
      return
    end
    local h, c = mask()
    PSTF_Note(string.format('pulse_front: %s behind: glow on %d px, %d px are his', f[1], h, c))
    if h > oldHeld * 1.1 then return fail(f[1] .. ' behind glows too') end
    if h < oldHeld * 0.8 then return fail(f[1] .. ' behind takes pixels from the glow') end
    put(f[2], -150 - 40 * i, 60)
    i, at = i + 1, n + 30
    if i > #fronts then
      PSTF_Note('pulse_front: ok')
      pstfTestTick = nil
    end
  end
end
