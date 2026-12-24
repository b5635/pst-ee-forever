# SPDX-License-Identifier: GPL-2.0-or-later
# Records the screen (Desktop Duplication, ffmpeg ddagrab) while tools\launch.ps1 runs a scenario.
#   tools\record.ps1 -Out build\rec\fight.mp4 -Launch @{Save='000000126'; Lua='tests\ingame\x.lua'; Until='...'; Env=@{...}}
# The game runs full screen on the primary display. Its mode switch at start-up cuts Desktop Duplication
# (DXGI_ERROR_ACCESS_LOST), so ffmpeg starts once the log says the world is loaded (-StartAt regex).
# Give the scenario a short delay (PSTF_TEST_TICK) so nothing happens before the recording runs.
# The video is scaled to -Width at -Fps; recording stops when launch.ps1 returns (-Close is always passed).
# Sound: tools\audio_loop.py records the speakers (WASAPI loopback) beside ffmpeg; both log the wall clock
# of their first sample/frame (ffmpeg via RTCTIME + showinfo in an FFREPORT log), and the mux lines them up.
# -NoAudio = video only. Needs PyAudioWPatch (python -m pip install --user PyAudioWPatch).
# -Grab dda | gdi | auto (default): Desktop Duplication, or GDI (gdigrab: slower, but works when Desktop
# Duplication gives no frames, seen 2026-11-30 with the only display on DXGI output 0). auto tries one
# Desktop Duplication frame first (5 s) and falls back to GDI; the choice is printed ('record: capture ...').
param(
  [Parameter(Mandatory)] [string]$Out,
  [Parameter(Mandatory)] [hashtable]$Launch,
  [int]$Fps = 30,
  [int]$Width = 1280,
  [int]$Output = 0,
  [string]$StartAt = 'autoload: world ready',
  [string]$Game = 'C:\GOG Games\Planescape Torment - Enhanced Edition',
  [string]$Ffmpeg = 'ffmpeg',
  [switch]$NoAudio,
  [switch]$DrawMouse,   # show the mouse pointer in the video
  [ValidateSet('auto', 'dda', 'gdi')] [string]$Grab = 'auto',
  [switch]$Clicks       # log lines 'showcase_click: DX,DY' / 'showcase_mouse: ...' drive the real mouse (see below)
)
$ErrorActionPreference = 'Stop'
# A file named after this process while we record: sound hooks on this PC (Claude Code's task sounds) keep quiet
# when they see one, or they would be in the video (the sound is a loopback of the speakers).
$mark = Join-Path (Split-Path -Parent $PSScriptRoot) "build\tmp\recording\$PID"
New-Item -ItemType File -Force $mark | Out-Null
trap { Remove-Item $mark -ErrorAction SilentlyContinue; break }
$Out = [IO.Path]::GetFullPath($Out)
New-Item -ItemType Directory -Force (Split-Path -Parent $Out) | Out-Null
$log = Join-Path $Game 'pst_forever\logs\pst_forever.log'
$ffExe = (Get-Command $Ffmpeg).Source
if ($Grab -eq 'auto') {
  $probe = Join-Path $env:TEMP 'pstf_dda_probe.png'
  Remove-Item $probe -ErrorAction SilentlyContinue
  $p = Start-Process $ffExe -ArgumentList "-hide_banner -loglevel error -y -f lavfi -i ddagrab=output_idx=${Output}:framerate=10,hwdownload,format=bgra -frames:v 1 `"$probe`"" -PassThru -WindowStyle Hidden
  if (-not $p.WaitForExit(5000)) { $p.Kill() }
  $Grab = if (Test-Path $probe) { 'dda' } else { 'gdi' }
}
Write-Host "record: capture $Grab"
$t0 = Get-Date

$Launch['Close'] = $true
$Launch['Hires'] = $true   # recordings show the game as the ini has it
$job = Start-Job -ScriptBlock {
  param($script, $a)
  & $script @a *>&1 | ForEach-Object { "$_" }
  "launch-exit $LASTEXITCODE"
} -ArgumentList (Join-Path $PSScriptRoot 'launch.ps1'), $Launch

# Wait for the loaded world in a log written after we started.
$ff = $null
while ($job.State -eq 'Running') {
  if ((Test-Path $log) -and (Get-Item $log -ErrorAction SilentlyContinue).LastWriteTime -gt $t0 -and
      (Select-String -Path $log -Pattern $StartAt -Quiet)) { break }
  Start-Sleep -Milliseconds 100
}
$dir = Split-Path -Parent $Out
$stem = [IO.Path]::GetFileNameWithoutExtension($Out)
$video = if ($NoAudio) { $Out } else { Join-Path $dir "$stem.video.mp4" }
$wav = Join-Path $dir "$stem.audio.wav"
$stop = Join-Path $dir "$stem.audio.stop"
$report = Join-Path $dir "$stem.ffreport.log"
$au = $null
if ($job.State -eq 'Running') {
  Start-Sleep -Milliseconds 300
  if (-not $NoAudio) {
    Remove-Item $stop, $wav -ErrorAction SilentlyContinue
    $apsi = New-Object Diagnostics.ProcessStartInfo
    $apsi.FileName = (Get-Command python).Source
    $apsi.Arguments = "-P `"$(Join-Path $PSScriptRoot 'audio_loop.py')`" `"$wav`" `"$stop`""
    $apsi.UseShellExecute = $false
    $apsi.RedirectStandardOutput = $true
    $au = [Diagnostics.Process]::Start($apsi)
  }
  # Branch 2 of the graph logs the first frame's wall clock (RTCTIME, us since 1970) for the audio sync.
  $dm = if ($DrawMouse) { 1 } else { 0 }
  $tail = "[v]scale=${Width}:-2:flags=lanczos,format=yuv420p[out0];" +
          "[s]select=eq(n\,0),setpts=RTCTIME/1000000/TB,showinfo,nullsink"
  if ($Grab -eq 'gdi') {
    # the desktop under the game window's client area when it is not full screen (GDI reads a GL window's
    # own surface as one stale frame, the desktop it is composed into moves); else the whole desktop
    $gw = Get-Process Torment -ErrorAction SilentlyContinue | Where-Object { $_.MainWindowHandle -ne 0 } | Select-Object -First 1
    $src = 'desktop'
    if ($gw) {
      Add-Type -Namespace Pstf -Name Win -MemberDefinition @'
[System.Runtime.InteropServices.DllImport("user32.dll")] public static extern bool GetClientRect(System.IntPtr h, int[] r);
[System.Runtime.InteropServices.DllImport("user32.dll")] public static extern bool ClientToScreen(System.IntPtr h, int[] p);
[System.Runtime.InteropServices.DllImport("user32.dll")] public static extern int GetSystemMetrics(int i);
'@ -ErrorAction SilentlyContinue
      $r = New-Object int[] 4; $pt = New-Object int[] 2
      if ([Pstf.Win]::GetClientRect($gw.MainWindowHandle, $r) -and [Pstf.Win]::ClientToScreen($gw.MainWindowHandle, $pt)) {
        $cw, $ch = ($r[2] - $r[2] % 2), ($r[3] - $r[3] % 2)
        $sw0, $sh0 = [Pstf.Win]::GetSystemMetrics(0), [Pstf.Win]::GetSystemMetrics(1)
        if ($cw -gt 0 -and ($cw -lt $sw0 -or $ch -lt $sh0)) { $src = "-offset_x $($pt[0]) -offset_y $($pt[1]) -video_size ${cw}x${ch} -i desktop" }
      }
    }
    Write-Host "record: gdigrab $src"
    if ($src -eq 'desktop') { $src = '-i desktop' }
    $in = "-f gdigrab -framerate $Fps -draw_mouse $dm $src -filter_complex `"[0:v]split[v][s];$tail`" -map `"[out0]`""
  } else {
    $in = "-f lavfi -i `"ddagrab=output_idx=${Output}:framerate=${Fps}:draw_mouse=${dm},hwdownload,format=bgra,split[v][s];$tail`""
  }
  $psi = New-Object Diagnostics.ProcessStartInfo
  $psi.FileName = $ffExe
  $psi.Arguments = "-hide_banner -loglevel error -y $in -c:v libx264 -preset veryfast -crf 16 -r $Fps `"$video`""
  $psi.UseShellExecute = $false
  $psi.RedirectStandardInput = $true
  $psi.WorkingDirectory = $dir
  $psi.EnvironmentVariables['FFREPORT'] = "file=$stem.ffreport.log:level=32"
  $ff = [Diagnostics.Process]::Start($psi)
  Write-Host "record: ffmpeg pid $($ff.Id) -> $video"
}
if ($Clicks) {
  # Mouse commands from the scenario's log lines (tools\human_mouse.cs moves like a hand: arcs, overshoot, tremor):
  #   showcase_click: DX,DY                        glide to DX,DY px from the screen centre and left-click (old form)
  #   showcase_mouse: VERB c DX,DY [MS]            VERB move | click | rclick; DX,DY px from the screen centre
  #   showcase_mouse: VERB s X,Y [MS]              X,Y screen px (the game runs full screen on the primary display)
  #   showcase_mouse: VERB u X,Y [MS] UW,UH        X,Y in UI units of a UW x UH UI (Infinity_GetScreenSize)
  #   showcase_mouse: fidget on|off                small idle wanders while no command comes (off by default)
  Add-Type -Path (Join-Path $PSScriptRoot 'human_mouse.cs')
  [Pstf.Human]::Init()
  $sw, $sh = [Pstf.Human]::GetSystemMetrics(0), [Pstf.Human]::GetSystemMetrics(1)
  $pat = 'showcase_(?:click: (-?\d+),(-?\d+)|mouse: (move|click|rclick) ([cus]) (-?\d+),(-?\d+)(?: (\d+))?(?: (\d+),(\d+))?|mouse: fidget (on|off))'
  $seen = @(Select-String -Path $log -Pattern $pat).Count   # lines of earlier runs
  $fidget, $idle = $false, [Diagnostics.Stopwatch]::StartNew()
  while ($job.State -eq 'Running') {
    $hits = @(Select-String -Path $log -Pattern $pat)
    for ($i = $seen; $i -lt $hits.Count; $i++) {
      $g = $hits[$i].Matches[0].Groups
      if ($g[10].Success) { $fidget = $g[10].Value -eq 'on'; continue }
      if ($g[1].Success) { $verb, $tx, $ty, $ms = 'click', ($sw / 2 + [int]$g[1].Value), ($sh / 2 + [int]$g[2].Value), 0 }
      else {
        $verb = $g[3].Value
        $ms = if ($g[7].Success) { [int]$g[7].Value } else { 0 }
        if ($g[4].Value -eq 'u') {
          $uw, $uh = [double]$g[8].Value, [double]$g[9].Value
          $tx, $ty = ([int]$g[5].Value * $sw / $uw), ([int]$g[6].Value * $sh / $uh)
        } elseif ($g[4].Value -eq 's') { $tx, $ty = [int]$g[5].Value, [int]$g[6].Value }
        else { $tx, $ty = ($sw / 2 + [int]$g[5].Value), ($sh / 2 + [int]$g[6].Value) }
      }
      [Pstf.Human]::Move([int]$tx, [int]$ty, $ms)
      if ($verb -eq 'click') { [Pstf.Human]::Click(0) } elseif ($verb -eq 'rclick') { [Pstf.Human]::Click(1) }
      Write-Host "record: $verb $([int]$tx),$([int]$ty)"
      $idle.Restart()
    }
    $seen = $hits.Count
    if ($fidget -and $idle.ElapsedMilliseconds -gt 2200) { [Pstf.Human]::Fidget(); $idle.Restart() }
    Start-Sleep -Milliseconds 40
  }
}
$lines = Receive-Job $job -Wait
Remove-Job $job
if ($ff) {
  if (-not $ff.HasExited) { $ff.StandardInput.Write('q'); $ff.StandardInput.Close() }
  if (-not $ff.WaitForExit(30000)) { $ff.Kill() }
}
if ($au) {
  New-Item -ItemType File -Force $stop | Out-Null
  $aline = $au.StandardOutput.ReadLine()
  if (-not $au.WaitForExit(10000)) { $au.Kill() }
  Remove-Item $stop -ErrorAction SilentlyContinue
  $v0 = $null
  if (Test-Path $report) {
    $m = Select-String -Path $report -Pattern 'Parsed_showinfo.*pts_time:([0-9.]+)' | Select-Object -First 1
    if ($m) { $v0 = [double]$m.Matches[0].Groups[1].Value }
  }
  if ($v0) {
    # <stem>.events.txt: the run's lua notes and voice lines at their second in the video (for cutting)
    $first = [DateTimeOffset]::FromUnixTimeMilliseconds([long]($v0 * 1000)).LocalDateTime
    $ev = foreach ($l in (Get-Content $log)) {
      if ($l -match '^(\d\d:\d\d:\d\d\.\d{3}) (lua note: .*|voice: .*|tbc: .* turn.*)$') {
        $at = [DateTime]::ParseExact("$($first.ToString('yyyy-MM-dd')) $($Matches[1])", 'yyyy-MM-dd HH:mm:ss.fff', $null)
        $s = ($at - $first).TotalSeconds
        if ($s -ge -5) { '{0,8:F2}  {1}' -f $s, $Matches[2] }
      }
    }
    Set-Content -Encoding utf8 (Join-Path $dir "$stem.events.txt") $ev
  }
  if ($aline -match '^audio: start ([0-9.]+)' -and $v0 -and (Test-Path $video) -and (Test-Path $wav)) {
    $a0 = [double]$Matches[1]
    $off = $a0 - $v0   # < 0: the audio began before the first frame
    $ain = if ($off -lt 0) { "-ss {0:F4} -i `"$wav`"" -f (-$off) } else { "-itsoffset {0:F4} -i `"$wav`"" -f $off }
    $mux = "-hide_banner -loglevel error -y -i `"$video`" $ain -map 0:v -map 1:a -c:v copy " +
           "-af aresample=48000 -ac 2 -c:a aac -b:a 192k -shortest -movflags +faststart `"$Out`""
    $p = Start-Process -FilePath $ffExe -ArgumentList $mux -NoNewWindow -Wait -PassThru
    if ($p.ExitCode -eq 0) {
      Write-Host ("record: audio offset {0:N0} ms" -f ($off * 1000))
      Remove-Item $video, $wav, $report -ErrorAction SilentlyContinue
    } else { Write-Host "record: mux failed, kept $video and $wav" }
  } else {
    Write-Host "record: no audio sync ($aline; first frame $v0), kept $video"
    if (Test-Path $video) { Move-Item -Force $video $Out }
  }
}
$code = 1
foreach ($l in $lines) { if ($l -match '^launch-exit (\d+)') { $code = [int]$Matches[1] } }
$lines | Where-Object { $_ -match 'launch:|TEST FAIL|error' } | ForEach-Object { Write-Host $_ }
if (Test-Path $Out) { Write-Host ("record: {0:N1} MB, launch exit {1}" -f ((Get-Item $Out).Length / 1MB), $code) }
else { Write-Host "record: no video" }
Remove-Item $mark -ErrorAction SilentlyContinue
exit $code
