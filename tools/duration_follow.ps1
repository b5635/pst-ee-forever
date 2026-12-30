# SPDX-License-Identifier: GPL-2.0-or-later
# Duration audit runner (docs/DURATION_AUDIT_RUNBOOK.md): follows one spell's effect on its owner and writes the
# runbook's section 2 lines to build\duration\<RES>.<owner>.<mode>.txt.
#   tools\duration_follow.ps1 -Res SPWI101 -Caster Nameless -Cast 'SpellNoDec(NearestEnemyOf(Myself),2101)' `
#     -Owner foe -Turns 10 -Level 20 -Mode tb
#   -Mode tb (default): turn-based fight, the owner followed turn by turn (tests\ingame\duration_follow.lua).
#   -Mode rt: real time, no fight (PSTF_TBC_NOFIGHT=1), an RT line a second and at every change
#             (tests\ingame\duration_follow_rt.lua).
#   -Mode vanilla: the same real-time run through tools\with_ini.ps1 -AllOff - every switch off, the engine's own
#             clock, the probes still work. NOT deploy -Remove: without the DLL there are no probes and no
#             autoload, so no lines could be written (audit finding F-05). deploy -Remove stays for visual A/B.
#   -Owner self | foe | hit | a party member's name.  -Saves pass: the foe saves normally (it fails them by default).
#   -FoePre 'ChangeStat(Myself,THAC0,0,SET)': rigged onto the foe (every swing hits).
#   -FoeAttacks Player1: the foe attacks that party member on its turns.  -CasterAttacks: the caster attacks on its
#   later turns.  -During: accepted for the runbook's commands; the owner is sampled at every other turn anyway.
#   -FoeHp N / -OwnerHp N: HP of the foe / of the owner before the cast.  -Kill NAME: a party member dies first.
#   -Level L: the caster's level (Nameless uses LEVEL2).  -Stats 1,2,...: derived stats on every line.
#   -RtSeconds N: real-time modes stop after N seconds with the effect still on (default 200).
#   -Objects: tb only, logs the caster's objects/projectiles and the owner's effects at the end of the cast turn to
#             <RES>.<owner>.<mode>.objects.txt (for the CProjectileArea/secondary investigation, F-19).
#   -AllObjects: with -Objects's dump, also all objects (PSTF_Objects(-2)); the cloud's source need not be the caster.
#   -EffectOp N: treat the owner as still affected while it has a live timed effect of opcode N (row 9's foe op 379):
#             the status icon can vanish while the refreshed, stacked effect is still active.
#   -Timeout S: launch timeout in seconds (default: tb 60 + Turns*45, rt/vanilla RtSeconds + 120).  A turn with many
#   combatants (Confusion, row 33) takes tens of seconds of real time; 15 s a turn cut it off at own-turn 5.
# The file's last line is DONE or ERROR <why>; FX lines need PSTF_FxLog (plan P1, not built) and are absent until
# it is: the visual columns of the runbook are NO DATA until then.
param([Parameter(Mandatory)][string]$Res, [string]$Caster = 'Grace', [Parameter(Mandatory)][string]$Cast,
      [string]$Owner = 'self', [int]$Turns = 8,
      [ValidateSet('tb', 'rt', 'vanilla')][string]$Mode = 'tb',
      [int]$Level = 0, [int[]]$Stats = @(), [string]$Saves = 'fail', [int]$Timeout = 0,
      [string]$FoeAttacks = '', [string]$Pre = '', [string]$FoePre = '', [int]$OwnerHp = 0,
      [switch]$CasterAttacks, [switch]$During, [switch]$Objects, [switch]$AllObjects, [int]$EffectOp = 0, [int]$FoeHp = 0, [string]$Kill = '',
      [int]$RtSeconds = 200, [string]$Save = '000000990',
      [string]$Game = 'C:\GOG Games\Planescape Torment - Enhanced Edition')
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
function luaEsc([string]$s) { return $s.Replace('\', '\\').Replace("'", "\'") }

$outDir = Join-Path $root 'build\duration'
New-Item -ItemType Directory -Force $outDir | Out-Null
$out = Join-Path $outDir "$Res.$Owner.$Mode.txt"

$cfg = "pstfDuration = {res = '$(luaEsc $Res)', caster = '$(luaEsc $Caster)', cast = '$(luaEsc $Cast)', " +
       "owner = '$(luaEsc $Owner)', turns = $Turns, stats = {$($Stats -join ',')}, saves = '$(luaEsc $Saves)'$(if ($Level -gt 0) { ", level = $Level" })" +
       "$(if ($Pre) { ", pre = '$(luaEsc $Pre)'" })$(if ($FoePre) { ", foePre = '$(luaEsc $FoePre)'" })" +
       "$(if ($FoeAttacks) { ", foeAttacks = '$(luaEsc $FoeAttacks)'" })" +
       "$(if ($CasterAttacks) { ", casterAttacks = true" })$(if ($During) { ", during = true" })$(if ($Objects -or $AllObjects) { ", objects = true" })$(if ($AllObjects) { ", allobjects = true" })$(if ($EffectOp -gt 0) { ", effectOp = $EffectOp" })" +
       "$(if ($FoeHp -gt 0) { ", foeHp = $FoeHp" })$(if ($OwnerHp -gt 0) { ", ownerHp = $OwnerHp" })" +
       "$(if ($Kill) { ", kill = '$(luaEsc $Kill)'" })$(if ($Mode -ne 'tb') { ", rtSeconds = $RtSeconds" })}`n"

if ($Mode -eq 'tb') {
  $tmp = Join-Path $root "build\tmp_duration_follow_$PID.lua"
  ($cfg + (Get-Content (Join-Path $root 'tests\ingame\duration_follow.lua') -Raw)) | Set-Content -Path $tmp -Encoding utf8
} else {
  $tmp = Join-Path $root "build\tmp_duration_follow_rt_$PID.lua"
  ($cfg + (Get-Content (Join-Path $root 'tests\ingame\duration_follow_rt.lua') -Raw)) | Set-Content -Path $tmp -Encoding utf8
}
$env2 = @{PSTF_TEST_TICK = '1'}
if ($Mode -ne 'tb') { $env2['PSTF_TBC_NOFIGHT'] = '1' }
if ($Timeout -le 0) { $Timeout = if ($Mode -eq 'tb') { 60 + $Turns * 45 } else { $RtSeconds + 120 } }
$launch = Join-Path $PSScriptRoot 'launch.ps1'
. (Join-Path $PSScriptRoot 'game_lock.ps1')
$gameLock = Enter-Game   # hold across launch AND log read: another workspace must not overwrite the log in between
try {
  $started = Get-Date
  $run = { & $launch -Save $Save -Lua $tmp -Env $env2 -Until 'duration: DONE|TEST FAIL' -Close -Timeout $Timeout -Game $Game *> $null }
  if ($Mode -eq 'vanilla') {
    & (Join-Path $PSScriptRoot 'with_ini.ps1') -AllOff -Run $run -Game $Game
  } else {
    & $run
  }
  $rc = $LASTEXITCODE

  # The runbook's file: the driver's 'duration: ...' notes, in order; TEST FAIL becomes ERROR <why>.
  # A run that never started leaves the previous mode's log in place. Read it only when the game wrote a fresh log,
  # otherwise the stale STEP/RT lines would look like a successful run (the -Mode vanilla call after -Mode rt did).
  $log = Join-Path $Game 'pst_forever\logs\pst_forever.log'
  $lines = @()
  $dbg = @()
  $fresh = (Test-Path $log) -and ((Get-Item $log).LastWriteTimeUtc -ge $started.ToUniversalTime())
  if ($fresh) {
    foreach ($l in Get-Content $log) {
      if ($l -match 'lua note: TEST FAIL: duration: (.*)$') { $lines += 'ERROR ' + $Matches[1] }
      elseif ($l -match 'lua note: duration: (.*)$') { $lines += $Matches[1] }
      elseif ($l -match 'faulted') { $lines += 'ERROR ' + ($l.Substring([Math]::Min(13, $l.Length))) }
      if (($Objects -or $AllObjects) -and ($l -match 'lua: (object |PSTF_ProjectilesOf|PSTF_Effects|PSTF_Status|PSTF_Objects)' -or
          $l -match 'combat: feedback' -or $l -match 'lua note: duration (setup|debug)')) { $dbg += $l }
    }
  } else {
    $lines += "ERROR the run wrote no fresh log (launch exit $rc)"
  }
  if ($lines.Count -eq 0) { $lines += "ERROR the run produced no duration lines (launch exit $rc)" }
  if ($lines[-1] -notmatch '^(DONE|ERROR )') { $lines += "ERROR the run ended without DONE (launch exit $rc)" }
  Set-Content -Path $out -Value $lines -Encoding utf8
  if ($Objects -or $AllObjects) { Set-Content -Path (Join-Path $outDir "$Res.$Owner.$Mode.objects.txt") -Value $dbg -Encoding utf8 }
  $lines | ForEach-Object { $_ }
  Write-Host "duration_follow: wrote $out"
  $ok = $lines[-1] -eq 'DONE'
} finally { Exit-Game $gameLock }
if ($ok) { exit 0 }
exit 1
