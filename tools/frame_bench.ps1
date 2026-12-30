# SPDX-License-Identifier: GPL-2.0-or-later
# Smoothness of the game in several areas, in and out of a fight: tests\ingame\frame_bench.lua in one save after another
# (~45 s each), the frame recordings copied to -Out, then the table of tools/frames.py.
#   tools\frame_bench.ps1 -Out build\frames\before [-Only hive,lower] [-Runs 2]
# -Sample: also where the game thread was every 0.5 ms (frames.py DIR --samples).
# Full screen (the desktop's size), as people play; -Window = as Baldur.lua has it.
#   python -I tools/frames.py build\frames\before build\frames\after       compare two sets
param([Parameter(Mandatory)][string]$Out, [string[]]$Only = @(), [int]$Runs = 1, [switch]$Window, [switch]$Sample)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$places = [ordered]@{
  hive = '000000126'; night = '000000166'; party8 = '000000200'; mortuary = '000700012'; catacombs = '000700070'
  lower = '000700088'; clerks = '000700110'; maze = '000700121'; curst = '000700167'; baator = '000700182'; fortress = '000700195'
}
$Only = @($Only | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
$logs = 'C:\GOG Games\Planescape Torment - Enhanced Edition\pst_forever\logs'
if (-not [IO.Path]::IsPathRooted($Out)) { $Out = Join-Path $root $Out }
New-Item -ItemType Directory -Force $Out | Out-Null
$bad = 0
. (Join-Path $PSScriptRoot 'game_lock.ps1')
$all = {
foreach ($run in 1..$Runs) {
  foreach ($k in $places.Keys) {
    if ($Only.Count -and $Only -notcontains $k) { continue }
    $lock = Enter-Game  # held until the recordings are copied
    try {
      Remove-Item "$logs\frames_*.csv", "$logs\samples_*.txt" -ErrorAction SilentlyContinue
      & "$PSScriptRoot\itest.ps1" -Save $places[$k] -Lua 'tests\ingame\frame_bench.lua' -Timeout 100 -Until 'frame_bench: ok|TEST FAIL' `
        -Env @{ PSTF_DLG_TEST = '1'; PSTF_TEST_TICK = '1'; PSTF_TBC_AUTOPARTY = '1'; PSTF_SAMPLE = "$([int][bool]$Sample)" } -Show 'TEST FAIL|faulted|CRASH' | Out-Null
      $code = $LASTEXITCODE
      if ($code) { $script:bad++ }
      Write-Host "frame_bench: $k run $run exit $code"
      Copy-Item "$logs\pst_forever.log" "$Out\$k.$run.log"
      foreach ($f in Get-ChildItem "$logs\frames_*.csv") {
        $phase = ($f.BaseName -split '_')[-1]
        Copy-Item $f.FullName "$Out\$k.$phase.$run.csv"
        $s = $f.FullName -replace 'frames_(.*)\.csv$', 'samples_$1.txt'
        if (Test-Path $s) { Copy-Item $s "$Out\$k.$phase.$run.txt" }
      }
    } finally { Exit-Game $lock }
  }
}
}
if ($Window) { & $all } else { & "$PSScriptRoot\with_option.ps1" -Set 'Window/Full Screen=1' -Run $all }
python -I "$PSScriptRoot\frames.py" $Out
exit $bad
