# SPDX-License-Identifier: GPL-2.0-or-later
# The guest's caster in a turn-based fight, seen by both players: on its turns it casts Chromatic Orb and Adder's Kiss, and for the
# rest of the fight both windows must agree on who wears which picture (a casting aura once stayed on it for good in the host's
# window). -Off = the same with our spell sync off, to see the bug. Needs New-MpSecond and a deploy. Pictures and logs in build\mp.
#   tools\mp\test_spell_turns.ps1 [-Off] [-Turns 2] [-Script]
# -Garbage N: the leftover memory the film ran into (casting time of a caster another PC runs), put there before each cast; 0 = as it is.
# The caster is a mage the guest makes, cast by real clicks on the hotbar; -Script = Dak'kon by script actions (save 000000990).
param([string]$Save = '000700088', [switch]$Off, [switch]$Script, [int]$Garbage = 30000, [int]$Turns = 2, [int]$Watch = 12)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'mp_lib.ps1')
. (Join-Path $MpRoot 'tools\game_lock.ps1')
$lock = Enter-Game
$fail = 0; $tag = if ($Off) { 'off' } else { 'on' }
function Worn([string]$who) { Get-MpValue $who "(function() local t = {} for i = 0, 8 do local id = PSTF_PartyId(i) if id and id ~= -1 then t[#t + 1] = PSTF_Attached(id, 1) end end return table.concat(t, ' ') .. ' +' .. (PSTF_Objects(-1, 1)) end)()" }
try {
  $env:PSTF_TEST_TICK = '1'
  Start-Mp -Save $Save -Width 1280 -Height 960 -Ini @{ 'tbc.turn_based' = '1'; 'hires.sprites' = '0'; 'hires.effects' = '0'; 'hires.areas' = '0'; 'smooth.edge_scroll' = '0'; 'voice.narration' = '0' } -Lua @{ 'Game Options/Mouse Scroll Speed' = '0' }
  Join-Mp $Save
  Start-MpWorld
  foreach ($w in 'host', 'client') { Send-Mp $w "PSTF_FarSpells($([int](-not $Off)))" }
  # the most pictures each party member wore at once, and how long (world ticks with one)
  foreach ($w in 'host', 'client') { Send-Mp $w "M = {} function pstfTestTick() for i = 0, 8 do local id = PSTF_PartyId(i) if id and id ~= -1 then local n = PSTF_Attached(id, 1) local m = M[i] or {0, 0} M[i] = {math.max(m[1], n), m[2] + (n > 0 and 1 or 0)} end end end function pstfMost() local t = {} for i = 0, 8 do if M[i] then t[#t + 1] = M[i][1] .. 'x' .. M[i][2] end end return table.concat(t, ' ') end" }
  $slot = 1
  if (-not $Script) {
    $n0 = [int](Get-MpValue host "(function() local n = 0 for i = 0, 8 do local p = PSTF_PartyId(i) if p and p ~= -1 then n = n + 1 end end return n end)()")
    Send-Mp client "pstfCgMake('assassin', 3, 10, 'Kaelith Moor', 9, 9, 3, 0, 0, 0)"
    Wait-MpTrue host "PSTF_CgState() == 'joined'" 20
    $slot = $n0; Start-Sleep 1
    Send-Mp host "mpAutoAssignTo($($slot + 1), 2)"
    Wait-MpTrue client "PSTF_Net(PSTF_PartyId($slot)):match('mine=(%d)') == '1'" 15
  }
  Send-Mp host 'for i = 1, 2 do PSTF_MakeEnemyNearest() end'
  Wait-MpTrue host "PSTF_TbcNet(1):find('running=1') ~= nil" 15
  Send-Mp host 'for i = 1, 40 do local id = PSTF_FightId(i); if not id or id == -1 then break end; if PSTF_Side(id) == 2 then PSTF_SetHp(id, 900, 900) end end'
  Send-Mp host "PSTF_SetInitiative(PSTF_PartyId($slot), 0)"
  Write-Host "  before: host $(Worn host), guest $(Worn client)"
  $spells = @(2101, 2201); $done = 0; $end = (Get-Date).AddSeconds(60)
  while ($done -lt $Turns -and (Get-Date) -lt $end) {
    foreach ($w in 'host', 'client') {
      if ((Get-MpValue $w '(select(3, PSTF_TbcCurrent()))') -ne 'true') { continue }
      $id = Get-MpValue $w '(PSTF_TbcCurrent())'
      if ((Get-MpValue $w "PSTF_Net($id):match('mine=(%d)')") -ne '1') { continue }
      if ($w -eq 'client' -and $id -eq (Get-MpValue client "(PSTF_PartyId($slot))")) {
        foreach ($x in 'host', 'client') { Send-Mp $x 'PSTF_FarTrace(1)' }
        Write-Host "  casting time in the host's memory: $(Get-MpValue host "(PSTF_CastTime(PSTF_PartyId($slot)))")"
        if ($Garbage) { Send-Mp host "PSTF_CastTime(PSTF_PartyId($slot), $Garbage)" }
        if ($Script) { Send-Mp client "PSTF_EvalAs($id, 'SpellNoDec(NearestEnemyOf(Myself),$($spells[$done % 2]))')" }
        else {   # its own hotbar, as a player does: the button, then the foe
          foreach ($x in 'host', 'client') { Send-Mp $x "PSTF_CenterOn(PSTF_PartyId($slot))" }
          Start-Sleep -Milliseconds 700
          Send-Mp client "PSTF_Input('move $(if ($done % 2) { 570 } else { 528 }) 703; wait 250; click 1')"; Start-Sleep -Milliseconds 800
          Send-Mp client "(function() local x, y = PSTF_SpritePos($id); local bx, by, bd; for i = 1, 40 do local f = PSTF_FightId(i); if not f or f == -1 then break end; if PSTF_Side(f) == 2 then local a, b = PSTF_SpritePos(f); local d = (a - x)^2 + (b - y)^2; if not bd or d < bd then bx, by, bd = a, b, d end end end PSTF_Input('world ' .. bx .. ' ' .. by .. '; wait 400; click 1') end)()"
        }
        Start-Sleep -Milliseconds 1500; foreach ($x in 'host', 'client') { Save-MpShot $x "turns_${tag}_$($done + 1)_early_$x" }
        Start-Sleep -Milliseconds 1200; $done++; foreach ($x in 'host', 'client') { Send-Mp $x 'PSTF_FarTrace(0)' }
        foreach ($x in 'host', 'client') { Send-Mp $x "PSTF_CenterOn(PSTF_PartyId($slot))" }
        Start-Sleep -Milliseconds 400
        foreach ($x in 'host', 'client') { Save-MpShot $x "turns_${tag}_${done}_$x" }
        Write-Host "  after cast ${done}: host $(Worn host), guest $(Worn client); most x ticks: host $(Get-MpValue host 'pstfMost()'), guest $(Get-MpValue client 'pstfMost()')"
      }
      for ($i = 0; $i -lt 25 -and (Get-MpValue $w 'PSTF_PlayerEndTurn()') -ne 'true'; $i++) { Start-Sleep -Milliseconds 300 }
    }
    Start-Sleep -Milliseconds 150
  }
  if ($done -lt $Turns) { throw "only $done casts in 60 s" }
  $same = 0
  for ($i = 0; $i -lt $Watch -and $same -lt 4; $i++) {
    Start-Sleep 1; $h = Worn host; $c = Worn client
    if ($h -eq $c) { $same++ } else { $same = 0 }
  }
  foreach ($x in 'host', 'client') { Send-Mp $x "PSTF_CenterOn(PSTF_PartyId($slot))" }
  Start-Sleep -Milliseconds 400
  foreach ($x in 'host', 'client') { Save-MpShot $x "turns_${tag}_end_$x" }
  Write-Host "  at the end: host $h, guest $c; $(Get-MpValue host '(PSTF_FarSpells())')"
  if ($h -ne $c) { $fail++; Write-Host '  FAIL the windows differ' }
} catch { Write-Host "FAIL $_"; $fail++ } finally {
  Remove-Item Env:PSTF_TEST_TICK -ErrorAction SilentlyContinue
  foreach ($w in 'host', 'client') { $l = Get-MpLog $w; if (Test-Path -LiteralPath $l) { Copy-Item -LiteralPath $l (Join-Path $MpOut "turns_${tag}_$w.log") -Force } }
  Stop-Mp; Exit-Game $lock
}
Write-Host $(if ($fail) { "spell_turns ($tag): TEST FAIL ($fail)" } else { "spell_turns (${tag}): ok" })
exit [int]($fail -gt 0)
