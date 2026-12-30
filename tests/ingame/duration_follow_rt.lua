-- SPDX-License-Identifier: GPL-2.0-or-later
-- Duration audit driver, real time (docs/DURATION_AUDIT_RUNBOOK.md section 2): casts one spell without turn-based
-- combat (PSTF_TBC_NOFIGHT=1) and notes an RT line for the owner once a second and at every change, until the effect
-- is gone; tools\duration_follow.ps1 -Mode rt|vanilla writes them to build\duration\<RES>.<owner>.<mode>.txt.
-- -Mode vanilla runs this same driver through tools\with_ini.ps1 -AllOff (every switch off = the engine's own
-- clock, the probes still work): the two files are the numerical A/B of runbook 3.3.
-- Prefix (the tool writes it): pstfDuration = {res, caster, cast, owner, rtSeconds, level, stats, saves, ...}
--   (the same table as the turn-based driver; turns and during are not used here; foeAttacks and casterAttacks
--   make the foe hostile and issue the attack after the cast).
-- Lines: RT <seconds> on=<0|1> icon=<rN|none> hp=<n> stats=[<v,..>]   (PSTF_Note 'duration: ...')
--        DONE, or TEST FAIL: duration: <why> (the tool writes ERROR <why>).
-- on = a parent effect of <res> counting down (PSTF_Status raw list), an icon for <res>, or an attached object
-- (the same rule as the turn-based driver); -Mode vanilla has no icons (icon=none on every line), only the first.
-- Seconds are game seconds from the cast, read from the world clock (15 ticks to a second; WORLD_TICKS below).
-- The run ends 2 s after the effect goes (on=0), or at rtSeconds (default 200) with the effect still on (DONE,
-- no END: real time has no turns). No effect within 10 s of the cast (a slow spell casts for 5): DONE when the owner's
-- HP or tracked stats changed in that time (a spell that only hits, heals or changes a stat, such as Halo/Prayer),
-- else ERROR: the cast did not land (a foe that is not the nearest enemy, a spell the engine refused). A stats-only
-- effect is followed until its stats return to the cast-time values, or the rtSeconds cap (DONE, a long effect: it
-- has no icon in real time).
-- FX lines need PSTF_FxLog (plan P1, not built yet): the RT-FX and visual columns are NO DATA until it exists.
local F = pstfDuration or {}
-- The engine counts effect time in world ticks, 15 to a game second (ResolveEffect: seconds x 15). pstfTestTick is no
-- measure of it: it runs once per loop iteration, two of them to a world tick (the log's "EE tick 33.33 ms = 30 ticks/s"
-- is that loop, Maximum Frame Rate). Counted at 15 a second, a 30 s Blessing (450 world ticks, 900 calls) read as 60 s.
local WORLD_TICKS = 15
local frames, issued = 0, false
local castAt, hp0 = 0, -1
local caster, owner, foe = nil, nil, 0x180018
local lastLine, lastEmit, landed, goneAt, hurt, casterAttacked = '', -999, false, nil, false, false
local stat0, statOnly = nil, false  -- an effect whose only mark is a stat (Halo AC, Prayer) has no icon in RT

local function note(m) PSTF_Note('duration: ' .. m) end
local function fail(m) PSTF_Note('TEST FAIL: duration: ' .. m) pstfTestTick = nil end
local function hp(id) local _, _, h = PSTF_SpritePos(id, 1) return h or -1 end
local function slotOf(name)
  local i = 0
  for v in PSTF_PartyNames():gmatch('[^,]+') do
    if v == name then return i end
    i = i + 1
  end
  return -1
end
local function isParty(id)
  for k = 0, 7 do if PSTF_PartyId(k) == id then return true end end
  return false
