# SPDX-License-Identifier: GPL-2.0-or-later
# Runs a command with Baldur.lua options changed, then puts them back (coverage plan G20). The game must be closed
# (it rewrites Baldur.lua on a normal exit; launch.ps1 -Close kills it, so the file keeps what we wrote).
#   tools\with_option.ps1 -Set 'Game Options/Difficulty Level=5' -Run { tools\scenario.ps1 -Id S169 }
#   -Set takes several 'Section/Key=Value'; a key that is absent is added and removed again afterwards.
param([Parameter(Mandatory)][string[]]$Set, [Parameter(Mandatory)][scriptblock]$Run)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'game_lock.ps1')
$gameLock = Enter-Game   # one game, several sessions: wait for the other test
try {
if (Get-Process Torment -ErrorAction SilentlyContinue) { Write-Host 'with_option: the game is running; close it first'; exit 2 }
$ini = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'Planescape Torment - Enhanced Edition\Baldur.lua'
$orig = [IO.File]::ReadAllText($ini)
$lines = [Collections.Generic.List[string]]($orig -split "`r?`n" | Where-Object { $_ -ne '' })
foreach ($s in $Set) {
  if ($s -notmatch '^([^/]+)/([^=]+)=(.*)$') { Write-Host "with_option: bad -Set $s"; exit 2 }
  $sec, $key, $val = $Matches[1], $Matches[2], $Matches[3]
  $pat = "^SetPrivateProfileString\('$([regex]::Escape($sec))','$([regex]::Escape($key))',"
  $new = "SetPrivateProfileString('$sec','$key','$val')"
  $i = -1
  for ($k = 0; $k -lt $lines.Count; $k++) { if ($lines[$k] -match $pat) { $i = $k } }
  if ($i -ge 0) { Write-Host "with_option: $($lines[$i]) -> $val"; $lines[$i] = $new } else { Write-Host "with_option: + $new"; $lines.Add($new) }
}
[IO.File]::WriteAllText($ini, (($lines -join "`r`n") + "`r`n"), (New-Object Text.UTF8Encoding $false))
$rc = 1
try { & $Run; $rc = $LASTEXITCODE }
finally {
  # back as it was, but keep launch.ps1's 'Last Save PST' line as the file had it before
  [IO.File]::WriteAllText($ini, $orig, (New-Object Text.UTF8Encoding $false))
  Write-Host 'with_option: Baldur.lua restored'
}
exit $rc
} finally { Exit-Game $gameLock }
