# SPDX-License-Identifier: GPL-2.0-or-later
# Story scripts with a guest playing a companion (docs/MULTIPLAYER_PLAN.md, "Story audit"), two windows on this PC. Every step starts
# its own game (about a minute each), so one that leaves the party in pieces does not spoil the next:
#   M8 a soak with every module on: fights, spells, journeys (about 6 minutes)
#   V1 a guest votes on a dialogue reply (M7)
#   S1 into the Lady's Maze   S2 and out again, everybody back in the hands that had them
#   S7 a guest's companion leaves and joins again   S9 TeleportParty, from the host's and from the guest's PC
#   S10 a cutscene: mode on and off on both PCs   S13 ExploreMapChunk   S14 variables   S15 a guest talks to somebody
#   S16 a guest takes an exit   S3 the tomb   S6 the Dreambuilder's dream and back (S8: everybody is with who played them)
#   S4 the portal to the Fortress   S5 the foundry after the sabotage   S9D the Nameless One dies   S11 a movie   S12 the game is over
# Needs New-MpSecond (mp_lib.ps1) and a deploy. Pictures and both logs in build\mp.
#   tools\mp\test_story.ps1 [-Only S1,S2] [-Off]   (-Off: the engine's own way, S1, S2 and S7 fail: the toggle check)
param([string[]]$Only = @('M8', 'V1', 'S1', 'S2', 'S7', 'S9', 'S10', 'S13', 'S14', 'S15', 'S16', 'S3', 'S4', 'S5', 'S6', 'S9D', 'S11', 'S12'), [hashtable]$Ini = @{}, [switch]$Off, [string]$Save = '000000126')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'mp_lib.ps1')
. (Join-Path $MpRoot 'tools\game_lock.ps1')
$lock = Enter-Game
$fail = 0
$want = @{ 'tbc.turn_based' = '0' }
foreach ($k in $Ini.Keys) { $want[$k] = $Ini[$k] }
function Check([bool]$ok, [string]$what) { Write-Host "$(if ($ok) { 'ok  ' } else { 'FAIL' }) $what"; if (-not $ok) { $script:fail++ } }
function Both([string]$expr) { (Get-MpValue host $expr), (Get-MpValue client $expr) }
function Same([string]$expr, [string]$what) { $h, $c = Both $expr; Check ($h -and $h -eq $c) "${what}: $h | $c"; $h }
function Step([string]$id, [scriptblock]$run, [string]$From = $Save, [hashtable]$Env = @{}, [hashtable]$More = @{}) {
  if ($id -notin $Only) { return }
  Write-Host "-- $id"
  try {
    $all = $want.Clone(); foreach ($k in $More.Keys) { $all[$k] = $More[$k] }
    foreach ($k in $Env.Keys) { [Environment]::SetEnvironmentVariable($k, $Env[$k]) }
    Start-Mp -Ini $all
    Join-Mp $From
    Start-MpWorld
    Start-Sleep 3
    if ($Off) { foreach ($w in 'host', 'client') { Send-Mp $w 'PSTF_StoryFix(0)' } }
    & $run
    Write-Host "     $(Get-MpValue host 'PSTF_StoryFix()')"; Write-Host "     $(Get-MpValue client 'PSTF_StoryFix()')"
    foreach ($w in 'host', 'client') { Check ((Read-MpLog $w) -notmatch 'cmd \d+: (?!ok)|faulted|CRASH [(]') "$w log clean" }
  } catch {
    Check $false "${id}: $_"
    foreach ($w in 'host', 'client') { try { Save-MpShot $w "fail_${id}_$w" } catch { Write-Host "     $_" } }
  } finally {
    Stop-Mp
    foreach ($k in $Env.Keys) { [Environment]::SetEnvironmentVariable($k, $null) }
    foreach ($w in 'host', 'client') { Copy-Item "$MpOut\$w.log" "$MpOut\story_${id}_$w.log" -Force -ErrorAction SilentlyContinue }
  }
}
# The party as "name:player" (who plays each), from the engine's own list of both PCs.
$party = "(function() local t = {}; for i = 0, 8 do local p = PSTF_PartyId(i); if p and p ~= -1 then t[#t + 1] = PSTF_Net(p):match('id=(%S+)') end end; return #t .. ' ' .. table.concat(t, ' ') end)()"
$mine = "(function() local t = {}; for i = 0, 8 do local p = PSTF_PartyId(i); if p and p ~= -1 and PSTF_Net(p):find('mine=1') then t[#t + 1] = i + 1 end end; return #t > 0 and table.concat(t, ',') or 'nobody' end)()"
$area = 'PSTF_AreaRes()'
$free = "(function() return 'cutscene ' .. tostring((PSTF_Cutscene())) .. ' world ' .. tostring(e:GetActiveEngine() == e:GetEngineWorld()) end)()"
function State([string]$when) {
  foreach ($w in 'host', 'client') { Write-Host "     $when ${w}: $(Get-MpValue $w $area), party $(Get-MpValue $w $party), plays $(Get-MpValue $w $mine), $(Get-MpValue $w $free)" }
}
function As([string]$who, [int]$slot, [string]$bcs) { Send-Mp $who "PSTF_EvalAs(PSTF_PartyId($slot), [[$bcs]], 1)" }
# One step of the talk on screen: a reply not picked yet, else the last one (always the first goes round in circles).
$answer = 'said = said or {}; if hasDialogResponse and #dialogOverflowTable == 0 and dialogResponses and dialogResponses[1] then local r = dialogResponses[#dialogResponses]; for _, x in ipairs(dialogResponses) do if not said[tostring(x.text)] then r = x break end end; said[tostring(r.text)] = 1; worldScreen:OnDialogReplyClick(r.marker) else onDialogButtonClick() end'
# The host's party walks out by a travel region, as a player's click.
function Leave([string]$name, [string]$who = 'host') {
  $r = Get-MpValue $who "(function() for id, k, n, x, y in PSTF_Regions():gmatch('(%-?%d+):(%a+):%-?%d+:%-?%d+:([^:]*):[^:]*:(%-?%d+),(%-?%d+);') do if k == 'travel' and n:lower() == ('$name'):lower() then return id .. ' ' .. x .. ' ' .. y end end return nil end)()"
  if ($r -eq 'nil') { throw "no exit $name here: $(Get-MpValue $who 'PSTF_Regions()')" }
  $id, $x, $y = $r -split ' '
  foreach ($w in 'host', 'client') {
    Send-Mp $w "for i = 0, 8 do local p = PSTF_PartyId(i); if p and p ~= -1 and PSTF_Net(p):find('mine=1') then PSTF_EvalAs(p, 'JumpToPoint([$x.$y])', 1) end end"
  }
  Start-Sleep 2
  Send-Mp $who "PSTF_CenterAt($x, $y); game:SelectAll()"  # an exit takes no click with nobody selected
  $was = Get-MpValue $who $area
  $where = "(function() local t = {}; for i = 0, 8 do local p = PSTF_PartyId(i); if p and p ~= -1 then local x, y = PSTF_SpritePos(p); t[#t + 1] = math.floor(x) .. ',' .. math.floor(y) end end; return table.concat(t, ' ') end)()"
  Write-Host "     to $name ($x,$y), the party at $(Get-MpValue host $where)"
  Send-Mp $who "local x, y = PSTF_ObjectPoint($id); if x < 0 then x, y = $x, $y end; PSTF_ClickObject($id, x, y)"
  Start-Sleep 6
  if ((Get-MpValue $who $area) -eq $was) { Write-Host "     6 s later at $(Get-MpValue host $where), $(Get-MpValue host "PSTF_Queue(PSTF_PartyId(0))")"; Save-MpShot host "leave_${name}" }
}
try {
  Step M8 {
    # Every module on, as the ini ships them: two fights with every turn played by the game, spells, two journeys. After each part both
    # PCs must hold the same party, hit points and places; both draw at the same tick rate.
    $hp = "(function() local t = {}; for i = 0, 8 do local p = PSTF_PartyId(i); if p and p ~= -1 then local _, _, hp = PSTF_Stats(p); t[#t + 1] = math.floor(hp) end end; return table.concat(t, ' ') end)()"
    $spot = "(function() local t = {}; for i = 0, 8 do local p = PSTF_PartyId(i); if p and p ~= -1 then local x, y = PSTF_SpritePos(p); t[#t + 1] = math.floor(x) .. ',' .. math.floor(y) end end; return table.concat(t, ' ') end)()"
    function Alike([string]$when) {
      Start-Sleep 4
      [void](Same $area "$when, same area"); [void](Same $party "$when, same party"); [void](Same $hp "$when, same hit points"); [void](Same $free "$when, both can play on")
      $h, $c = Both $spot; $far = 0
      $a = $h -split '[ ,]'; $b = $c -split '[ ,]'
      for ($i = 0; $i -lt $a.Count; $i++) { $far = [math]::Max($far, [math]::Abs([int]$a[$i] - [int]$b[$i])) }
      Check ($far -le 32) "$when, same places (at most $far px apart)"
    }
    Alike 'start'
    $before = Both $mine
    foreach ($n in 1, 2) {
      foreach ($w in 'host', 'client') { Send-Mp $w 'PSTF_Perf(1); m8f, m8t, m8c = PSTF_SmoothFrames(), PSTF_SmoothTicks(), Infinity_GetClockTicks()' }
      foreach ($k in 1..3) { Send-Mp host 'PSTF_MakeEnemyNearest()' }
      foreach ($w in 'host', 'client') { Wait-MpTrue $w "PSTF_TbcNet(1):find('running=1') ~= nil" 20 }
      Send-Mp host "for i = 1, 40 do local id = PSTF_FightId(i); if not id or id == -1 then break end; if PSTF_Side(id) == 2 then PSTF_SetHp(id, 90, 90) end end"
      Send-Mp host 'PSTF_EvalAs(PSTF_PartyId(0), "SpellNoDec(NearestEnemyOf(Myself),2107)")'
      Send-Mp client 'for i = 0, 8 do local p = PSTF_PartyId(i); if p and p ~= -1 and PSTF_Net(p):find("mine=1") then PSTF_EvalAs(p, "SpellNoDec(NearestEnemyOf(Myself),2107)") end end'
      Wait-MpTrue host "PSTF_TbcNet(1):find('running=0') ~= nil" 240
      Wait-MpTrue client "PSTF_TbcNet(1):find('running=0') ~= nil" 10
      foreach ($w in 'host', 'client') {
        Write-Host "     fight $n ${w}: $(Get-MpValue $w "(function() local s = (Infinity_GetClockTicks() - m8c) / 1000; return string.format('%.0f s, %.1f draws/s, %.2f ticks/s', s, (PSTF_SmoothFrames() - m8f) / s, (PSTF_SmoothTicks() - m8t) / s) end)()")"
      }
      Write-Host "     $(@((Read-MpLog host) -split "`r?`n" | Where-Object { $_ -match 'tbc: fight \d+ over' })[-1])"
      Alike "after fight $n"
      Leave $(if ($n -eq 1) { 'to0402' } else { 'to0400' })
      Start-Sleep 25
      Alike "after journey $n"
    }
    $after = Both $mine
    Check ("$before" -eq "$after") "everybody in the same hands: $before | $after"
    Save-MpShot host 'm8_host'; Save-MpShot client 'm8_client'
  } -Env @{ PSTF_TBC_AUTOPARTY = '1' } -More @{ 'tbc.turn_based' = '1'; 'lighting.enabled' = '1'; 'gore.enabled' = '1'; 'statusfx.enabled' = '1'; 'smooth.interpolation' = '1'
    'hires.areas' = '1'; 'hires.sprites' = '1'; 'hires.effects' = '1'; 'hires.animations' = '1'; 'hires.portraits' = '1'; 'dialogue.rolls' = '1'; 'locks.rolls' = '1' }
  Step V1 {
    $a = Get-MpValue host 'PSTF_PartyId(0)'; $m = Get-MpValue host 'PSTF_PartyId(3)'
    foreach ($do in 'SetGlobal("Skeleton_Examine","GLOBAL",1)', 'SetGlobal("Morte_Skel_Mort_Quip2","GLOBAL",1)') { Send-Mp host "PSTF_EvalAs($a, '$do')" }
    Send-Mp host "PSTF_EvalAs($m, 'StartDialogOverride(""DSKELW"",Protagonist)', 1)"
    Wait-MpTrue host 'hasDialogResponse and #dialogTable > 0' 10
    Start-Sleep 1
    $row = Get-MpValue client '(function() for k in ipairs(dialogTable) do if mpIsVoteRow(k) then return k end end return nil end)()'
    Check ($row -ne 'nil') "the guest has a row to vote on: $row"
    $node = Get-MpValue host 'PSTF_DlgNode()'
    $text = Get-MpValue client "mpOptionKey(dialogTable[$row].text)"
    # the click a player makes: the list's own action on the selected row
    Send-Mp client "worldPlayerDialogSelection = $row; getDialogEntryText($row); assert(getDialogRowClickable($row)); mpVoteDialog($row)"
    Start-Sleep 1
    $sees = "(function() for k in ipairs(dialogTable) do local t = getDialogEntryText(k); if t and t:find('suggests') then return mpOptionKey(dialogTable[k].text) end end return nil end)()"
    $got = Get-MpValue host $sees
    Check ($got -eq $text) "the host sees the suggestion on the same reply: '$text' | '$got'"
    Check ((Get-MpValue client "tostring((getDialogEntryText($row):find('your pick')) ~= nil)") -eq 'true') 'the guest sees its own pick'
    Check ((Get-MpValue host 'PSTF_DlgNode()') -eq $node) 'the vote picks nothing'
    Save-MpShot host 'v1_host'; Save-MpShot client 'v1_client'
    Send-Mp host "for k, v in ipairs(dialogTable) do if v.marker and not v.pstfRoll then worldScreen:OnDialogReplyClick(v.marker) return end end"
    Start-Sleep 2
    Check ((Get-MpValue host $sees) -eq 'nil') 'gone at the next replies on the host'
    Check ((Get-MpValue client 'tostring(mpVotedText)') -eq 'nil') 'and on the guest'
  }
  Step S1 {
    State 'before'
    As host 0 'SetGlobal("LADY","GLOBAL",50)'
    Leave 'to0300'
    Start-Sleep 25
    State 'after'
    Save-MpShot host 's1_host'; Save-MpShot client 's1_client'
    Check ((Same $area 'same area') -eq 'AR1900') "the Lady's Maze"
    Check ((Same $party 'same party') -like '1 *') 'the Nameless One alone'
  }
  Step S2 {
    As host 0 'SetGlobal("LADY","GLOBAL",50)'
    Leave 'to0300'
    Start-Sleep 25
    State 'in the maze'
    $set = @{}
    foreach ($m in [regex]::Matches((Read-MpLog host), 'story: Maze_Exit_(\w+) = (-?\d+) for everybody')) { $set[$m.Groups[1].Value] = $m.Groups[2].Value }
    $n, $x, $y = $set.Location, $set.Xpos, $set.Ypos
    [void](Same "PSTF_Trigger(PSTF_PartyId(0), 0x400F, $n, '', 'GLOBALMaze_Exit_Location') + PSTF_Trigger(PSTF_PartyId(0), 0x400F, $x, '', 'GLOBALMaze_Exit_Xpos')" 'the way out is known on both')
    $exit = Get-MpValue host "(function() for id, k, n in PSTF_Regions():gmatch('(%-?%d+):(%a+):%-?%d+:%-?%d+:([^:]*):') do if k == 'travel' then return n end end return nil end)()"
    Leave $exit
    Start-Sleep 25
    State 'out again'
    Save-MpShot host 's2_host'; Save-MpShot client 's2_client'
    $spot = "(function() local x, y = PSTF_SpritePos(PSTF_PartyId(0)); return math.floor(x) .. ',' .. math.floor(y) end)()"
    # A copy is put on the free cell nearest to the owner's spot (CMessageSpriteUpdate, JumpToPoint): beside it when somebody stands there.
    $h, $c = Both $spot; $px, $py = $h -split ','; $cx, $cy = $c -split ','
    Check ([math]::Max([math]::Abs($px - $cx), [math]::Abs($py - $cy)) -le 64) "the Nameless One stands at the same place, at most a body or two apart: $h | $c"
    Check ((Same $area 'same area') -eq ('AR{0:0000}' -f [int]$n)) "back in area $n"
    Check ([math]::Abs($px - $x) -lt 100 -and [math]::Abs($py - $y) -lt 100) "at the place they left ($x,$y)"
  }
  Step S7 {
    State 'before'
    As client 1 'LeaveParty()'
    Start-Sleep 3
    State 'left'
    Check ((Same $party 'same party') -like '4 *') 'four left'
    foreach ($w in 'host', 'client') {
      Write-Host "     ${w}: $(Get-MpValue $w "PSTF_Net(PSTF_FindActor('Dakkon')):match('id=.*')")"
      Send-Mp $w "local d = PSTF_FindActor('Dakkon'); if PSTF_Net(d):find('mine=1') then PSTF_EvalAs(d, 'JoinParty()', 1) end"
    }
    Start-Sleep 3
    State 'back'
    Check ((Same $party 'same party') -like '5 *') 'five again'
    $h, $c = Both $mine
    Check ($c -eq '5') "the guest plays their companion again: host $h, guest $c"
  }
  foreach ($by in 'host', 'client') {
    Step S9 {
      State 'before'
      As $by $(if ($by -eq 'host') { 0 } else { 1 }) 'TeleportParty("AR0500",[543.1953],14)'
      Start-Sleep 12
      State 'after'
      Check ((Same $area "same area ($by)") -eq 'AR0500') 'AR0500'
      [void](Same $party 'same party')
      $h, $c = Both $mine
      Check ($c -eq '2') "the guest still plays theirs: host $h, guest $c"
    }
  }
  Step S10 {
    As host 0 'StartCutSceneMode()'
    Start-Sleep 2
    State 'on'
    [void](Same 'tostring((PSTF_Cutscene()))' 'cutscene mode on')
    As host 0 'MoveViewPoint([1400.1200],0)'; Start-Sleep 3
    [void](Same "(function() local x, y = PSTF_ViewCenter(); return math.floor(x) .. ',' .. math.floor(y) end)()" 'the camera looks at')
    As host 0 'FadeToColor([20.0])'; Start-Sleep 2
    Save-MpShot host 's10_fade_host'; Save-MpShot client 's10_fade_client'
    As host 0 'FadeFromColor([20.0])'; Start-Sleep 2
    As host 0 'EndCutSceneMode()'
    Start-Sleep 2
    State 'off'
    [void](Same 'tostring((PSTF_Cutscene()))' 'cutscene mode off')
    Save-MpShot host 's10_after_host'; Save-MpShot client 's10_after_client'
  }
  Step S13 {
    As host 0 'ExploreMapChunk([3000.600],400)'
    Start-Sleep 2
    foreach ($w in 'host', 'client') { Send-Mp $w 'PSTF_CenterAt(3000, 600)' }
    Start-Sleep 2
    Save-MpShot host 's13_host'; Save-MpShot client 's13_client'
  }
  Step S14 {
    As host 0 'SetGlobal("Pstf_From_Host","GLOBAL",7)'
    As client 1 'SetGlobal("Pstf_From_Guest","GLOBAL",9)'
    As host 0 'IncrementGlobal("Pstf_From_Guest","GLOBAL",1)'
    Start-Sleep 2
    [void](Same "PSTF_Trigger(PSTF_PartyId(0), 0x400F, 7, '', 'GLOBALPstf_From_Host')" "the host's variable")
    foreach ($v in 1, 9, 10) { Write-Host "     from the guest = ${v}: $((Both "PSTF_Trigger(PSTF_PartyId(0), 0x400F, $v, '', 'GLOBALPstf_From_Guest')") -join ' | ')" }
  }
  Step S15 {
    # A click on somebody to talk to: the guest's with their companion, then the host's own. Both must see the talk and its replies.
    $who = Get-MpValue host "(function() local party, best, at = {}, nil, 1e9; for i = 0, 5 do party[PSTF_PartyId(i)] = true end; local x0, y0 = PSTF_SpritePos(PSTF_PartyId(0)); local _, l = PSTF_Actors(700); for id, x, y in l:gmatch('(%-?%d+),(%-?%d+),(%-?%d+)') do local d = (x - x0) ^ 2 + (y - y0) ^ 2; if not party[tonumber(id)] and d < at then best, at = id, d end end; return best end)()"
    foreach ($w in 'client', 'host') {
      Send-Mp $w "for i = 0, 5 do if PSTF_Net and PSTF_PartyId(i) and tostring(PSTF_Net(PSTF_PartyId(i))):find('mine=1') then PSTF_CenterOn(PSTF_PartyId(i)) Infinity_OnPortraitLClick(i) break end end"; Start-Sleep 1  # nobody selected: the engine takes no talk click
      Send-Mp $w "PSTF_ClickObject($who)"
      Start-Sleep 10
      foreach ($v in 'host', 'client') { Write-Host "     $w clicked ${who}: on $v node $(Get-MpValue $v 'PSTF_DlgNode()'), rows $(Get-MpValue $v '#dialogTable'), busy $(Get-MpValue $v $free)" }
      [void](Same "tostring(#dialogTable > 0 and Infinity_IsMenuOnStack('WORLD_DIALOG'))" "the talk is open after the click on $w")
      foreach ($v in 'host', 'client') { Write-Host "     replies on ${v}: $(Get-MpValue $v "(function() local t = {}; for i, r in ipairs(dialogTable) do t[#t + 1] = tostring(r.text or r.strref or '?'):sub(1, 40) end; return table.concat(t, ' # ') end)()")" }
      Save-MpShot host "s15_${w}_host"; Save-MpShot client "s15_${w}_client"
      Send-Mp host 'for i = 1, 40 do worldScreen:StepDialog() end'
      Start-Sleep 5
    }
  }
  Step S4 {
    Send-Mp host 'for i = 1, 40 do worldScreen:StepDialog() end'  # the save opens in a talk
    Start-Sleep 5
    As host 0 'TeleportParty("AR0202",[1900.2100],0)'
    Start-Sleep 15
    State 'before'
    # The arch's own talk (region 0202FORT) enables the portal: never queue the exit before it, or the party is split in mid-talk.
    As host 0 'JumpToPoint([1843.2101])'; Start-Sleep 4
    $talk = "tostring(Infinity_IsMenuOnStack('WORLD_DIALOG'))"
    for ($i = 0; $i -lt 250 -and (Get-MpValue host $talk) -match '1|true'; $i++) {
      Send-Mp host $answer
    }
    Write-Host "     the arch's talk: $i replies, still up on host $(Get-MpValue host $talk), guest $(Get-MpValue client $talk)"
    Save-MpShot host 's4_talk_host'; Save-MpShot client 's4_talk_client'
    State 'after the talk'
    Leave 'Fort_Port'
    Start-Sleep 25
    State 'after'
    Save-MpShot host 's4_host'; Save-MpShot client 's4_client'
    Check ((Same $area 'same area') -eq 'AR1200') 'the Fortress'; [void](Same $party 'same party')
    foreach ($v in 'Fortress_Party_Alive', 'Fortress_Dakkon') { Check (0 -lt [int](Same "(function() for n = 0, 8 do if PSTF_Trigger(PSTF_PartyId(0), 0x400F, n, '', 'GLOBAL$v') == 1 then return n end end return nil end)()" "$v on both")) "$v is set" }
  } -From '000700194'
  Step S5 {
    State 'before'
    As host 0 'SetGlobal("Sabotage","GLOBAL",5)'; Start-Sleep 1
    As host 0 'Unlock("ar0502d3")'; Start-Sleep 1
    As host 0 'OpenDoor("ar0502d3")'; Start-Sleep 3  # the exit is behind it
    Leave 'to0512'
    Start-Sleep 20
    State 'after'
    Check ((Same $area 'same area') -eq 'AR0513') 'the foundry after the sabotage'
  } -From '000700155'
  Step S16 {
    # Only their own companion is selected: the same click as any player's.
    Leave 'to0402' 'client'
    Start-Sleep 20
    State 'after'
    Check ((Same $area 'same area') -eq 'AR0402') "the guest's click took everybody along"
    [void](Same $party 'same party')
    $h, $c = Both $mine
    Check ($c -eq '2') "the guest still plays theirs: host $h, guest $c"
  }
  Step S3 {
    State 'before'
    As host 0 'Unlock("ar1700d1")'; Start-Sleep 1
    As host 0 'OpenDoor("ar1700d1")'; Start-Sleep 3
    Leave 'to1800'
    Start-Sleep 20
    State 'after'
    Save-MpShot host 's3_host'; Save-MpShot client 's3_client'
    Check ((Same $area 'same area') -eq 'AR1800') 'the tomb'
    Check ((Same $party 'same party') -like '1 *') 'the Nameless One alone'
    [void](Same $free 'both can play on')
  } -From '000700073'
  Step S6 {
    State 'before'
    $who = "(function() local t = {}; for i = 0, 8 do local p = PSTF_PartyId(i); if p and p ~= -1 then t[#t + 1] = PSTF_Net(p):match('id=(%d+:%d+)') end end; table.sort(t); return table.concat(t, ' ') end)()"
    $before = Get-MpValue host $who
    As host 0 'Unlock("ar0502d1")'; Start-Sleep 1
    As host 0 'OpenDoor("ar0502d1")'; Start-Sleep 3
    Leave 'to3017'
    Start-Sleep 20
    State 'in the dream'
    Check ((Same $area 'same area') -eq 'AR3017') 'the dream'
    Check ((Same $party 'same party') -like '1 *') 'the Nameless One alone'
    # The dream as it is: a talk, a cutscene, four times over, then its own TeleportParty.
    $t0 = Get-Date; $cuts = 0; $was = ''
    while (((Get-Date) - $t0).TotalSeconds -lt 240 -and (Get-MpValue host $area) -eq 'AR3017') {
      $now = (Both 'tostring((PSTF_Cutscene()))') -join ' | '
      if ($now -ne $was) { Write-Host "     $([int]((Get-Date) - $t0).TotalSeconds) s: cutscene $now"; if ($now -like '1*') { $cuts++ }; $was = $now }
      if ((Get-MpValue host "tostring(Infinity_IsMenuOnStack('WORLD_DIALOG'))") -match '1|true') { Send-Mp host $answer }
    }
    Check ($cuts -gt 0) "the dream's cutscenes ran ($cuts)"
    $in = foreach ($w in 'host', 'client') { [regex]::Matches((Read-MpLog $w), 'input mode \w+ -> 1016E').Count }
    Check ($in[0] -gt 0 -and $in[0] -eq $in[1]) "the guest's controls are off in every one: $($in -join ' | ')"
    Start-Sleep 25
    State 'back'
    Check ((Same $area 'same area') -eq 'AR0502') 'awake in the foundry'
    [void](Same $party 'same party'); [void](Same $free 'both can play on')
    $after = Get-MpValue host $who  # their places may change
    Check ($before -eq $after) "everybody in the same hands: $before | $after"
  } -From '000700155'
  Step S9D {
    State 'before'
    As host 0 'Kill(Myself)'
    Start-Sleep 25
    State 'after'
    Start-Sleep 20
    State 'later'
    Save-MpShot host 's9d_host'; Save-MpShot client 's9d_client'
    [void](Same $area 'same area'); [void](Same $party 'same party'); [void](Same $free 'both can play on')
    $h, $c = Both $mine
    Check ($c -eq '2') "the guest still plays theirs: host $h, guest $c"
  }
  Step S11 {
    As host 0 'StartMovie("CReturn")'
    Start-Sleep 25
    State 'after the movie'
    Save-MpShot host 's11_host'; Save-MpShot client 's11_client'
    foreach ($w in 'host', 'client') { Check ((Get-MpValue $w $free) -eq 'cutscene 0 world true') "$w is back in the world" }
  }
  Step S12 {
    As host 0 'SetGlobal("Game_Over","GLOBAL",3)'
    Start-Sleep 12
    foreach ($w in 'host', 'client') { Save-MpShot $w "s12_$w" }
    [void](Same 'worldDeathText()' 'the text of the box')
    Check ((Get-MpValue host "tostring(worldDeathStr ~= 0xffffffff and worldDeathText() == Infinity_FetchString(worldDeathStr))") -eq 'true') "the game's own reason"
    foreach ($w in 'host', 'client') { Write-Host "     ${w}: $(((Read-MpLog $w) -split "`r?`n" | Where-Object { $_ -match 'dev: screen' } | Select-Object -Last 2) -join ' / ')" }
  }
} finally { Stop-Mp; Exit-Game $lock }
Write-Host "story: $(if ($fail) { "$fail failed" } else { 'ok' })"
exit [int]($fail -gt 0)
