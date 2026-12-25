# SPDX-License-Identifier: GPL-2.0-or-later
# Multiplayer: the host's weather is everybody's, in two windows on this PC (~40 s). Rain asked for on the host shows on the guest and
# stops with it; a guest that asks for rain of its own gets none, and neither does the host.
#   tools\mp\test_weather.ps1 [-Save 000000126]
param([string]$Save = '000000126')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\mp_lib.ps1"
. "$PSScriptRoot\..\game_lock.ps1"
$lock = Enter-Game
$fail = 0
function Check([string]$what, [bool]$ok, [string]$more) { Write-Host "  $(if ($ok) { 'ok  ' } else { 'FAIL' }) ${what}: $more"; if (-not $ok) { $script:fail++ } }
# rain, wet, shown rain, shown wet, role, sent, got, area, drops
function Weather([string]$who) { (Get-MpValue $who "string.format('%.2f %.2f %.2f %.2f %d %d %d %.2f %d', PSTF_Weather())") -split ' ' | ForEach-Object { [double]::Parse($_, [Globalization.CultureInfo]::InvariantCulture) } }
try {
  $env:PSTF_TEST_TICK = '1'; $env:PSTF_TBC_NOFIGHT = '1'
  try { Start-Mp -Save $Save -Ini @{ 'atmosphere.rain' = '1'; 'tbc.turn_based' = '0'; 'hires.sprites' = '0'; 'hires.effects' = '0'; 'hires.areas' = '0'; 'voice.narration' = '0' } }
  finally { Remove-Item Env:PSTF_TEST_TICK, Env:PSTF_TBC_NOFIGHT }
  Join-Mp $Save
  Start-MpWorld
  Send-Mp client 'PSTF_Weather(100, 100, 1)'   # the guest's own wish, from here on
  Start-Sleep -Seconds 3
  $h = Weather host; $g = Weather client
  Check 'roles' ($h[4] -eq 1 -and $g[4] -eq 2) "host $($h[4]) guest $($g[4])"
  Check 'a guest makes no weather' ($h[0] -eq 0 -and $g[0] -eq 0 -and $g[2] -eq 0 -and $g[5] -eq 0) "host rain $($h[0]), guest rain $($g[0]) shown $($g[2]), sent $($g[5])"
  Send-Mp host 'PSTF_Weather(80, 100, 1)'
  Start-Sleep -Seconds 3
  $h = Weather host; $g = Weather client
  Check 'the guest has the host''s rain' ([Math]::Abs($g[0] - 0.8) -lt 0.02 -and [Math]::Abs($g[1] - $h[1]) -lt 0.02 -and $g[2] -gt 0) "host $($h[0..3]), guest $($g[0..3])"
  Check 'it is drawn there' ($g[8] -gt 0) "$($g[8]) drops, $($g[6]) messages"
  Send-Mp host 'PSTF_Weather(0, 0, 1)'
  Start-Sleep -Seconds 3
  $g = Weather client
  Check 'and it stops with the host''s' ($g[0] -eq 0 -and $g[1] -eq 0) "guest $($g[0..3])"
} catch { Write-Host "FAIL $_"; $fail++ } finally { Stop-Mp; Exit-Game $lock }
Write-Host $(if ($fail) { "weather: TEST FAIL ($fail)" } else { 'weather: ok' })
exit [int]($fail -gt 0)
