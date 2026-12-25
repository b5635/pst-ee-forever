# SPDX-License-Identifier: GPL-2.0-or-later
# A glowing weapon on the other player's screen (src/engine/weapon_glow.h): the host's Annah carries daggers with a pulsing pale
# blue glow. Two joins of the same save: with the guest's half off she is pale blue all over (the engine's bug and the
# toggle check), with it on only the daggers are lit. Counts the pale blue pixels round her on the guest's screen.
# Needs New-MpSecond (mp_lib.ps1) and a deploy. Pictures and logs in build\mp.
#   tools\mp\test_weapon_glow.ps1 [-Runs 2]
param([string]$Save = '000700088', [int]$Runs = 1)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'mp_lib.ps1')
. (Join-Path $MpRoot 'tools\game_lock.ps1')
$lock = Enter-Game
$fail = 0
$annah = "(function() for i = 0, 8 do local p = PSTF_PartyId(i); if p and p ~= -1 and PSTF_StatusFxEffects(p):find('9:2:MOOPUNCH', 1, true) then return p end end return -1 end)()"
function Get-PaleBlue([string]$png) {
  $b = New-Object Drawing.Bitmap $png
  try {
    $n = 0; $cx = [int]($b.Width / 2); $cy = [int]($b.Height / 2)
    for ($y = $cy - 100; $y -lt $cy + 60; $y++) { for ($x = $cx - 60; $x -lt $cx + 60; $x++) {
      $c = $b.GetPixel($x, $y)
      if ($c.B -gt 120 -and $c.G -gt 110 -and $c.B - $c.R -gt 35 -and $c.G - $c.R -gt 25) { $n++ }
    } }
    $n
  } finally { $b.Dispose() }
}
try {
  foreach ($run in 1..$Runs) {
    foreach ($on in 0, 1) {
      Start-Mp -Save $Save -Ini @{ 'hires.sprites' = '0'; 'hires.effects' = '0'; 'smooth.edge_scroll' = '0'; 'voice.narration' = '0' } -Lua @{ 'Game Options/Mouse Scroll Speed' = '0' }
      Send-Mp client "PSTF_WeaponGlow($on)"
      Join-Mp $Save
      Start-MpWorld
      Start-Sleep -Seconds 3
      $id = Get-MpValue host $annah
      if ($id -eq '-1') { throw 'nobody in this save carries MOOPUNCH' }
      foreach ($w in 'host', 'client') { Send-Mp $w "PSTF_CenterOn($annah)" }
      Start-Sleep -Milliseconds 1200
      $px = @{}
      foreach ($w in 'host', 'client') { Save-MpShot $w "weapon_glow_${on}_$w"; $px[$w] = Get-PaleBlue (Join-Path $MpOut "weapon_glow_${on}_$w.png") }
      $state = Get-MpValue client 'PSTF_WeaponGlow()'
      $lit = [int]($state -replace '.*lit=', '')
      # reached: off = the body is painted (the bug is there to fix); on = a marked entry came and was used
      $ok = if ($on) { $lit -gt 0 -and $px.client -lt 60 } else { $lit -eq 0 -and $px.client -gt 150 }
      Write-Host "$(if ($ok) { 'ok  ' } else { 'FAIL' }) run $run fix=${on}: pale blue pixels host $($px.host), guest $($px.client); guest $state"
      if (-not $ok) { $fail++ }
      Stop-Mp
    }
  }
} catch { Write-Host "FAIL $_"; $fail++ } finally { Stop-Mp; Exit-Game $lock }
Write-Host $(if ($fail) { "weapon_glow: TEST FAIL ($fail)" } else { 'weapon_glow: ok' })
exit [int]($fail -gt 0)
