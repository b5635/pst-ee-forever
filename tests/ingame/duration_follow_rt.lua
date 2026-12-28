-- SPDX-License-Identifier: GPL-2.0-or-later
-- Duration audit driver, real time (docs/DURATION_AUDIT_RUNBOOK.md section 2): casts one spell with no fight
-- (PSTF_TBC_NOFIGHT=1) and notes an RT line for the owner once a second and at every change, until the effect is
-- gone; tools\duration_follow.ps1 -Mode rt|vanilla writes them to build\duration\<RES>.<owner>.<mode>.txt.
-- -Mode vanilla runs this same driver through tools\with_ini.ps1 -AllOff (every switch off = the engine's own
-- clock, the probes still work): the two files are the numerical A/B of runbook 3.3.
-- Prefix (the tool writes it): pstfDuration = {res, caster, cast, owner, rtSeconds, level, stats, saves, ...}
--   (the same table as the turn-based driver; turns/foeAttacks/... are not used here).
-- Lines: RT <seconds> on=<0|1> icon=<rN|none> hp=<n> stats=[<v,..>]   (PSTF_Note 'duration: ...')
--        DONE, or TEST FAIL: duration: <why> (the tool writes ERROR <why>).
-- on = a parent effect of <res> counting down (PSTF_Status raw list), an icon for <res>, or an attached object
-- (the same rule as the turn-based driver). Seconds are measured from the cast, 30 ticks to a second (the EE
-- world tick; TICKS_PER_SEC below).
-- The run ends 2 s after the effect goes (on=0), or at rtSeconds (default 200) with the effect still on (DONE,
-- no END: real time has no turns). If the effect never appears within 5 s of the cast, ERROR: the cast did not
-- land (a foe that is not the nearest enemy, a spell the engine refused).
-- FX lines need PSTF_FxLog (plan P1, not built yet): the RT-FX and visual columns are NO DATA until it exists.
local F = pstfDuration or {}
-- The EE world tick is 33.33 ms = 30 ticks/s on this build (log "smooth: ... EE tick 33.33 ms = 30 ticks/s",
-- 2026-12-28). Every "second" below is measured in these ticks; the first version of this driver assumed the
-- classic 15 ticks/s and reported every RT second twice the real one (Blessing, dur 30, ran to RT 60).
local TICKS_PER_SEC = 30
local frames, castFrame, issued = 0, 0, false
local caster, owner, foe = nil, nil, 0x180018
local lastLine, lastEmit, landed, goneAt = '', -999, false, nil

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
  PSTF_SetHp(f, 1000, 1000)
end

function pstfTestTick()
  frames = frames + 1
  if frames == 3 then
    local s = slotOf(F.caster or 'Grace')
    if s < 0 then return fail('no ' .. tostring(F.caster) .. ' in the party (use save 000000990)') end
    caster = PSTF_PartyId(s)
    if F.level then
      if (F.caster or 'Grace') == 'Nameless' then C:Eval('ChangeStat(Myself,LEVEL2,' .. F.level .. ',SET)', s)
      else C:Eval('ChangeStat(Myself,LEVEL,' .. F.level .. ',SET)', s) end
    end
  end
  if frames == 30 and F.owner == 'foe' then PSTF_MakeEnemy(foe) rig(foe) end
  if frames == 33 and not issued then
    issued = true
    castFrame = frames
    owner = (F.owner == 'foe' and foe) or caster
    if F.owner ~= 'foe' and F.owner ~= 'self' and slotOf(F.owner) >= 0 then
      owner = PSTF_PartyId(slotOf(F.owner))
    end
    PSTF_EvalAs(caster, F.cast, 1)
    return
  end
  if not issued or not owner or frames <= castFrame + 2 then return end
  local on, icon, h, st = sample(owner)
  if on == 1 then landed = true end
  if not landed then
    if frames - castFrame > 5 * TICKS_PER_SEC then  -- 5 s: a real-time cast resolves well inside that
      return fail('the spell never landed on the owner (no effect, no icon, no attached object in 5 s)')
    end
  elseif on == 0 then
    if not goneAt then goneAt = frames end
    if frames - goneAt >= 2 * TICKS_PER_SEC then  -- 2 s after it went: the file has the whole curve
      note('DONE')
      pstfTestTick = nil
      return
    end
  end
  local sec = (frames - castFrame) / TICKS_PER_SEC
  local line = string.format('RT %.1f on=%d icon=%s hp=%d stats=[%s]', sec, on, icon, h, st)
  if line ~= lastLine or frames - lastEmit >= TICKS_PER_SEC then
    note(line)
    lastLine, lastEmit = line, frames
  end
  if frames - castFrame > (F.rtSeconds or 200) * TICKS_PER_SEC then
    note('DONE')  -- the cap: the effect may still be on (a long one); Part B reads the last RT line
    pstfTestTick = nil
    return
  end
end