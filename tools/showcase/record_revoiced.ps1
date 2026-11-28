# SPDX-License-Identifier: GPL-2.0-or-later
# Records the clips of the "Planescape: Torment, fully revoiced" Short (PST Revoiced must be installed), one MP4 per
# clip (build\rec\revoiced\<name>.mp4 + <name>.events.txt), so any clip can be redone alone:
#   tools\showcase\record_revoiced.ps1                 all clips
#   tools\showcase\record_revoiced.ps1 -Only dhall,ravel
# Each clip is a walkthrough save (tools\install_walk_saves.ps1) and tools\showcase\short_talk.lua with its talkers
# (shown name, reply patterns per line, lines). Game music is off and ambients at 20 while recording (Baldur.lua, put
# back afterwards). Then python -I tools/showcase/make_revoiced.py cuts build\rec\revoiced\revoiced_short.mp4.
param(
  [string[]]$Only = @(),
  [int]$Width = 1920,
  [int]$Fps = 60,
  [string]$Docs = (Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'Planescape Torment - Enhanced Edition')
)
$ErrorActionPreference = 'Stop'
$Only = @($Only | ForEach-Object { $_ -split ',' } | Where-Object { $_ })   # -File passes 'a,b' as one string
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$out = Join-Path $root 'build\rec\revoiced'
$tmp = Join-Path $root 'build\tmp\revoiced'
New-Item -ItemType Directory -Force $out, $tmp | Out-Null
$talk = Get-Content -Raw (Join-Path $PSScriptRoot 'short_talk.lua')

$clips = [ordered]@{
  dhall     = @{Save = '000700014'; Talkers = "{'Dhall', {}, 4}"}
  deionarra = @{Save = '000700019'; Talkers = "{'Deionarra', {}, 4}, {'Morte', {}, 3}"}
  annah     = @{Save = '000700022'; Talkers = "{'Annah', {}, 4}"}
  dakkon    = @{Save = '000700032'; Talkers = "{[[Dak'kon]], {}, 4}, {'Ebb Creakknees', {}, 3}"}
  ravel     = @{Save = '000700161'; Talkers = "{'Ravel', {}, 4}, {'Fall-from-Grace', {}, 3}"}
}

$baldur = Join-Path $Docs 'Baldur.lua'
function Set-Value([string]$file, [string]$pattern, [string]$value) {
  $txt = [IO.File]::ReadAllText($file)
  $m = [regex]::Match($txt, $pattern, 'Multiline')
  if (-not $m.Success) { throw "no match for $pattern in $file" }
  $new = $txt.Substring(0, $m.Groups[2].Index) + $value + $txt.Substring($m.Groups[2].Index + $m.Groups[2].Length)
  [IO.File]::WriteAllText($file, $new)
  return $m.Groups[2].Value
}
$musicPat = "(SetPrivateProfileString\('Program Options','Volume Music',')(\d+)('\))"
$ambPat = "(SetPrivateProfileString\('Program Options','Volume Ambients',')(\d+)('\))"
$music = $null
$amb = $null
$failed = @()
try {
  $music = Set-Value $baldur $musicPat '0'
  $amb = Set-Value $baldur $ambPat '20'
  Write-Host "revoiced: game music off (was $music), ambients 20 (was $amb)"
  foreach ($name in $clips.Keys) {
    if ($Only.Count -and $Only -notcontains $name) { continue }
    $c = $clips[$name]
    $lua = Join-Path $tmp "$name.lua"
    Set-Content -Encoding utf8 $lua ("pstfTalkers = {$($c.Talkers)}`n" + $talk)
    $launch = @{Save = $c.Save; Lua = $lua; Env = @{PSTF_DLG_TEST = '1'; PSTF_TBC_NOFIGHT = '1'}
                Until = 'short_talk: done|TEST FAIL'; Timeout = 600}
    Write-Host "revoiced: recording $name"
    & (Join-Path $root 'tools\record.ps1') -Out (Join-Path $out "$name.mp4") -Width $Width -Fps $Fps -Launch $launch
    if ($LASTEXITCODE -ne 0) { $failed += $name }
    Set-Value $baldur $musicPat '0' | Out-Null   # the engine writes Baldur.lua back on exit
    Set-Value $baldur $ambPat '20' | Out-Null
  }
} finally {
  if ($null -ne $music) { Set-Value $baldur $musicPat $music | Out-Null; Write-Host "revoiced: game music back to $music" }
  if ($null -ne $amb) { Set-Value $baldur $ambPat $amb | Out-Null }
}
if ($failed.Count) { Write-Host "revoiced: FAILED $($failed -join ', ')"; exit 1 }
Write-Host "revoiced: clips in $out"
