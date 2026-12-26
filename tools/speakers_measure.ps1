# SPDX-License-Identifier: GPL-2.0-or-later
# What comes out of every speaker on 5.1, measured in the running game (no 5.1 set needed): OpenAL Soft writes its output to a file
# instead of the sound card while tests\ingame\surround.lua plays a sound at five places, first with the engine's listener,
# then with ours. Prints the levels; exit 0 = behind with the engine's, in front with ours, left and right correct. ~40 s.
#   tools\speakers_measure.ps1 [-Save 000000126] [-Device | -Old] [-Space]
# -Device = recorded from the default output instead (tools\audio_loop.py), which must be set to 5.1; other programs' sound gets
# in too, so keep them quiet. -Old = the same with [sound] surround=0, the OpenAL the game brings: front left and right only.
# -Space = tests\ingame\sound_space.lua instead (distance, walls, echo; a dungeon save): each setting off and on, ~35 s.
param([string]$Save = '', [switch]$Device, [switch]$Old, [switch]$Space)
$test = if ($Space) { 'sound_space' } else { 'surround' }
if (-not $Save) { $Save = if ($Space) { '000000076' } else { '000000126' } }
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$dir = Join-Path $root 'build\speakers'
New-Item -ItemType Directory -Force $dir | Out-Null
$wav = Join-Path $dir 'out.wav'
if (Test-Path $wav) { Remove-Item $wav }
$conf = Join-Path $dir 'alsoft.ini'
[IO.File]::WriteAllText($conf, "[general]`r`ndrivers=wave`r`nchannels=surround51`r`nfrequency=48000`r`n[wave]`r`nfile=$($wav -replace '\\','/')`r`n")
$lua = Join-Path $dir 'measure.lua'
[IO.File]::WriteAllText($lua, "pstfMeasure = true`n" + [IO.File]::ReadAllText((Join-Path $root "tests\ingame\$test.lua")))
$stop = Join-Path $dir 'stop'
if (Test-Path $stop) { Remove-Item $stop }
$rec = $null
if ($Old -or $Device) { $rec = Start-Process python -ArgumentList '-P', "`"$PSScriptRoot\audio_loop.py`"", "`"$wav`"", "`"$stop`"" -WindowStyle Hidden -PassThru }
$on = if ($Old) { 0 } else { 1 }
& "$PSScriptRoot\with_option.ps1" -Set 'Program Options/Volume Music=0', 'Program Options/Volume Ambients=0' -Run {
  & "$PSScriptRoot\with_ini.ps1" -Set "sound.surround=$on", 'sound.speakers=4' -Run {
    & "$PSScriptRoot\itest.ps1" -Save $Save -Lua $lua -Env @{ PSTF_DLG_TEST = '1'; PSTF_TBC_NOFIGHT = '1'; ALSOFT_CONF = $(if ($rec) { '' } else { $conf }) } `
      -Until "${test}: ok|TEST FAIL" -Timeout 120 -Show 'lua note|FAIL|CRASH|sound: s'
  }
}
if ($rec) { Set-Content $stop 'stop'; $null = $rec.WaitForExit(5000) }
if (-not (Test-Path $wav)) { Write-Host 'speakers_measure: no recording'; exit 2 }
python -I "$PSScriptRoot\speakers_measure.py" $wav 'C:\GOG Games\Planescape Torment - Enhanced Edition\pst_forever\logs\pst_forever.log' $(if ($Old) { '--old' } elseif ($Space) { '--space' })
exit $LASTEXITCODE
