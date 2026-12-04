-- SPDX-License-Identifier: GPL-2.0-or-later
-- HD creatures in a crowd: the 8-member party walks to and fro for a while, HD frames on from the first moment (cold), and
-- the log says how fast it drew, how many frames were read ahead and the longest load on the game thread. Then the same with
-- the engine's own sprites. Fails when a frame is refused or a load takes 60 ms or more. Shot: pst_forever\logs\hires_crowd.bmp.
--   tools\launch.ps1 -Save 000000200 -Lua tests\ingame\hires_crowd.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'}
--     -Until 'hires_crowd: ok|TEST FAIL' -Close -Timeout 200
local n, f0, t0, hd, x0, y0 = 0, nil, nil, nil, nil, nil
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) pstfTestTick = nil end
local function field(s, k) return tonumber(string.match(s, k .. '=(%-?[%d%.]+)')) end
local function fps(from, ticks) return (PSTF_SmoothFrames() - from) / (ticks * PSTF_SmoothTickMs() / 1000) end
function pstfTestTick()
  n = n + 1
  if n == 1 then x0, y0 = PSTF_SpritePos(PSTF_PartyId(0), 1) end
  if n % 60 == 10 then
    local d = math.floor(n / 60) % 2 == 0 and 220 or -220
    PSTF_GroupMove(x0 + d, y0 + (math.floor(n / 120) % 2) * 120)
  end
  if n == 20 then
    if field(PSTF_HiresSprites(), 'on') ~= 1 then return fail('HD sprites are off') end
    f0 = PSTF_SmoothFrames()
  end
  if n == 200 then PSTF_LightShot('pst_forever/logs/hires_crowd.bmp', 1) end
  if n == 320 then
    local s = PSTF_HiresSprites()
    hd = fps(f0, 300)
    PSTF_Note(string.format('hires_crowd: HD %.0f frames/s, %s', hd, s))
    if field(s, 'failed') ~= 0 or field(s, 'mismatch') ~= 0 then return fail('frames refused: ' .. s) end
    if field(s, 'draws') == 0 then return fail('no HD creature drawn') end
    if field(s, 'load_ms_max') >= 60 then return fail('a load took ' .. field(s, 'load_ms_max') .. ' ms') end
    PSTF_HiresSprites(0)
    f0 = PSTF_SmoothFrames()
  end
  if n == 620 then
    PSTF_Note(string.format('hires_crowd: ok HD %.0f frames/s, vanilla sprites %.0f', hd, fps(f0, 300)))
    pstfTestTick = nil
  end
end
