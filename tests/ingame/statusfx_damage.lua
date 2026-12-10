-- SPDX-License-Identifier: GPL-2.0-or-later
-- In-game test for the statusfx damage-hit effects (fire, magic fire, cold, magic cold, electricity, acid,
-- poison, stunning; nothing for weapon damage).
-- Run: tools\launch.ps1 -Save 000000126 -Lua tests\ingame\statusfx_damage.lua
--      -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'statusfx_damage: ok|TEST FAIL' -Close -Timeout 240
-- Each step deals real damage the engine's way (op 12, 3 HP, the type in param2's high word) to a party member
-- (HP raised first): the damage hook must report it, the matching effect start on that creature, a light flash
-- be thrown (and drawn by the lighting pass when [lighting] is on). Slashing damage starts nothing.
-- Shots: pst_forever/logs/dmg_<effect>.bmp (world pass, ~0.25 s after the hit).
local function fail(msg) PSTF_Note('TEST FAIL: ' .. msg) pstfTestTick = nil end
local steps = {
  {0x00080000, 'burn'}, {0x02000000, 'spectral'}, {0x00020000, 'frost'}, {0x04000000, 'rime'},
  {0x00040000, 'shock'}, {0x00010000, 'corrode'}, {0x00200000, 'toxin'}, {0x08000000, 'daze'},
  {0x01000000, ''},  -- slashing: no effect
}
-- Optional prefix (the options window's preview, tools\record_config_media.ps1): pstfDmgAmount = HP per hit (3),
-- pstfDmgOnly = 'burn,frost,..' (only those steps, no slashing).
local amount = pstfDmgAmount or 3
if pstfDmgOnly then
  local keep = {}
  for _, s in ipairs(steps) do
    if s[2] ~= '' and (',' .. pstfDmgOnly .. ','):find(',' .. s[2] .. ',', 1, true) then keep[#keep + 1] = s end
  end
  steps = keep
end
local n, party, step, at, try = 0, {}, 0, 0, 0
local ev0, st0, fl0, lit0
local function has(list, name) return (',' .. list .. ','):find(',' .. name .. ',', 1, true) ~= nil end

function pstfTestTick()
  n = n + 1
  if n == 3 then
    for s = 0, 7 do
      local id = PSTF_PartyId(s)
      if id ~= -1 then party[#party + 1] = id end
    end
    if #party < 1 then return fail('no party') end
    for _, id in ipairs(party) do PSTF_SetHp(id, 400, 400) end
    ev0, st0, fl0, lit0 = PSTF_StatusFxHits()
    return
  end
  if n < 10 then return end
  if step == 0 or n - at == 45 then
    if step > 0 then  -- check the previous step
      local s = steps[step]
      local id = party[(step - 1 + try) % #party + 1]
      local ev, st, fl, lit, live, last = PSTF_StatusFxHits()
      if ev == ev0 and try + 1 < #party then  -- no HP lost: that one resists the type; the next member
        PSTF_Note('statusfx_damage: ' .. string.format('%X', s[1]) .. ' took no HP from ' .. string.format('%X', id) .. ', next member')
        try = try + 1
        at = n
        PSTF_StatusFxApply(party[(step - 1 + try) % #party + 1], 12, amount, s[1], 0)
        return
      end
      local names, parts = PSTF_StatusFxOn(id)
      PSTF_Note('statusfx_damage: ' .. string.format('%X', s[1]) .. ' -> events ' .. (ev - ev0) .. ' starts ' ..
        (st - st0) .. ' flashes ' .. (fl - fl0) .. ' lit frames ' .. (lit - lit0) .. ' last ' .. last ..
        ' particles ' .. parts)
      if ev - ev0 < 1 then return fail('damage type ' .. string.format('%X', s[1]) .. ': the damage hook saw no hit') end
      if s[2] ~= '' then
        if last ~= s[2] then return fail('expected effect ' .. s[2] .. ', last hit played "' .. last .. '"') end
        if st - st0 < 1 then return fail(s[2] .. ': no effect started') end
        if fl - fl0 < 1 then return fail(s[2] .. ': no light flash') end
        if PSTF_LightState and lit - lit0 < 1 then return fail(s[2] .. ': the lighting pass drew no flash') end
      elseif st ~= st0 or fl ~= fl0 then
        return fail('slashing damage started an effect')
      end
    end
    step = step + 1
    if step > #steps then
      PSTF_Note('statusfx_damage: ok')
      pstfTestTick = nil
      return
    end
    at, try = n, 0
    ev0, st0, fl0, lit0 = PSTF_StatusFxHits()
    local id = party[(step - 1) % #party + 1]
    PSTF_StatusFxApply(id, 12, amount, steps[step][1], 0)
    return
  end
  if n - at == 8 and steps[step][2] ~= '' then
    PSTF_LightShot('pst_forever/logs/dmg_' .. steps[step][2] .. '.bmp')
  end
end
