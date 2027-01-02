# SPDX-License-Identifier: GPL-2.0-or-later
# Builds the release zip: its layout mirrors the game folder, so a player only unzips it into
# "Planescape Torment - Enhanced Edition" (next to Torment.exe). Same files as tools\deploy.ps1.
#   version.dll, pst_forever.dll, pst_forever_config.exe
#   pst_forever\sounds\, assets\{vfx,lighting,dice,gore,containers}\
#   override\PF*.BAM / PF*.WAV / PORTRT*.BMP
# No pst_forever.ini: the DLL (first start) and pst_forever_config.exe write it, so unzipping an
# update over the old one keeps the player's settings.
# -Bin    folder with the built binaries (default build\Release; run tools\check.ps1 first)
# -Out    output folder (default build\package)
# -Version name in the zip file (default: git describe)
# The lighting and HD art zips (not in git) are made by tools\pack_release.py.
# Used by .github/workflows/release.yml. Exit 0 = zip(s) written; prints their paths.
param(
  [string]$Bin = '',
  [string]$Out = '',
  [string]$Version = ''
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if (-not $Bin) { $Bin = Join-Path $root 'build\Release' }
if (-not $Out) { $Out = Join-Path $root 'build\package' }
if (-not $Version) {
  $Version = (& git -C $root describe --tags --always --dirty 2>$null)
  if (-not $Version) { $Version = 'dev' }
}
$Version = $Version.Trim()

$stage = Join-Path $Out 'stage'
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force -Confirm:$false }
New-Item -ItemType Directory -Force $stage | Out-Null

foreach ($f in 'version.dll', 'pst_forever.dll', 'pst_forever_config.exe') {
  $p = Join-Path $Bin $f
  if (-not (Test-Path $p)) { Write-Host "package: missing $p (build first: tools\check.ps1)"; exit 1 }
  Copy-Item $p $stage
}

function Put($src, $dstDir) {
  $s = Join-Path $root $src
  if (-not (Test-Path $s)) { Write-Host "package: missing $src"; exit 1 }
  $d = Join-Path $stage $dstDir
  New-Item -ItemType Directory -Force $d | Out-Null
  Copy-Item $s $d
}
Put 'data\vfxlight.tsv'    'pst_forever\assets\vfx'
Put 'data\fireframes.tsv'  'pst_forever\assets\vfx'
Put 'data\vfxglow.tsv'     'pst_forever\assets\vfx'
Put 'data\vfxmod.tsv'      'pst_forever\assets\vfx'
Put 'data\pvrz_warm.txt'   'pst_forever\assets'
Put 'data\bamshadow.tsv'   'pst_forever\assets\sprites'
Put 'data\shadowbody\*.DEP' 'pst_forever\assets\sprites\body'
Put 'data\arealights.tsv'  'pst_forever\assets\lighting'
Put 'data\nightlamps.tsv'  'pst_forever\assets\lighting'
Put 'data\nightlamps.bin'  'pst_forever\assets\lighting'
if (Test-Path 'data\animlights.tsv') { Put 'data\animlights.tsv'  'pst_forever\assets\lighting' }
Put 'data\fog.tsv'         'pst_forever\assets\lighting'
Put 'data\particles.tsv'   'pst_forever\assets\lighting'
Put 'data\d20_numbers.bin' 'pst_forever\assets\dice'
Put 'data\hitmat.2da'      'pst_forever\assets\gore'
Put 'data\hitarmor.tsv'    'pst_forever\assets\gore'
Put 'data\deaths\gibs.bin'  'pst_forever\assets\deaths'
Put 'data\statusfx_atlas.bin' 'pst_forever\assets\statusfx'
Put 'data\vfx_atlas.bin' 'pst_forever\assets\statusfx'
Put 'data\spellwarp.tsv' 'pst_forever\assets\statusfx'
Put 'data\hires\effects\*.HDS' 'pst_forever\assets\hires\effects'
Put 'data\menu\*' 'pst_forever\assets\menu'
Put 'data\ui\*' 'pst_forever\assets\ui'
Put 'data\mp\mp_ui.menu' 'pst_forever\mp'
Put 'data\chargen\races.tsv' 'pst_forever\chargen'
Put 'data\chargen\ui\*' 'pst_forever\assets\chargen_ui'
Put 'data\containers\*' 'pst_forever\assets\containers'  # CONTAINR.2DA ([sound] container_sounds)
Put 'data\footsteps\*' 'pst_forever\assets\footsteps'  # walking sounds from IWD:EE ([sound] footsteps)
Put 'data\needle\*' 'pst_forever\assets\needle'  # NEEDLE.ITM with its sound ([sound] needle_sound)
Put 'third_party\openal-soft\*' 'pst_forever\openal'  # OpenAL Soft ([sound] surround) with its license
Put 'data\config_media\*' 'pst_forever\config_media'
$langdir = Join-Path $stage 'pst_forever\lang'  # player texts per language (core/text.h; en_US = the list to translate)
New-Item -ItemType Directory -Force $langdir | Out-Null
Copy-Item (Join-Path $root 'data\lang\*') $langdir -Recurse
$sounds = Join-Path $stage 'pst_forever\sounds'
New-Item -ItemType Directory -Force $sounds | Out-Null
Get-ChildItem (Join-Path $root 'sounds') -Filter *.wav | ForEach-Object { Copy-Item $_.FullName $sounds }
$ovr = Join-Path $stage 'override'
New-Item -ItemType Directory -Force $ovr | Out-Null
Get-ChildItem (Join-Path $root 'data\override') -File | ForEach-Object { Copy-Item $_.FullName $ovr }
Copy-Item (Join-Path $root 'COPYING') (Join-Path $stage 'pst_forever\COPYING')
# The notices of the MIT/BSD code in the DLL and the menus have to travel with it
$lic = Join-Path $stage 'pst_forever\licenses'
New-Item -ItemType Directory -Force $lic | Out-Null
foreach ($d in Get-ChildItem (Join-Path $root 'third_party') -Directory) {
  Get-ChildItem $d.FullName -Filter 'LICENSE*' -File | ForEach-Object { Copy-Item $_.FullName (Join-Path $lic "$($d.Name).txt") }
}
@"
pst_forever $Version for Planescape: Torment: Enhanced Edition (GOG 3.2.2.0, 64-bit)

