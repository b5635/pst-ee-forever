# SPDX-License-Identifier: GPL-2.0-or-later
# Two copies of the game on one PC for the multiplayer tests (docs/MULTIPLAYER_PLAN.md, M1-M6). Dot-source it.
#   New-MpSecond              makes (or refreshes) the second copy: big folders are junctions to the real game, loose files
#                             hard links; engine.lua (own engine_name), the ini, logs, cache and Documents folder are its own
#   Remove-MpSecond           takes it away again (junctions first, so nothing of the real game is touched)
#   Start-Mp [-Only host]     [mp] enabled=1, [party] enabled=1 size=9, both in windows, same frame rate; starts host and client
#   Send-Mp host 'lua ...'    runs Lua in that copy (env PSTF_CMD_DIR, src/modules/dev/remote.cpp), waits for its log line
#   Get-MpValue host 'expr'   the value of a Lua expression, as text
#   Wait-Mp host 'regex' [-Seconds N]    waits for a log line; throws when it does not come or the game closed
#   Save-MpShot host NAME     picture of the whole frame, menus included -> build\mp\NAME.png
#   Join-Mp [-Save 000000126] the whole way in: host loads that save, client joins, both ready, Start Game, both in the world
#                             (the save is copied to the host's mpsave for the run; Stop-Mp takes new folders there away)
#   Stop-Mp                   closes the copies this script started and puts the ini and Baldur.lua back
# $env:PSTF_MP_LINUX = '1' (before a test_*.ps1): the same with two Linux games in WSL. New-MpSecond makes both, from the game and the home
# folder in PSTF_LINUX_GAME_DIR and PSTF_LINUX_HOME (tests/linux/ingame.py), under ~/pstf-mp; logs and pictures in build\mp-linux.
# $env:PSTF_MP_LINUX = 'soft': also drawn by the processor (no graphics driver in WSL), lighting and HD art off, twice the time to wait.
# Hold the game lock (tools\game_lock.ps1) around Start-Mp .. Stop-Mp.
$ErrorActionPreference = 'Stop'
$MpRoot = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$MpOut = Join-Path $MpRoot 'build\mp'
$MpDocs = [Environment]::GetFolderPath('MyDocuments')
$MpName = 'Planescape Torment - EE mp second'
$Mp = @{
  host   = @{ Game = 'C:\GOG Games\Planescape Torment - Enhanced Edition'; Home = (Join-Path $MpDocs 'Planescape Torment - Enhanced Edition'); X = 20 }
  client = @{ Game = 'C:\GOG Games\PST-EE mp second'; Home = (Join-Path $MpDocs $MpName); X = 1070 }
}
$MpSlow = if ($env:PSTF_MP_LINUX -eq 'soft') { 2 } else { 1 }
if ($env:PSTF_MP_LINUX) {
  $MpDistro = if ($env:PSTF_WSL) { $env:PSTF_WSL } else { 'Ubuntu' }
  $MpLinuxDir = "$(wsl -d $MpDistro --exec printenv HOME)/pstf-mp"  # your own folder there
  $MpOut = Join-Path $MpRoot 'build\mp-linux'
  foreach ($who in 'host', 'client') {
    $d = "\\wsl.localhost\$MpDistro" + ("$MpLinuxDir/$who" -replace '/', '\')
    $Mp[$who].Game = "$d\game"; $Mp[$who].Home = "$d\home\.local\share\Planescape Torment - Enhanced Edition"
  }
}
function ConvertTo-MpPath([string]$p) {   # as the game sees it
  if (-not $env:PSTF_MP_LINUX) { return $p }
  '/mnt/' + $p.Substring(0, 1).ToLower() + ($p.Substring(2) -replace '\\', '/')
}
$MpUtf8 = New-Object Text.UTF8Encoding $false

function Remove-MpSecond {
  $g = $Mp.client.Game
  if (-not (Test-Path -LiteralPath $g)) { return }
  if (-not (Test-Path -LiteralPath (Join-Path $g 'mp_second.txt'))) { throw "$g was not made by this script: left alone" }
  # Junctions go with rmdir, which removes the link and never what is behind it.
  foreach ($d in @((Join-Path $g 'pst_forever'), $g)) {
    if (Test-Path -LiteralPath $d) {
      Get-ChildItem -LiteralPath $d -Directory -Force | Where-Object { $_.Attributes -band [IO.FileAttributes]::ReparsePoint } |
        ForEach-Object { [IO.Directory]::Delete($_.FullName, $false) }
    }
  }
  $left = @(Get-ChildItem -LiteralPath $g -Recurse -Force | Where-Object { $_.Attributes -band [IO.FileAttributes]::ReparsePoint })
  if ($left.Count) { throw "links left in ${g}: $($left[0].FullName)" }
  Remove-Item -LiteralPath $g -Recurse -Force -Confirm:$false
}

function New-MpSecond {
  if ($env:PSTF_MP_LINUX) {
    $from = if ($env:PSTF_LINUX_GAME_DIR) { $env:PSTF_LINUX_GAME_DIR } else { '/home/b/pstf-game' }
    $docs = if ($env:PSTF_LINUX_HOME) { $env:PSTF_LINUX_HOME } else { '/home/b/pstf-home' }
    wsl -d $MpDistro --exec python3 "$(ConvertTo-MpPath $MpRoot)/tests/linux/ingame.py" $from $docs --make "$MpLinuxDir/host" "$MpLinuxDir/client"
    if ($LASTEXITCODE) { throw "the two Linux games were not made ($LASTEXITCODE)" }
    foreach ($who in 'host', 'client') { New-Item -ItemType Directory -Force "$($Mp[$who].Home)\mpsave", "$($Mp[$who].Game)\pst_forever\logs" | Out-Null }
    return
  }
  Remove-MpSecond
  $from = $Mp.host.Game; $g = $Mp.client.Game
  New-Item -ItemType Directory $g | Out-Null
  [IO.File]::WriteAllText((Join-Path $g 'mp_second.txt'), "Made by pst-ee-forever tools\mp\mp_lib.ps1. Folders are links to the real game: remove with Remove-MpSecond.")
  Get-ChildItem -LiteralPath $from -Directory | Where-Object Name -ne 'pst_forever' |
    ForEach-Object { New-Item -ItemType Junction -Path (Join-Path $g $_.Name) -Value $_.FullName | Out-Null }
  Get-ChildItem -LiteralPath $from -File | Where-Object { $_.Name -in 'Torment.exe', 'chitin.key', 'version.dll', 'pst_forever.dll' -or $_.Extension -eq '.dll' } |
    ForEach-Object { New-Item -ItemType HardLink -Path (Join-Path $g $_.Name) -Value $_.FullName | Out-Null }
  [IO.File]::WriteAllText((Join-Path $g 'engine.lua'), "engine_name=`"$MpName`"`r`nengine_mode=3`r`n", $MpUtf8)
  $p = Join-Path $g 'pst_forever'
  New-Item -ItemType Directory $p, (Join-Path $p 'logs') | Out-Null
  Get-ChildItem -LiteralPath (Join-Path $from 'pst_forever') -Directory | Where-Object { $_.Name -notin 'logs', 'cache' } |
    ForEach-Object { New-Item -ItemType Junction -Path (Join-Path $p $_.Name) -Value $_.FullName | Out-Null }
  New-Item -ItemType Directory -Force $Mp.client.Home | Out-Null
}

# "sec.key=v" into the ini text; a key that is missing is an error (deploy first: it adds this build's keys).
function Edit-MpIni([string]$text, [hashtable]$want) {
  $sec = ''; $done = @{}
  $out = foreach ($l in ($text -split "`r?`n")) {
    if ($l -match '^\[(.+)\]') { $sec = $Matches[1] }
    elseif ($l -match '^([A-Za-z0-9_]+)=' -and $want.ContainsKey("$sec.$($Matches[1])")) {
      $k = "$sec.$($Matches[1])"; $done[$k] = 1; "$($Matches[1])=$($want[$k])"; continue
    }
    $l
  }
  foreach ($k in $want.Keys) { if (-not $done[$k]) { throw "pst_forever.ini has no $k (run tools\deploy.ps1)" } }
  $out -join "`r`n"
}
function Edit-MpLua([string]$text, [hashtable]$want) {
  $lines = @($text -split "`r?`n" | Where-Object { $_ })
  foreach ($k in $want.Keys) {
    $s, $n = $k -split '/', 2
    $head = "SetPrivateProfileString('$s','$n',"
    $lines = @($lines | Where-Object { -not $_.StartsWith($head) }) + "$head'$($want[$k])')"
  }
  ($lines -join "`r`n") + "`r`n"
}
function Get-MpLog([string]$who) { Join-Path $Mp[$who].Game 'pst_forever\logs\pst_forever.log' }
function Read-MpLog([string]$who) {
  $f = Get-MpLog $who
  if (-not (Test-Path -LiteralPath $f)) { return '' }
  $s = [IO.File]::Open($f, 'Open', 'Read', 'ReadWrite, Delete')
  try { (New-Object IO.StreamReader $s).ReadToEnd() } finally { $s.Dispose() }
}

# The originals wait in build\mp\restore until Stop-Mp: a run that was killed is put back by the next Start-Mp.
function Restore-MpFiles {
  $r = Join-Path $MpOut 'restore'
  $list = "$r\mpsave.txt"   # the folders the host's mpsave had before the run: only later ones go
  if (Test-Path $list) {
    $had = @(Get-Content -LiteralPath $list)
    Get-ChildItem -LiteralPath (Join-Path $Mp.host.Home 'mpsave') -Directory | Where-Object { $_.Name -notin $had -and $_.Name -ne 'default' } |
      ForEach-Object { Remove-Item -LiteralPath $_.FullName -Recurse -Force -Confirm:$false }
    Remove-Item -LiteralPath $list -Confirm:$false
  }
  if (Test-Path "$r\pst_forever.ini") { Move-Item -Force "$r\pst_forever.ini" (Join-Path $Mp.host.Game 'pst_forever\pst_forever.ini') }
  if (Test-Path "$r\Baldur.lua") { Move-Item -Force "$r\Baldur.lua" (Join-Path $Mp.host.Home 'Baldur.lua') }
}

function Start-Mp([ValidateSet('both', 'host', 'client')][string]$Only = 'both', [hashtable]$Ini = @{}, [int]$Width = 1024, [int]$Height = 768, [string]$Save = '', [hashtable]$Lua = @{}, [int]$Y = 40, [string[]]$Names = @('Hostess', 'Guest'), [string]$Session = 'pstf test') {
  if (-not $env:PSTF_MP_LINUX -and (Get-Process Torment -ErrorAction SilentlyContinue)) { throw 'Torment is already running: close it first' }
  New-Item -ItemType Directory -Force $MpOut, "$MpOut\restore" | Out-Null
  Restore-MpFiles
  $hostIni = Join-Path $Mp.host.Game 'pst_forever\pst_forever.ini'
  $hostLua = Join-Path $Mp.host.Home 'Baldur.lua'
  Copy-Item $hostIni "$MpOut\restore\pst_forever.ini"
  Copy-Item $hostLua "$MpOut\restore\Baldur.lua"
  $want = @{ 'mp.enabled' = '1'; 'party.enabled' = '1'; 'party.size' = '9'; 'tbc.bg3_layout' = '1' }
  if ($env:PSTF_MP_LINUX -eq 'soft') { foreach ($k in 'lighting.enabled', 'hires.areas', 'hires.sprites', 'hires.effects', 'hires.animations', 'hires.portraits') { $want[$k] = '0' } }
  foreach ($k in $Ini.Keys) { $want[$k] = $Ini[$k] }
  $iniText = Edit-MpIni ([IO.File]::ReadAllText($hostIni)) $want
  $luaText = [IO.File]::ReadAllText($hostLua)
  foreach ($who in 'host', 'client') {
    if ($Only -ne 'both' -and $Only -ne $who) { continue }
    $w = $Mp[$who]
    if (-not (Test-Path -LiteralPath $w.Game)) { throw "no $($w.Game): New-MpSecond first" }
    [IO.File]::WriteAllText((Join-Path $w.Game 'pst_forever\pst_forever.ini'), $iniText, $MpUtf8)
    $o = @{ 'Window/Full Screen' = '0'; 'Window/w' = "$Width"; 'Window/h' = "$Height"; 'Window/x' = "$($w.X)"; 'Window/y' = "$Y"
            'Multiplayer/Player Name' = $(if ($who -eq 'host') { $Names[0] } else { $Names[1] })
            'Multiplayer/Session Name' = $Session; 'Multiplayer/Session Password' = ''; 'Multiplayer/TCP/IP Address' = '127.0.0.1' }
    if ($Save) { $o['Game Options/Last Save PST'] = $Save }
    foreach ($k in $Lua.Keys) { $o[$k] = $Lua[$k] }
    [IO.File]::WriteAllText((Join-Path $w.Home 'Baldur.lua'), (Edit-MpLua $luaText $o), $MpUtf8)
    $w.Cmd = Join-Path $MpOut "cmd_$who"
    New-Item -ItemType Directory -Force $w.Cmd | Out-Null
    Remove-Item "$($w.Cmd)\*" -Force -Confirm:$false -ErrorAction SilentlyContinue
    $log = Get-MpLog $who
    if (Test-Path -LiteralPath $log) { Remove-Item -LiteralPath $log -Confirm:$false }
    $env:PSTF_CMD_DIR = ConvertTo-MpPath $w.Cmd
    try {
      $w.Proc = if ($env:PSTF_MP_LINUX) {
        # wsl.exe lives as long as the game; a test's PSTF_* variables go along.
        $vars = @(Get-ChildItem Env:PSTF_* | Where-Object { $_.Name -notin 'PSTF_MP_LINUX', 'PSTF_WSL' } | ForEach-Object { "$($_.Name)=$($_.Value)" })
        if ($env:PSTF_MP_LINUX -eq 'soft') { $vars += 'GALLIUM_DRIVER=llvmpipe', 'LIBGL_ALWAYS_SOFTWARE=1' }
        Start-Process wsl.exe -WindowStyle Hidden -PassThru -ArgumentList (@('-d', $MpDistro, '--exec', 'bash', "$(ConvertTo-MpPath $MpRoot)/tests/linux/mp_game.sh", "$MpLinuxDir/$who") + $vars)
      } else { Start-Process (Join-Path $w.Game 'Torment.exe') -WorkingDirectory $w.Game -PassThru }
    } finally { Remove-Item Env:PSTF_CMD_DIR }
    $w.N = 0
    # One after the other: the second folder's files are links to the first one's and the engine opens loose files with no
    # sharing. Two starts in the same moment closed one of them (bgee.lua not read, Torment.exe+59EBDD).
    Wait-Mp $who 'dev: start menu up' -Seconds 60 | Out-Null
  }
  Start-Sleep -Milliseconds 700
}

function Wait-Mp([string]$who, [string]$regex, [int]$Seconds = 30, [int]$From = 0) {
  $end = (Get-Date).AddSeconds($Seconds * $MpSlow)
  while ($true) {
    $t = Read-MpLog $who
    if ($t -cmatch 'CRASH [(]') { $c = @(($t -split "`n") -cmatch 'CRASH [(]')[0]; throw "${who} crashed: $c" }
    if ($From -lt $t.Length) {
      $hit = [regex]::Match($t.Substring($From), "(?m)^.*(?:$regex).*$")
      if ($hit.Success) { return $hit.Value.Trim() }
    }
    if ($Mp[$who].Proc.HasExited) { throw "$who closed by itself (exit $($Mp[$who].Proc.ExitCode)) while waiting for '$regex'" }
    if ((Get-Date) -gt $end) { throw "${who}: no '$regex' in $Seconds s" }
    Start-Sleep -Milliseconds 100
  }
}

function Send-Mp([string]$who, [string]$lua, [int]$Seconds = 20) {
  $w = $Mp[$who]; $w.N++
  [IO.File]::WriteAllText("$($w.Cmd)\next.lua", $lua, $MpUtf8)
  Move-Item -Force "$($w.Cmd)\next.lua" "$($w.Cmd)\cmd.lua"
  $l = Wait-Mp $who "dev: cmd $($w.N): " -Seconds $Seconds
  if ($l -notmatch "cmd $($w.N): ok") { throw "${who}: $l" }
}
function Get-MpValue([string]$who, [string]$expr) {
  $id = [Guid]::NewGuid().ToString('N').Substring(0, 8)
  Send-Mp $who "PSTF_Note('$id=' .. tostring($expr))"
  (Wait-Mp $who "$id=") -replace "^.*$id=", ''
}
# Waits until a Lua expression is true (asked every 300 ms).
function Wait-MpTrue([string]$who, [string]$expr, [int]$Seconds = 30) {
  $end = (Get-Date).AddSeconds($Seconds * $MpSlow)
  while ((Get-MpValue $who "($expr) and true or false") -ne 'true') {
    if ((Get-Date) -gt $end) { throw "${who}: '$expr' not true in $Seconds s" }
    Start-Sleep -Milliseconds 300
  }
}
function Join-Mp([string]$Save = '000000126') {
  $root = Join-Path $Mp.host.Home 'mpsave'
  $src = @(Get-ChildItem (Join-Path $Mp.host.Home 'save') -Directory | Where-Object Name -like "$Save*")
  if (-not $src.Count) { throw "no save $Save" }
  @(Get-ChildItem -LiteralPath $root -Directory | ForEach-Object Name) + 'default' | Set-Content -LiteralPath "$MpOut\restore\mpsave.txt" -Encoding utf8
  if (-not (Test-Path -LiteralPath (Join-Path $root $src[0].Name))) { Copy-Item -LiteralPath $src[0].FullName $root -Recurse }
  Send-Mp host 'mpHostPilot()'
  Wait-MpTrue host "mpOnStack('LOAD')" 40
  Start-Sleep -Milliseconds 700
  Send-Mp host "local n; for i, f in ipairs(gameSaves.files) do if tostring(f.fileName):find('$Save', 1, true) then n = f.fileName end end; PSTF_Note('mp: hosting save ' .. tostring(n)); loadScreen:LoadGame(n)"
  Wait-MpTrue host "mpOnStack('MULTIPLAYER') and mpaCharacters[1].name ~= ''" 60
  Send-Mp client 'mpJoinPilot()'
  Wait-MpTrue host "mpaPlayers[2].name == 'Guest'" 25
  Wait-MpTrue client "mpOnStack('MULTIPLAYER') and multiplayerLocalPlayerID == 2" 25
  Wait-MpTrue host "mpaCharacters[2].player == 2 and mpaCharacters[2].ready and multiplayer.donebuttonclickable" 25
}
function Start-MpWorld {
  Send-Mp host 'mpStartClick()'
  foreach ($who in 'host', 'client') { Wait-MpTrue $who 'e:GetActiveEngine() == e:GetEngineWorld()' 90 }
}
function Save-MpShot([string]$who, [string]$name) {
  $bmp = Join-Path $MpOut "$name.bmp"
  $at = (Read-MpLog $who).Length
  Send-Mp $who "PSTF_Shot([[$(ConvertTo-MpPath $bmp)]], 1)"
  $l = Wait-Mp $who 'dev: shot ' -From $at
  if ($l -notmatch ' ok$') { throw "${who}: $l" }
  Add-Type -AssemblyName System.Drawing
  $b = [Drawing.Image]::FromFile($bmp)
  try { $b.Save((Join-Path $MpOut "$name.png"), [Drawing.Imaging.ImageFormat]::Png) } finally { $b.Dispose() }
  Remove-Item $bmp -Confirm:$false
}
function Stop-Mp {
  foreach ($who in 'host', 'client') {
    $w = $Mp[$who]
    if ($w.Proc) {
      if ($env:PSTF_MP_LINUX) { wsl -d $MpDistro --exec bash "$(ConvertTo-MpPath $MpRoot)/tests/linux/mp_game.sh" "$MpLinuxDir/$who" --stop; $w.Proc.WaitForExit(5000) | Out-Null }
      if (-not $w.Proc.HasExited) { Stop-Process -Id $w.Proc.Id -Confirm:$false; $w.Proc.WaitForExit(10000) | Out-Null }
      # The game starts a second Torment.exe (its crash reporter), which ends by itself a moment after the game.
      $end = (Get-Date).AddSeconds(20)
      while ((Get-CimInstance Win32_Process -Filter "Name='Torment.exe' AND ParentProcessId=$($w.Proc.Id)") -and (Get-Date) -lt $end) { Start-Sleep -Milliseconds 200 }
      Start-Sleep -Milliseconds 200
      Copy-Item -LiteralPath (Get-MpLog $who) (Join-Path $MpOut "$who.log") -Force -ErrorAction SilentlyContinue
      $w.Proc = $null
    }
  }
  Restore-MpFiles
}
