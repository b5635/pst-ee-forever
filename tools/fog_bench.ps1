# SPDX-License-Identifier: GPL-2.0-or-later
# Does uncovering the fog of war stutter? tests\ingame\fog_walk.lua in each save: 30 s of exploring a covered map ("fog"), then a
# new start with the same walk on the uncovered one ("seen"). ~80 s a place; the table of tools/frames.py at the end.
#   tools\fog_bench.ps1 -Out build\frames\fog [-Only hive,lower] [-Runs 2] [-Sample] [-FogOnly]
param([Parameter(Mandatory)][string]$Out, [string[]]$Only = @(), [int]$Runs = 1, [switch]$Sample, [switch]$FogOnly)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$places = [ordered]@{ hive = '000000126'; party8 = '000000200'; lower = '000700088'; catacombs = '000700070'; baator = '000700182'; mortuary = '000700012' }
$Only = @($Only | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
$logs = 'C:\GOG Games\Planescape Torment - Enhanced Edition\pst_forever\logs'
if (-not [IO.Path]::IsPathRooted($Out)) { $Out = Join-Path $root $Out }
New-Item -ItemType Directory -Force $Out | Out-Null
$bad = 0
. (Join-Path $PSScriptRoot 'game_lock.ps1')
& "$PSScriptRoot\with_option.ps1" -Set 'Window/Full Screen=1' -Run {
  foreach ($run in 1..$Runs) { foreach ($k in $places.Keys) {
    if ($Only.Count -and $Only -notcontains $k) { continue }
    $route = ''
    foreach ($phase in 'fog', 'seen') {
      if ($phase -eq 'seen' -and ($FogOnly -or -not $route)) { continue }
      $lua = "$Out\$k.$phase.lua"
      $pre = if ($phase -eq 'seen') { "pstfFog = {route = {$route}}`n" } else { '' }
      [IO.File]::WriteAllText($lua, $pre + [IO.File]::ReadAllText("$root\tests\ingame\fog_walk.lua"))
      $lock = Enter-Game  # held until the recording is copied
      try {
        Remove-Item "$logs\frames_*.csv", "$logs\samples_*.txt" -ErrorAction SilentlyContinue
        & "$PSScriptRoot\itest.ps1" -Save $places[$k] -Lua $lua -Timeout 100 -Until 'fog_walk: ok|TEST FAIL' -Env @{ PSTF_DLG_TEST = '1'
          PSTF_TEST_TICK = '1'; PSTF_TBC_NOFIGHT = '1'; PSTF_FILE_LOG = '1'; PSTF_SAMPLE = "$([int][bool]$Sample)" } | Out-Null
        if ($LASTEXITCODE) { $script:bad++ }
        Write-Host "fog_bench: $k $phase run $run exit $LASTEXITCODE"
        Copy-Item "$logs\pst_forever.log" "$Out\$k.$phase.$run.log"
        foreach ($f in Get-ChildItem "$logs\frames_*_$phase.csv") {
          Copy-Item $f.FullName "$Out\$k.$phase.$run.csv"
          $s = $f.FullName -replace 'frames_(.*)\.csv$', 'samples_$1.txt'
          if (Test-Path $s) { Copy-Item $s "$Out\$k.$phase.$run.txt" }
        }
        $m = Select-String "$logs\pst_forever.log" -Pattern 'fog_walk: (route (.*)|.*cells uncovered.*|.*TEST FAIL.*)'
        $m | Where-Object { $_.Line -notmatch 'route ' } | ForEach-Object { Write-Host "  $($_.Line)" }
        if ($phase -eq 'fog') { $route = "$(($m | Where-Object { $_.Matches[0].Groups[2].Value } | Select-Object -Last 1).Matches.Groups[2].Value)" }
      } finally { Exit-Game $lock }
    }
  } }
}
python -I "$PSScriptRoot\frames.py" $Out
exit $bad