end
local function sample(id)
  local _, icons, raw = PSTF_Status(id, 1)
  local on, icon = 0, 'none'
  if icons then
    for e in icons:gmatch('[^;]+') do
      local res, r = e:match('^(%S+)%s+%S+%s+%d+%s+r(%d+)')
      if res == F.res then on, icon = 1, 'r' .. r break end
    end
  end
  if raw and on == 0 then
    for tok in raw:gmatch('%S+') do
      local par, left = tok:match('^%d+:([^:]+):%d+:(%d+)$')
      if par == F.res and tonumber(left) > 0 then on = 1 break end
    end
  end
  if raw and on == 0 and raw:find('attached:', 1, true) then on = 1 end
  local st = (#(F.stats or {}) > 0) and PSTF_Stat(id, (table.unpack or unpack)(F.stats)) or ''
  return on, icon, hp(id), st
end
local function rig(f)
  local first = 1
  for _, st in ipairs({'SAVEVSDEATH', 'SAVEVSWANDS', 'SAVEVSPOLY', 'SAVEVSBREATH', 'SAVEVSSPELL'}) do
    PSTF_EvalAs(f, 'ChangeStat(Myself,' .. st .. ',' .. (F.saves == 'pass' and -10 or 30) .. ',SET)', first)
    first = 0
  end
  PSTF_EvalAs(f, 'ChangeStat(Myself,RESISTMAGIC,0,SET)', 0)
  if F.foePre and F.foePre ~= '' then PSTF_EvalAs(f, F.foePre, 0) end
  local h = F.foeHp or 1000  -- as the turn-based driver's: a Power Word asks for few HP
  PSTF_SetHp(f, h, h)
end

function pstfTestTick()
  frames = frames + 1
  -- The real-time game's party AI would auto-attack the foe we turn hostile and may override the queued cast
  -- (the S190 real-time tests turn it off for the same reason). The game closes at the end, so no restore is needed.
  if frames == 1 and game and game:GetPartyAI() then game:ToggleAI() end
  if frames == 3 then
    local s = slotOf(F.caster or 'Grace')
    if s < 0 then return fail('no ' .. tostring(F.caster) .. ' in the party (use save 000000990)') end
    caster = PSTF_PartyId(s)
    if F.pre and F.pre ~= '' then C:Eval(F.pre, s) end
    if F.level then
      if (F.caster or 'Grace') == 'Nameless' then C:Eval('ChangeStat(Myself,LEVEL2,' .. F.level .. ',SET)', s)
      else C:Eval('ChangeStat(Myself,LEVEL,' .. F.level .. ',SET)', s) end
    end
  end
  if frames == 10 and (F.owner == 'foe' or F.foeAttacks or F.casterAttacks) then
    local cx, cy = PSTF_SpritePos(caster, 1)
    PSTF_EvalAs(foe, string.format('JumpToPoint([%d.%d])', cx + 60, cy), 1)
  end
  if frames == 30 and (F.owner == 'foe' or F.foeAttacks or F.casterAttacks) then PSTF_MakeEnemy(foe) rig(foe) end
  if frames == 31 and F.kill then
    PSTF_EvalAs(PSTF_PartyId(slotOf(F.kill)), 'Kill(Myself)', 1)
  end
  if frames == 33 and not issued then
    issued = true
    castAt = PSTF_WorldTicks()
    owner = (F.owner == 'foe' and foe) or caster
    if F.owner ~= 'foe' and F.owner ~= 'self' and slotOf(F.owner) >= 0 then
      owner = PSTF_PartyId(slotOf(F.owner))
    end
    if F.ownerHp then PSTF_SetHp(owner, F.ownerHp) end
    hp0 = hp(owner)
    local _, _, _, st0 = sample(owner)
    stat0 = st0
    PSTF_EvalAs(caster, F.cast, 1)
    return
  end
  if frames == 35 and F.foeAttacks and F.foeAttacks ~= '' then
    PSTF_EvalAs(foe, 'Attack(' .. F.foeAttacks .. ')', 1)
  end
  if not issued or not owner then return end
  local now = PSTF_WorldTicks()
  if now <= castAt then return end
  local on, icon, h, st = sample(owner)
  local statChanged = stat0 ~= nil and st ~= stat0
  if on == 1 then
    landed = true
    statOnly = false
    goneAt = nil
  elseif statChanged and not landed then
    -- A stat-only effect (Halo's AC, Prayer) has no parent/icon here; its stat is the mark.
    landed = true
    statOnly = true
  end
  if on == 1 and F.casterAttacks and not casterAttacked then
    casterAttacked = true
    PSTF_EvalAs(caster, 'Attack(NearestEnemyOf(Myself))', 1)
  end
  hurt = hurt or h ~= hp0
  if not landed then
    if now - castAt > 40 * WORLD_TICKS then  -- the big spells play their show first
      if hurt then
        note('DONE')
        pstfTestTick = nil
        return
      end
      return fail('the spell never landed on the owner (no effect, no icon, no attached object, no HP or stat change in 40 s)')
    end
  elseif on == 0 then
    if statOnly then
      -- Follow the stat until it returns to the cast-time value; an effect that stays
      -- (permanent AC) runs to the rtSeconds cap and is reported DONE, as a long effect.
      if st == stat0 then
        if not goneAt then goneAt = now end
        if now - goneAt >= 2 * WORLD_TICKS then
          note('DONE')
          pstfTestTick = nil
          return
        end
      else
        goneAt = nil
      end
    else
      if not goneAt then goneAt = now end
      if now - goneAt >= 2 * WORLD_TICKS then  -- 2 s after it went: the file has the whole curve
        note('DONE')
        pstfTestTick = nil
        return
      end
    end
  end
  local sec = (now - castAt) / WORLD_TICKS
  local line = string.format('RT %.1f on=%d icon=%s hp=%d stats=[%s]', sec, on, icon, h, st)
  local what = string.format('%d %s %d %s', on, icon, h, st)
  if what ~= lastLine or now - lastEmit >= WORLD_TICKS then
    note(line)
    lastLine, lastEmit = what, now
  end
  if now - castAt > (F.rtSeconds or 200) * WORLD_TICKS then
    note('DONE')  -- the cap: the effect may still be on (a long one); Part B reads the last RT line
    pstfTestTick = nil
    return
  end
end
