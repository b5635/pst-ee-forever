# SPDX-License-Identifier: GPL-2.0-or-later
# Default loop: build (Release x64), L0 unit tests, static hook verification against the on-disk exe, and the
# quick tool tests (tests/tools/quick.txt: string literal sizes, the address-0 codegen guard on this build,
# translations, changelog). Prints only errors and the summary; full logs in build\logs\.
# -Build DIR: another build folder than build\ (two sessions in this checkout cannot share one: the PDB is locked).
param([string]$Exe = 'C:\GOG Games\Planescape Torment - Enhanced Edition\Torment.exe', [string]$Build = '')
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$build = if ($Build) { $Build } else { Join-Path $root 'build' }
$logs = Join-Path $build 'logs'
New-Item -ItemType Directory -Force $logs | Out-Null

# Python for the tool tests, looked up before the PATH is cleaned (the WindowsApps "python" stub runs nothing).
$py = $null
foreach ($c in @(Get-Command python, py -CommandType Application -ErrorAction SilentlyContinue)) {
  $ErrorActionPreference = 'Continue'  # PS 5.1 turns native stderr into errors (a traceback when pytest is missing)
  try { & $c.Source -c "import pytest" *> $null } catch { }
  $ErrorActionPreference = 'Stop'
  if ($LASTEXITCODE -eq 0) { $py = $c.Source; break }
}

# The user PATH has a stray quote (Nsight entry); use a clean PATH. The VS generator finds MSBuild itself.
$callerPath = $env:PATH  # put back at the end: a dot-less call still shares the caller's environment
$env:PATH = "$env:SystemRoot\System32;$env:SystemRoot;$env:SystemRoot\System32\WindowsPowerShell\v1.0;C:\Program Files\CMake\bin"

$fail = 0
function Step($name, [scriptblock]$cmd) {
  $log = Join-Path $logs "$name.log"
  $ErrorActionPreference = 'Continue'  # PS 5.1 turns native stderr into errors
  & $cmd *> $log
  if ($LASTEXITCODE -ne 0) {
    Write-Host "FAIL $name (exit $LASTEXITCODE), log: $log"
    Get-Content $log | Select-String -Pattern 'error|FAIL' | Select-Object -First 20 | ForEach-Object { Write-Host "  $_" }
    $script:fail++
    return $false
  }
  return $true
}

$ok = Step 'configure' { cmake -S $root -B $build -G 'Visual Studio 16 2019' -A x64 }
if ($ok) { $ok = Step 'build' { cmake --build $build --config Release -- /m /nologo /v:m } }
if ($ok) {
  Step 'unit' { & "$build\Release\pstf_tests.exe" } | Out-Null
  Step 'verify' { & "$build\Release\pstf_verify.exe" $Exe } | Out-Null
  Get-Content "$logs\unit.log", "$logs\verify.log" | Select-String -Pattern '^(unit|verify):' | ForEach-Object { Write-Host $_ }
  if ($py) {
    $quick = Get-Content (Join-Path $root 'tests\tools\quick.txt') | Where-Object { $_ -and -not $_.StartsWith('#') } |
      ForEach-Object { Join-Path $root "tests\tools\$_" }
    $env:PATH = $callerPath  # the tests call git and other tools from the user's PATH (the clean one was for the build)
    $env:PSTF_DLL = "$build\Release\pst_forever.dll"  # the codegen guard scans this build's DLL
    Step 'tools' { & $py -m pytest @quick -q -p no:cacheprovider } | Out-Null
    Remove-Item Env:\PSTF_DLL
    $line = Get-Content "$logs\tools.log" | Select-String -Pattern '\d+ (passed|failed)' | Select-Object -Last 1
    Write-Host "tools: $line"
  } else {
    Write-Host 'tools: skipped, no Python with pytest (python -m pip install -r tests\tools\requirements.txt)'
  }
}
$env:PATH = $callerPath
if ($fail) { Write-Host "check: $fail step(s) failed"; exit 1 }
Write-Host 'check: ok'
