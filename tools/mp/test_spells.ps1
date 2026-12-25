# SPDX-License-Identifier: GPL-2.0-or-later
# Spells on the other player's screen (src/engine/far_spells.h, src/modules/net/spell_sync.h), two windows, real time: the
# host's and the guest's mages cast; on every world tick each window counts every party member's spell objects
# and the pictures it wears. With the sync on, the other window shows each of them and nothing is left at the end; then the same with it
# off (PSTF_FarSpells(0)) = the bug and the toggle check. Hit points are the same in both windows: a copy hurts nobody.
# Needs New-MpSecond (mp_lib.ps1) and a deploy. Logs in build\mp, pictures build\mp\spells_*.png.
#   tools\mp\test_spells.ps1 [-Only "2101,2201"] [-Phases on|off|both] [-Shots]
param([string]$Save = '000000990', [string]$Only = '', [ValidateSet('on', 'off', 'both')][string]$Phases = 'both', [int]$Seconds = 7, [switch]$Shots, [switch]$Keep)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'mp_lib.ps1')
. (Join-Path $MpRoot 'tools\game_lock.ps1')
$spells = @(2101, 2201, 2107, 2102, 2119, 2305, 2701)   # orb, acid, missiles, armour, shield, tears, storm
if ($Only) { $spells = @($Only -split ',' | ForEach-Object { [int]$_ }) }
$watch = @'
W = nil
function pstfWatch() W = {} for i = 0, 5 do local id = PSTF_PartyId(i) W[i] = {id = id, o = 0, a = 0, base = PSTF_Attached(id, 1)} end end
function pstfTestTick() if W then for i = 0, 5 do local w = W[i]
  w.no, w.na = PSTF_Objects(w.id, 1), PSTF_Attached(w.id, 1) - w.base w.o = math.max(w.o, w.no) w.a = math.max(w.a, w.na) end end end
