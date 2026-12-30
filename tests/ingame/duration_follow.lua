-- SPDX-License-Identifier: GPL-2.0-or-later
-- Duration audit driver, turn-based (docs/DURATION_AUDIT_RUNBOOK.md section 2): follows one spell's effect on its
-- owner turn by turn and notes the runbook's lines; tools\duration_follow.ps1 -Mode tb writes them to
-- build\duration\<RES>.<owner>.tb.txt. Prefix (the tool writes it):
--   pstfDuration = {res = 'SPWI101', caster = 'Grace', cast = 'SpellNoDec(Myself,1101)', owner = 'self',
--                   turns = 8, level = 14, stats = {9, 10}, saves = 'fail', pre = '', foePre = '',
--                   foeAttacks = '', casterAttacks = false, during = true, foeHp = 0, ownerHp = 0, kill = ''}
-- Lines (PSTF_Note 'duration: ...'; the tool strips the prefix):
--   STEP cast-turn on=<0|1> icon=<rN|none> state=<hex> hp=<n> stats=[<v,..>]   the owner at the end of the cast turn
--   STEP other-turn <name> on=.. icon=.. hp=..                                 the owner during another creature's turn
--   STEP own-turn <K> on=.. icon=.. state=.. hp=.. hits=<n> acted=<0|1> lost=<0|1> stats=[..]
--   END own-turn <K> | END other-turn <name>                                   the first sample where it is gone
--   DONE | (TEST FAIL: duration: <why> -> the tool writes ERROR <why>)
-- owner = self | foe | hit | a party member's name. 'foe' = the Hive thug PSTF_MakeEnemy rigs (it always fails its
-- saves unless saves = 'pass'). K counts the owner's own turns in the plan's numbering: for owner = self the cast
-- turn is turn 1, the next is 2; for anyone else the owner's first turn is 1. The run follows own turns up to
-- `turns`, then DONE (no END: the effect is still on -- the runbook's "long" rows).
-- END (any step) fires only at the first sample where the effect is GONE, i.e. after it has been seen on at least
-- once (landed). on=0 before it has landed (a round-clocked onset, a spell with no timed effect) is not "gone": the
-- run goes on, so a spell that is over within the cast turn shows on=0 at STEP cast-turn and gets no END line.
-- on = a parent effect of <res> counting down (PSTF_Status raw list), an icon for <res>, or an attached object.
-- hits = HP lost across this turn start (the round clock's 75-tick step, measured tick by tick); acted = the owner
-- used its action or moved during the turn; lost = the module's own turn-lost check (2 ticks in, round_rules.h
-- LosesTurn: sleeping 0x1, stunned 0x8, helpless 0x20, frozen 0x40, stone 0x80; dead 0x800 is not a turn).
-- The own-turn STEP is noted when that turn ends (so acted/lost cover the whole turn); its on/icon/state/hp/hits
-- are from the turn start, after the round clock stepped (pstfTestTick runs after the shift).
-- FX lines need PSTF_FxLog (plan P1, not built yet): the visual columns are NO DATA until it exists.
-- `during` is accepted for the runbook's commands but changes nothing here: the owner is sampled at every other
-- creature's turn start anyway (one STEP other-turn per such turn).
local F = pstfDuration or {}
local frames, cur, turnStart = 0, -1, 0
local caster, owner, foe = nil, nil, 0x180018
local castFrame, issued, castTurnOver, ended = nil, false, false, false
local foeMade, madeFrame = false, 0  -- the fight starts only after the caster's -Level change has really applied
local endAsked = -1000  -- rate-limit the caster's End Turn requests while the module settles a spell
local moved, jumpFrame, jumpTurn = false, 0, -1  -- the caster stepped next to the fixed foe for this row
local parked = false  -- other hostiles moved away so NearestEnemyOf really is the fixed foe
local landed = false  -- the effect has been seen on at least one sample: END fires only once it has been on and is gone
local ownK, pending = (F.owner == 'self' and 1 or 0), nil
local snap0, fx0 = {}, {}
local prevHp = -1

local function note(m) PSTF_Note('duration: ' .. m) end
local function fail(m) PSTF_Note('TEST FAIL: duration: ' .. m) pstfTestTick = nil end
local function hp(id) local _, _, h = PSTF_SpritePos(id, 1) return h or -1 end
local function pos(id) local x, y = PSTF_SpritePos(id, 1) return x or 0, y or 0 end
local function hasBit(s, k) return math.floor(s / (2 ^ k)) % 2 == 1 end
local function losesTurn(s)
  s = s or -1
  return s >= 0 and not hasBit(s, 11) and (hasBit(s, 0) or hasBit(s, 3) or hasBit(s, 5) or hasBit(s, 6) or hasBit(s, 7))
end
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
local function nameOf(id)
  for k = 0, 7 do
    if PSTF_PartyId(k) == id then
      local i = 0
      for v in PSTF_PartyNames():gmatch('[^,]+') do
        if i == k then return v end
        i = i + 1
      end
    end
  end
  if id == foe then return 'foe' end
  return string.format('foe%X', id)
end
-- on, icon, state, hp, stats of the owner now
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
  if F.effectOp and F.effectOp > 0 and PSTF_HasEffect(id, F.effectOp, 1) > 0 then on = 1 end
  local st = (#(F.stats or {}) > 0) and PSTF_Stat(id, (table.unpack or unpack)(F.stats)) or ''
  return on, icon, PSTF_State(id, 1) or 0, hp(id), st
end
-- The lasting pictures and spell objects on the owner, "kind:ticks;.." (255 = a plain picture): D4/D5, they end with the effect.
local function attached(id)
  local _, _, all = PSTF_Attached(id, 1)
  return all or ''
end
local function noteOwnTurn()
  local p = pending
  pending = nil
  note(string.format('STEP own-turn %d on=%d icon=%s state=%X hp=%d hits=%d acted=%d lost=%d stats=[%s] att=[%s]',
    p.K, p.on, p.icon, p.state, p.hp, p.hits, p.acted and 1 or 0, p.lost, p.stats, p.att))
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
  -- A run is turn-based regardless of the mode the player last left in pst_forever.ini (turn_based=0 made every
  -- fight start in real time and PSTF_TbcCurrent stay -1, "no fight").
  if frames == 1 then PSTF_CombatMode(1, 'duration tb') end
  -- The engine's own party AI is not the turn-based party: with it on, a moved foe was attacked in real time before
  -- TBC opened the fight (Swarm row 54 found no fight). A player at the keyboard has it off.
  if frames == 1 and game and game:GetPartyAI() then game:ToggleAI() end
  if frames == 3 then
    -- One creature's turn at a time. PSTF_TbcCurrent is who has the player's orders: with [tbc] shared_turns party members
    -- next to each other act together, the orders go to the next of them while the spell is still on its way, and all of
    -- them get their round step as the group's turn begins (Blessing looked two turns late and stepped "at Morte": F-09).
    PSTF_SharedTurns(0)
    PSTF_Swarm(0)
    local s = slotOf(F.caster or 'Grace')
    if s < 0 then return fail('no ' .. tostring(F.caster) .. ' in the party (use save 000000990)') end
    caster = PSTF_PartyId(s)
    if F.pre and F.pre ~= '' then C:Eval(F.pre, s) end
    if F.level then
      if (F.caster or 'Grace') == 'Nameless' then C:Eval('ChangeStat(Myself,LEVEL2,' .. F.level .. ',SET)', s)
      else C:Eval('ChangeStat(Myself,LEVEL,' .. F.level .. ',SET)', s) end
    end
  end
  if not foeMade then
    local ready, v = true, 0
    if F.level and F.level > 0 then
      local st = ((F.caster or 'Grace') == 'Nameless') and 68 or 34  -- LEVEL2 for the mage, LEVEL for Grace
      v = tonumber((PSTF_Stat(caster, st) or ''):match('-?%d+')) or 0
      ready = v == F.level
    end
    if frames >= 30 and ready then
      PSTF_MakeEnemy(foe) rig(foe)
      foeMade, madeFrame = true, frames
      PSTF_Note(string.format('duration setup: caster level %d (wanted %s), fight starts at frame %d',
        v, tostring(F.level), frames))
    elseif frames >= 30 and frames > 180 then
      return fail('caster level ' .. tostring(v) .. ' was not set to ' .. tostring(F.level))
    end
  end
  if foeMade and F.kill and frames == madeFrame + 1 then
    PSTF_EvalAs(PSTF_PartyId(slotOf(F.kill)), 'Kill(Myself)', 1)
  end
  if frames < 33 then return end
  local id, _, _, used = PSTF_TbcCurrent()
  if id == -1 then
    if issued and not castTurnOver and hp(owner or foe) <= 0 then
      note('STEP cast-turn on=0 icon=none state=800 hp=0 stats=[] att=[]')  -- it died and the fight with it (Power Word, Kill)
      note('DONE')
      pstfTestTick = nil
      return
    end
    if frames > 600 then return fail('no fight') end
    return
  end
  if id ~= cur then
    if pending and not ended then noteOwnTurn() end  -- the owner's turn just ended: its STEP goes down now
    if issued and cur == caster and not castTurnOver then
      castTurnOver = true
      if F.owner == 'hit' then
        owner = nil
        for w, h0 in pairs(snap0) do
          if hp(w) ~= h0 or (fx0[w] and PSTF_Effects(w) ~= fx0[w]) then owner = w end
        end
        owner = owner or foe
      end
      local on, icon, state, h, st = sample(owner)
      if on == 1 then landed = true end
      note(string.format('STEP cast-turn on=%d icon=%s state=%X hp=%d stats=[%s] att=[%s]', on, icon, state, h, st, attached(owner)))
      if F.objects then
        PSTF_Note(string.format('duration debug: end of cast turn, caster %X owner %s', caster, tostring(owner)))
        PSTF_Note(string.format('duration debug: PSTF_Casts(caster) = %d', PSTF_Casts(caster)))
        PSTF_Objects(caster)
        PSTF_ProjectilesOf(caster)
        if F.allobjects then PSTF_Objects(-2) end
        if owner then PSTF_Effects(owner) end
      end
      -- No END here: on=0 at the cast turn can mean "not landed yet" (a round-clocked onset).
      if h <= 0 then
        -- The owner died in the cast turn (Deathbolt, row 62): it never gets an own turn, only the cast turn counts.
        note('DONE')
        pstfTestTick = nil
        return
      end
    end
    cur, turnStart = id, frames
    if castTurnOver and not ended and id == owner then
      ownK = ownK + 1
      if ownK > (F.turns or 8) then
        note('DONE')
        pstfTestTick = nil
        return
      end
      local on, icon, state, h, st = sample(owner)
      local hits = math.max(0, prevHp - h)
      local x0, y0 = pos(owner)
      if F.objects then
        PSTF_Effects(owner)
        local cx, cy = pos(caster)
        PSTF_Note(string.format('duration debug: own-turn %d caster %d,%d owner %d,%d', ownK, cx, cy, x0, y0))
      end
      if on == 1 then landed = true end
      if on == 0 and landed then
        note(string.format('END own-turn %d', ownK))
        note(string.format('ATT at the end [%s]', attached(owner)))
        ended = true
        note('DONE')
        pstfTestTick = nil
        return
      end
      pending = {K = ownK, on = on, icon = icon, state = state, hp = h, hits = hits, stats = st, att = attached(owner),
                 x0 = x0, y0 = y0, acted = false, lost = 0}
    end
  end
  -- The caster's first turn: for a foe-targeted or attack row it first teleports next to the fixed Hive thug
  -- (NearestEnemyOf otherwise picked another hostile, and moving the thug before the fight made the engine fight in
  -- real time), then casts. Its turn ends when its action is done (the module holds it for the spell).
  if id == caster and not issued then
    -- A cast at a party member by name (row 7 Aid, row 41 Flamewalk, row 65 Sensory Touch) needs the caster within
    -- range; row 7 otherwise fizzled while the self-cast row 6 worked. A self/area cast observed on an ally (row 2)
    -- keeps still. A named target is not a Myself cast.
    local partyOwner = F.owner ~= 'self' and F.owner ~= 'foe' and F.owner ~= 'hit' and slotOf(F.owner) >= 0
    local castAtOwner = partyOwner and not string.find(F.cast or '', 'Myself', 1, true)
    local needsMove = F.owner == 'foe' or F.foeAttacks or F.casterAttacks or castAtOwner
    local moveTo = (castAtOwner and PSTF_PartyId(slotOf(F.owner))) or foe
    if needsMove and not moved and frames == turnStart + 2 then
      local cx, cy = PSTF_SpritePos(caster, 1)
      local fx, fy = PSTF_SpritePos(moveTo, 1)
      local d = math.sqrt(((fx - cx) / 16) ^ 2 + ((fy - cy) / 12) ^ 2)
      if d <= 60 / 16 then
        -- Already as close as the 60 px teleport point: moving out to that point provokes an
        -- attack of opportunity and the engine queues (then drops) the cast (row 3 Curse, F-28).
        PSTF_Note(string.format('duration setup: caster %s %d,%d stays (%.1f ft from target %X at %d,%d)',
          tostring(F.caster), cx, cy, d, moveTo, fx, fy))
      else
        PSTF_Note(string.format('duration setup: caster %s %d,%d jumps next to target %X at %d,%d',
          tostring(F.caster), cx, cy, moveTo, fx, fy))
        PSTF_EvalAs(caster, string.format('JumpToPoint([%d.%d])', fx + 60, fy), 1)
      end
      moved, jumpFrame, jumpTurn = true, frames, turnStart
    else
      local ready
      if not needsMove then
        ready = frames == turnStart + 4
      elseif moved and jumpTurn == turnStart then
        ready = frames == jumpFrame + 12  -- the same turn went on: wait for the teleport, then cast
      elseif moved then
        ready = frames == turnStart + 4  -- the teleport ended the turn; cast on the next one
      else
        ready = false
      end
      if ready then
        issued, castFrame = true, frames
        owner = (F.owner == 'foe' and foe) or caster
        if F.owner ~= 'foe' and F.owner ~= 'self' and F.owner ~= 'hit' and slotOf(F.owner) >= 0 then
          owner = PSTF_PartyId(slotOf(F.owner))
        end
        for i = 1, 40 do
          local w = PSTF_FightId(i)
          if w == -1 then break end
          local fh = F.foeHp or 1000
          if not isParty(w) then PSTF_SetHp(w, fh, fh) end
          snap0[w] = (not isParty(w)) and fh or hp(w)
          if not isParty(w) then fx0[w] = PSTF_Effects(w) end
        end
        if F.ownerHp then PSTF_SetHp(owner, F.ownerHp) end
        prevHp = hp(owner)
        do
          local cx, cy = PSTF_SpritePos(caster, 1)
          local tx, ty = PSTF_SpritePos(moveTo, 1)
          if not parked and F.owner == 'foe' then
            -- Row 5 (Halo) and the area rows cast SpellNoDec(NearestEnemyOf(Myself), ...). The caster is
            -- 60 px from the fixed foe, but another Hive thug can be closer (row 5 picked one and the
            -- fixed foe's stats stayed unchanged, F-26). Park every other hostile away; the fixed foe
            -- stays, and the caster's nearest enemy is then the row's owner. The foe itself is not moved.
            for i = 1, 40 do
              local w = PSTF_FightId(i)
              if w == -1 then break end
              if not isParty(w) and w ~= foe then
                PSTF_EvalAs(w, string.format('JumpToPoint([%d.%d])', tx + 300, ty), 1)
              end
            end
            parked = true
            PSTF_Note('duration setup: parked the other hostiles away; NearestEnemyOf is the fixed foe')
          end
          PSTF_Note(string.format('duration setup: casting at caster %d,%d, target %X %d,%d (moved=%s)',
            cx, cy, moveTo, tx, ty, moved and 'yes' or 'no'))
        end
        PSTF_EvalAs(caster, F.cast, 1)
      end
    end
  end
  if F.objects and issued and castFrame and not castTurnOver and frames - castFrame >= 20 and
      (frames - castFrame) % 30 == 0 then
    PSTF_Note(string.format('duration debug: during cast, frame +%d', frames - castFrame))
    PSTF_ProjectilesOf(caster)
  end
  if id == caster and issued and not castTurnOver and frames - castFrame > 60 then
    local _, _, _, _, acting = PSTF_TbcCurrent()
    if not acting and frames - endAsked >= 15 then
      PSTF_EndTurn()
      endAsked = frames
    end
  elseif id ~= -1 and isParty(id) and frames == turnStart + 6 and not (id == caster and not castTurnOver)
      and not (F.casterAttacks and id == caster) then
    PSTF_EndTurn()  -- pass the other party members' turns; skip the caster while its cast turn is still resolving
  end
  if castTurnOver and F.foeAttacks and id == foe and frames == turnStart + 2 then
    PSTF_EvalAs(foe, 'Attack(' .. F.foeAttacks .. ')', 1)
  end
  if castTurnOver and F.casterAttacks and id == caster and frames == turnStart + 2 then
    PSTF_EvalAs(caster, 'Attack(NearestEnemyOf(Myself))', 1)
  end
  -- the owner during another creature's turn: once per such turn, 3 ticks in
  if castTurnOver and not ended and id ~= owner and frames == turnStart + 3 then
    local on, icon, _, h = sample(owner)
    if on == 1 then landed = true end
    note(string.format('STEP other-turn %s on=%d icon=%s hp=%d', nameOf(id), on, icon, h))
    if on == 0 and landed then
      note(string.format('END other-turn %s', nameOf(id)))
      ended = true
      note('DONE')
      pstfTestTick = nil
      return
    end
  end
  -- the owner's own turn: track acted (used its action or moved) and lost (the module's 2-tick check)
  if pending and id == owner then
    if frames == turnStart + 2 then pending.lost = losesTurn(PSTF_State(owner, 1) or 0) and 1 or 0 end
    if frames > turnStart and used == 1 then pending.acted = true end
    local x, y = pos(owner)
    if math.abs(x - pending.x0) > 8 or math.abs(y - pending.y0) > 8 then pending.acted = true end
  end
  if owner and not ended then prevHp = hp(owner) end
  if frames > 30000 then fail('timeout') end
end