Install: unzip everything into the game folder, the one with Torment.exe
(e.g. C:\GOG Games\Planescape Torment - Enhanced Edition). Start the game as usual.
Options: run pst_forever_config.exe in the game folder.
Updating: unzip over the old version. Your settings in pst_forever\pst_forever.ini are kept;
new options show up with their defaults.
Remove: delete version.dll, pst_forever.dll, pst_forever_config.exe, the pst_forever folder
and override\PF*.*, override\ACT_06.WAV, override\SHAIR.BAM (and PORTRT6.BMP, PORTRT7.BMP, PORTRT8.BMP, and CONTAINR.2DA from 0.3.0 or older) from the game folder.
Log: pst_forever\logs\pst_forever.log.
"@ | Set-Content -Encoding utf8 (Join-Path $stage 'pst_forever\README.txt')

# Entries written one by one with "/" names: PS 5.1's Compress-Archive and .NET Framework's
# ZipFile.CreateFromDirectory both write "\" (breaks other unzippers); Compress-Archive also fails on big archives.
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
function Write-Zip($dir, $zipPath) {
  $base = (Resolve-Path $dir).Path.TrimEnd('\') + '\'
  $z = [System.IO.Compression.ZipFile]::Open($zipPath, [System.IO.Compression.ZipArchiveMode]::Create)
  try {
    Get-ChildItem $dir -Recurse -File | Sort-Object FullName | ForEach-Object {
      $name = $_.FullName.Substring($base.Length).Replace('\', '/')
      [System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($z, $_.FullName, $name,
        [System.IO.Compression.CompressionLevel]::Optimal) | Out-Null
    }
  } finally { $z.Dispose() }
}
$zip = Join-Path $Out "pst_forever-$Version.zip"
if (Test-Path $zip) { Remove-Item $zip -Force -Confirm:$false }
Write-Zip $stage $zip
Write-Host "package: $zip"

exit 0