function pstfSeen() local t = {} for i = 0, 5 do local w = W[i] t[#t + 1] = w.o .. ',' .. w.a .. ',' .. (w.no or 0) .. ',' .. (w.na or 0) .. ',' .. select(3, PSTF_Stats(w.id)) end return table.concat(t, ' ') end
'@
function Differ($h, $c) { @(0..5 | Where-Object { ($h[$_][2] -gt 0) -ne ($c[$_][2] -gt 0) -or $h[$_][3] -ne $c[$_][3] }).Count -gt 0 }
$lock = Enter-Game
$fail = 0
# per party place: most spell objects, most pictures worn, objects and pictures left now, hit points
function Seen([string]$who) { , @((Get-MpValue $who 'pstfSeen()') -split ' ' | ForEach-Object { , @($_ -split ',' | ForEach-Object { [int]$_ }) }) }
try {
  $env:PSTF_TEST_TICK = '1'; $env:PSTF_TBC_NOFIGHT = '1'
  try {
    Start-Mp -Save $Save -Ini @{ 'tbc.turn_based' = '0'; 'hires.sprites' = '0'; 'hires.effects' = '0'; 'hires.areas' = '0'; 'smooth.edge_scroll' = '0'; 'voice.narration' = '0' } -Lua @{ 'Game Options/Mouse Scroll Speed' = '0' }
  } finally { Remove-Item Env:PSTF_TEST_TICK, Env:PSTF_TBC_NOFIGHT }
  Join-Mp $Save
  Start-MpWorld
  foreach ($w in 'host', 'client') { Send-Mp $w $watch }
  # The guest plays place 1 (Dak'kon) and casts at Morte (3), the host's Ignus (4) casts at Dak'kon, both at once.
  if ((Get-MpValue client "PSTF_Net(PSTF_PartyId(1)):match('mine=(%d)')") -ne '1') { throw "the guest does not run place 1" }
  foreach ($l in 'LEVEL', 'LEVEL2', 'LEVEL3') { Send-Mp client "PSTF_EvalAs(PSTF_PartyId(1), 'ChangeStat(Myself,$l,20,SET)', 1)" }  # the ninth level's spells too
  Start-Sleep -Milliseconds 700
  foreach ($on in $(if ($Phases -eq 'both') { 1, 0 } elseif ($Phases -eq 'on') { 1 } else { 0 })) {
    foreach ($w in 'host', 'client') { Send-Mp $w "PSTF_FarSpells($on)" }
    foreach ($s in $spells) {
      Send-Mp host 'for _, i in ipairs({0, 2, 3, 4, 5}) do PSTF_SetHp(PSTF_PartyId(i), 900, 900) end'
      Send-Mp client 'PSTF_SetHp(PSTF_PartyId(1), 900, 900)'
      Start-Sleep -Milliseconds 300
      foreach ($w in 'host', 'client') { Send-Mp $w 'pstfWatch() PSTF_CenterOn(PSTF_PartyId(1))' }
      Send-Mp client "PSTF_EvalAs(PSTF_PartyId(1), 'SpellNoDec(Player4,$s)', 1)"
      Send-Mp host "PSTF_EvalAs(PSTF_PartyId(4), 'SpellNoDec(Player2,$s)', 1)"
      $end = (Get-Date).AddSeconds($Seconds); $n = 0; $quiet = 0
      while ((Get-Date) -lt $end -and $quiet -lt 3) {
        Start-Sleep -Milliseconds 500
        if ($Shots) { foreach ($w in 'host', 'client') { Save-MpShot $w "spells_${on}_${s}_${n}_$w" } }
        $n++
        $h = Seen host; $c = Seen client
        $busy = @($h + $c | Where-Object { $_[2] }).Count
        if ($h[4][0] + $h[4][1] -and $c[1][0] + $c[1][1] -and -not $busy -and -not (Differ $h $c)) { $quiet++ } else { $quiet = 0 }
      }
      # a copy may end a moment after its original: only what is still different after three seconds lingers
      for ($i = 0; $i -lt 6 -and (Differ $h $c); $i++) { Start-Sleep -Milliseconds 500; $h = Seen host; $c = Seen client }
      foreach ($k in 1, 4) {   # each caster in its own window and in the other one, with everybody the spell put something on
        $own, $far, $name, $hit = if ($k -eq 1) { $c, $h, 'guest', 3 } else { $h, $c, 'host', 1 }
        $cast = $own[$k][0] + $own[$k][1]
        $miss = ($own[$k][0] -and -not $far[$k][0]) -or ($own[$k][1] -and -not $far[$k][1]) -or ($h[$hit][1] -and -not $c[$hit][1]) -or ($c[$hit][1] -and -not $h[$hit][1])
        $left = ($far[$k][2] -gt 0) -ne ($own[$k][2] -gt 0) -or $far[$k][3] -gt $own[$k][3] -or $h[$hit][3] -ne $c[$hit][3]
        $word = if (-not $cast) { 'NOT CAST' } elseif ($miss -or $left) { "$(if ($miss) { 'MISSING ' })$(if ($left) { 'LINGERS' })" } else { 'same' }
        if ($h[$hit][4] -ne $c[$hit][4]) { $word += ' HP DIFFER' }
        if (-not $cast -or ($on -and $word -ne 'same')) { $fail++ }
        if (-not $on -and $cast -and $word -ne 'same') { $bug++ }
        Write-Host "  sync=$on $name casts ${s}: caster $($own[$k] -join ',') | $($far[$k] -join ','); target $($h[$hit] -join ',') | $($c[$hit] -join ','): $word"
      }
    }
    foreach ($w in 'host', 'client') { Write-Host "  ${w}: $(Get-MpValue $w '(PSTF_FarSpells())')" }
  }
  if ($Phases -eq 'both' -and -not $bug) { Write-Host 'FAIL the bug did not show with the sync off'; $fail++ }
} catch { Write-Host "FAIL $_"; $fail++ } finally {
  foreach ($w in 'host', 'client') { $l = Get-MpLog $w; if (Test-Path -LiteralPath $l) { Copy-Item -LiteralPath $l (Join-Path $MpOut "spells_$w.log") -Force } }
  if (-not $Keep) { Stop-Mp }
  Exit-Game $lock
}
Write-Host $(if ($fail) { "spells: TEST FAIL ($fail)" } else { 'spells: ok' })
exit [int]($fail -gt 0)
