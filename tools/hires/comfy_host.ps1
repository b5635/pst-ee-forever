# SPDX-License-Identifier: GPL-2.0-or-later
# Keeps ComfyUI running on this PC while an upscaling script wants it: starts it, restarts it when it crashes or hangs,
# keeps the PC awake, and stops it again (only the one it started) when nobody has asked for it for a while.
#
#   comfy_host.ps1 [-Root DIR]            watch DIR (default: this script's folder; needs ComfyUI\ and venv\ in it)
#   comfy_host.ps1 -Install               helper PC, once: start with Windows (Startup folder) and start now
#   comfy_host.ps1 -Uninstall             take it out of the Startup folder
#   -ExitWhenIdle                         end after stopping ComfyUI (how the main PC runs it for itself)
#
# The scripts (tools/hires/upscale.py KeepAlive) write a new number into DIR\comfy.want every 30 s while they run.
# DIR\comfy.args (optional) = ComfyUI's command line; default "--listen 0.0.0.0 --port 8188". Log: DIR\comfy_host.log.
param([string]$Root = $PSScriptRoot, [switch]$Install, [switch]$Uninstall, [switch]$ExitWhenIdle,
      [int]$IdleMinutes = 20, [int]$HangSeconds = 180, [int]$PollSeconds = 10)
$ErrorActionPreference = 'Stop'
$Root = (Resolve-Path $Root).Path.TrimEnd('\')
$link = Join-Path ([Environment]::GetFolderPath('Startup')) 'pstf ComfyUI helper.lnk'
if ($Uninstall) { Remove-Item $link -ErrorAction SilentlyContinue; 'Removed from the Startup folder.'; return }
$py = "$Root\venv\Scripts\python.exe"
foreach ($f in $py, "$Root\ComfyUI\main.py") { if (-not (Test-Path $f)) { throw "$f is missing" } }
if ($Install) {
  $run = "-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File `"$PSCommandPath`" -Root `"$Root`""
  $s = (New-Object -ComObject WScript.Shell).CreateShortcut($link)
  $s.TargetPath = "$env:SystemRoot\System32\WindowsPowerShell\v1.0\powershell.exe"
  $s.Arguments = $run
  $s.WorkingDirectory = $Root
  $s.WindowStyle = 7
  $s.Save()
  Start-Process $s.TargetPath -ArgumentList $run -WindowStyle Hidden
  "Done. This PC now starts ComfyUI by itself whenever the main PC needs it. You can close this window."
  return
}

$made = $false
$mutex = New-Object Threading.Mutex($true, "Local\pstf_comfy_host_$($Root -replace '[\\:]', '_')", [ref]$made)
if (-not $made) { return }  # one per folder

$log = "$Root\comfy_host.log"
function Write-HostLog([string]$m) {
  try { Add-Content $log "$(Get-Date -Format 'yyyy-MM-dd HH:mm:ss') $m" -Encoding utf8 } catch {}
}
$argLine = '--listen 0.0.0.0 --port 8188'
if (Test-Path "$Root\comfy.args") { $argLine = (Get-Content "$Root\comfy.args" -Raw).Trim() }
$port = if ($argLine -match '--port\s+(\d+)') { $Matches[1] } else { '8188' }
Add-Type -Namespace Pstf -Name Power -MemberDefinition '[DllImport("kernel32.dll")] public static extern uint SetThreadExecutionState(uint f);'

function Test-Comfy {
  try { $null = Invoke-WebRequest "http://127.0.0.1:$port/system_stats" -UseBasicParsing -TimeoutSec 15; $true } catch { $false }
}
function Get-ComfyProcess {  # whoever started it: the batch file by hand counts too (venv python starts a second python)
  $listen = @(Get-NetTCPConnection -LocalPort $port -State Listen -ErrorAction SilentlyContinue | ForEach-Object OwningProcess)
  @(Get-CimInstance Win32_Process -Filter "Name='python.exe'" | Where-Object {
      $_.CommandLine -match 'main\.py' -and ($_.CommandLine -match "--port\s+$port\b" -or $listen -contains $_.ProcessId) })
}
function Stop-Comfy { Get-ComfyProcess | ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue } }
function Read-Want { try { (Get-Content "$Root\comfy.want" -Raw -ErrorAction Stop).Trim() } catch { $null } }

$want = Read-Want
$wantedAt = if ($ExitWhenIdle) { Get-Date } else { [datetime]::MinValue }  # an old number from before a reboot asks for nothing
$okAt = Get-Date; $startedAt = [datetime]::MinValue; $ours = $false; $wasUp = $false; $fails = 0
Write-HostLog "watching $Root, port $port ($argLine)"
while ($true) {
  $now = Get-Date
  $w = Read-Want
  if ($w -and $w -ne $want) { $want = $w; $wantedAt = $now }
  $wanted = ($now - $wantedAt).TotalMinutes -lt $IdleMinutes
  $null = [Pstf.Power]::SetThreadExecutionState($(if ($wanted) { [uint32]2147483649 } else { [uint32]2147483648 }))
  $up = Test-Comfy
  if ($up) {
    if (-not $wasUp) { Write-HostLog 'ComfyUI answers' }
    $okAt = $now; $fails = 0
    if (-not $wanted -and $ours) {
      $q = try { Invoke-RestMethod "http://127.0.0.1:$port/queue" -TimeoutSec 15 } catch { $null }
      if ($q -and -not $q.queue_running.Count -and -not $q.queue_pending.Count) {
        Write-HostLog "not asked for in $IdleMinutes min, stopping ComfyUI"
        Stop-Comfy
        $ours = $up = $false
      }
    }
  } elseif ($wanted) {
    $proc = Get-ComfyProcess
    $since = [Math]::Min(($now - $okAt).TotalSeconds, ($now - $startedAt).TotalSeconds)
    if ($proc -and $since -gt $HangSeconds) {
      Write-HostLog "ComfyUI (PID $($proc.ProcessId -join ', ')) has not answered for $([int]$since) s, killing it"
      Stop-Comfy
      $proc = $null
    }
    if (-not $proc -and ($now - $startedAt).TotalSeconds -gt [Math]::Min(600, 30 * $fails)) {
      if ($startedAt -ne [datetime]::MinValue -or $wasUp) { Write-HostLog 'ComfyUI is gone (crashed or closed)' }
      foreach ($l in 'comfyui', 'comfyui.err') {  # the crash's own log stays readable
        if (Test-Path "$Root\$l.log") { Move-Item "$Root\$l.log" "$Root\$l.prev.log" -Force -ErrorAction SilentlyContinue }
      }
      foreach ($d in 'input', 'output', 'temp', 'user') { $null = New-Item -ItemType Directory -Force "$Root\ComfyUI\$d" }
      $p = Start-Process $py -ArgumentList "main.py $argLine" -WorkingDirectory "$Root\ComfyUI" -WindowStyle Hidden -PassThru `
        -RedirectStandardOutput "$Root\comfyui.log" -RedirectStandardError "$Root\comfyui.err.log"
      $startedAt = $now; $ours = $true; $fails++
      Write-HostLog "started ComfyUI (PID $($p.Id), try $fails)"
    }
  }
  $wasUp = $up
  if (-not $wanted -and -not $up -and $ExitWhenIdle) { Write-HostLog 'idle, ending'; return }
  Start-Sleep $PollSeconds
}
