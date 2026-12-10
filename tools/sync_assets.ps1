# SPDX-License-Identifier: GPL-2.0-or-later
# Copies newly built asset zips into the asset repo (E:\pst-ee-forever-assets) and pushes them.
# Run it after pack_release.bat / pack_release.py. Never fails the caller: a missing repo only warns.
#   tools\sync_assets.ps1 -Version v0.1.12 [-NoPush] [-Repo DIR]
param(
    [string]$Version,
    [string]$Repo = 'E:\pst-ee-forever-assets',
    [switch]$NoPush
)
$ErrorActionPreference = 'Stop'
if (-not (Test-Path "$Repo\tools\import_zip.py")) {
    Write-Warning "asset repo not found at $Repo (see docs/ASSET_REPO.md): skipped"
    exit 0
}
$root = Split-Path $PSScriptRoot -Parent
$dir = if ($Version) { Join-Path $root "build\package\$Version" } else {
    Get-ChildItem (Join-Path $root 'build\package') -Directory | Sort-Object LastWriteTime -Descending | Select-Object -First 1 -ExpandProperty FullName
}
if (-not $dir -or -not (Test-Path $dir)) { Write-Warning "no package folder: skipped"; exit 0 }
$n = 0
foreach ($z in Get-ChildItem $dir -Filter 'pst_forever-*.zip') {
    if ($z.Name -match '^pst_forever-v[\d.]+\.zip$') { continue }   # the mod zip lives in this repo
    python -I "$Repo\tools\import_zip.py" $z.FullName
    if ($LASTEXITCODE -eq 0) { $n++ } else { Write-Warning "import failed for $($z.Name)" }
}
Write-Host "imported $n asset zip(s) from $dir"
if ($n -gt 0 -and -not $NoPush) {
    python -I "$Repo\tools\push_batches.py" -m "Assets from PST Forever $Version"
}
exit 0
