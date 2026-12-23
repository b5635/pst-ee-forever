# SPDX-License-Identifier: GPL-2.0-or-later
# M1 (docs/MULTIPLAYER_PLAN.md): the start screen with [mp] enabled: engine fixes in, every UI.MENU edit made, the three
# buttons on screen and working. One window. Deploy first.   tools\mp\test_m1.ps1 [-Width 1920 -Height 1080]
param([int]$Width = 1024, [int]$Height = 768)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'mp_lib.ps1')
. (Join-Path $MpRoot 'tools\game_lock.ps1')
$lock = Enter-Game
$fail = 0
function Check([bool]$ok, [string]$what) { Write-Host "$(if ($ok) { 'ok  ' } else { 'FAIL' }) $what"; if (-not $ok) { $script:fail++ } }
try {
  Start-Mp -Only host -Width $Width -Height $Height
  $t = Read-MpLog host
  Check ($t -match 'mp: 4 of 4 engine fixes in') '4 of 4 engine fixes'
  Check ($t -match 'mp: multiplayer screens added') 'multiplayer screens added'
  Check ([regex]::Matches($t, 'mp: UI\.MENU: (?!skipped)').Count -eq 9) "UI.MENU edits made: $([regex]::Matches($t, 'mp: UI\.MENU: (?!skipped)').Count) of 9"
  Check ($t -notmatch 'mp: UI\.MENU: skipped') 'no UI.MENU edit skipped'
  Check ($t -match 'mpsave\\default (made|is there)') 'mpsave\default there'
  Check ((Get-MpValue host "tostring(pstfTurnBased)") -ne 'true') 'fights in real time'
  Wait-Mp host 'menu: pst_forever menus' | Out-Null
  Check ((Read-MpLog host) -match 'menu: pst_forever menus loaded') 'our menus loaded whole'
  Check ((Get-MpValue host "Infinity_IsMenuOnStack('START_MAIN') and mpStartMenuVisible()") -eq 'true') 'start screen up and visible'
  Save-MpShot host 'm1_start'
  # A real click on the button (its middle; at 1024x768 the menu's pixels are the window's). Other sizes: its own action.
  $real = $Width -eq 1024 -and $Height -eq 768
  if ($real) { Send-Mp host "PSTF_Input('move 512 690; wait 200; click 1')" } else { Send-Mp host 'startEngine:OnMultiPlayerButtonClick()' }
  Wait-MpTrue host "Infinity_IsMenuOnStack('CONNECTION')" 15
  Start-Sleep 1
  Save-MpShot host 'm1_connection'
  Check ($true) 'Multiplayer opens the connection screen'
  if ($real) {  # Back, then Host: PassCoop's pilot goes through the screens to the lobby
    Send-Mp host "PSTF_Input('move 126 710; wait 200; click 1')"
    Wait-MpTrue host "mpOnStack('START_MAIN')" 15
    Send-Mp host "PSTF_Input('move 350 694; wait 200; click 1')"
    Wait-MpTrue host "mpPilotStatus and mpPilotStatus:find('host')" 10
    Check $true "Host starts its steps: $(Get-MpValue host 'mpPilotStatus')"
  }
  Check ((Read-MpLog host) -notmatch 'lua error|cmd \d+: (?!ok)|faulted') 'no Lua error'
} catch { Write-Host "FAIL $_"; $fail++ } finally {
  Stop-Mp
  Exit-Game $lock
}
Write-Host "m1: $(if ($fail) { "$fail failed" } else { 'ok' })"
exit [int]($fail -gt 0)
