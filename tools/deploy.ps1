# SPDX-License-Identifier: GPL-2.0-or-later
# Copies version.dll, pst_forever.dll, pst_forever_config.exe (options window) and pst_forever\ (ini) into the game folder. Closes the game first.
# -Remove takes them out again (back to vanilla). An existing pst_forever.ini keeps its values (new keys added) unless -ResetIni.
param(
  [string]$Game = 'C:\GOG Games\Planescape Torment - Enhanced Edition',
  [switch]$Remove,
  [switch]$ResetIni,
  [string]$Build = ''   # another build folder than build\ (check.ps1 -Build)
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'game_lock.ps1')
$gameLock = Enter-Game   # one game, several sessions: wait for the other test
try {
$root = Split-Path -Parent $PSScriptRoot
$bin = Join-Path $(if ($Build) { $Build } else { Join-Path $root 'build' }) 'Release'

Get-Process -Name Torment -ErrorAction SilentlyContinue | ForEach-Object {
  Write-Host "closing Torment (pid $($_.Id))"
  Stop-Process -Id $_.Id -Confirm:$false -ErrorAction SilentlyContinue
  $_.WaitForExit(10000) | Out-Null
}

if ($Remove) {
  foreach ($f in 'version.dll', 'pst_forever.dll', 'pst_forever_config.exe') {
    $p = Join-Path $Game $f
    if (Test-Path $p) { Remove-Item $p -Confirm:$false; Write-Host "removed $f" }
  }
  Get-ChildItem (Join-Path $root 'data\override') -File -ErrorAction SilentlyContinue | ForEach-Object {
    $p = Join-Path $Game "override\$($_.Name)"
    if (Test-Path $p) { Remove-Item $p -Confirm:$false; Write-Host "removed override\$($_.Name)" }
  }
  # 0.2.8 to 0.3.0 put the container table in override\ (now pst_forever\assets\containers; the DLL takes the old copy out at start).
  $oldTable = Join-Path $Game 'override\CONTAINR.2DA'
  if ((Test-Path $oldTable) -and (Select-String -Path $oldTable -Pattern 'PFCS' -Quiet)) { Remove-Item $oldTable -Confirm:$false; Write-Host 'removed override\CONTAINR.2DA' }
  $ctn = Join-Path $Game 'pst_forever\assets\containers'
  if (Test-Path $ctn) { Remove-Item $ctn -Recurse -Confirm:$false; Write-Host 'removed pst_forever\assets\containers' }
  $steps = Join-Path $Game 'pst_forever\assets\footsteps'
  if (Test-Path $steps) { Remove-Item $steps -Recurse -Confirm:$false; Write-Host 'removed pst_forever\assets\footsteps' }
  $needle = Join-Path $Game 'pst_forever\assets\needle'
  if (Test-Path $needle) { Remove-Item $needle -Recurse -Confirm:$false; Write-Host 'removed pst_forever\assets\needle' }
  foreach ($f in 'pst_forever\assets\hires\effects\PFG2HORR.HDS', 'pst_forever\assets\hires\effects\PFG2CONF.HDS',
                 'pst_forever\assets\hires\effects\PFFIREH.HDS', 'pst_forever\assets\hires\effects\PFFIREL.HDS',
                 'pst_forever\assets\hires\effects\PFELECH.HDS', 'pst_forever\assets\hires\effects\PFELECL.HDS',
                 'pst_forever\assets\hires\effects\PFCOLDH.HDS', 'pst_forever\assets\hires\effects\PFCOLDL.HDS',
                 'pst_forever\assets\hires\effects\PFACIDH.HDS',
                 'pst_forever\assets\vfx\vfxmod.tsv', 'pst_forever\assets\statusfx\statusfx_bg2.bin',
                 'pst_forever\assets\statusfx\statusfx_bg2_hd.bin') {
    $p = Join-Path $Game $f
    if (Test-Path $p) { Remove-Item $p -Confirm:$false; Write-Host "removed $f" }
  }
  Write-Host 'deploy: removed (pst_forever\ folder with ini/logs kept)'
  exit 0
}

foreach ($f in 'version.dll', 'pst_forever.dll', 'pst_forever_config.exe') {
  if (-not (Test-Path (Join-Path $bin $f))) { Write-Host "missing $bin\${f}: run tools\check.ps1"; exit 1 }
  Copy-Item (Join-Path $bin $f) $Game -Force
}
$data = Join-Path $Game 'pst_forever'
New-Item -ItemType Directory -Force $data | Out-Null
$sounds = Join-Path $data 'sounds'
New-Item -ItemType Directory -Force $sounds | Out-Null
Get-ChildItem (Join-Path $root 'sounds') -Filter *.wav -ErrorAction SilentlyContinue | ForEach-Object { Copy-Item $_.FullName $sounds -Force }
$vfx = Join-Path $data 'assets\vfx'
New-Item -ItemType Directory -Force $vfx | Out-Null
Copy-Item (Join-Path $root 'data\vfxlight.tsv') $vfx -Force  # hand light table (lighting module)
Copy-Item (Join-Path $root 'data\fireframes.tsv') $vfx -Force  # how much burning creatures burn per frame
Copy-Item (Join-Path $root 'data\vfxglow.tsv') $vfx -Force   # hand glow overrides (lighting module)
Copy-Item (Join-Path $root 'data\vfxmod.tsv') $vfx -Force    # light rows the mod adds for its own effect BAMs
Copy-Item (Join-Path $root 'data\pvrz_warm.txt') (Join-Path $data 'assets') -Force  # default warm list (hires page read-ahead)
$sprdir = Join-Path $data 'assets\sprites'
New-Item -ItemType Directory -Force $sprdir | Out-Null
Copy-Item (Join-Path $root 'data\bamshadow.tsv') $sprdir -Force  # creatures whose shadow is not palette entry 1 (lighting module)
$bodydir = Join-Path $sprdir 'body'
New-Item -ItemType Directory -Force $bodydir | Out-Null
Copy-Item (Join-Path $root 'data\shadowbody\*.DEP') $bodydir -Force  # burning creatures without their flames (sprite_depth.py bodies)
$lightdir = Join-Path $data 'assets\lighting'
New-Item -ItemType Directory -Force $lightdir | Out-Null
Copy-Item (Join-Path $root 'data\arealights.tsv') $lightdir -Force  # hand area lights (lighting module)
Copy-Item (Join-Path $root 'data\nightlamps.tsv'), (Join-Path $root 'data\nightlamps.bin') $lightdir -Force  # torches and fires at night (tools/night_lamps.py)
if (Test-Path (Join-Path $root 'data\animlights.tsv')) { Copy-Item (Join-Path $root 'data\animlights.tsv') $lightdir -Force }  # area animations that light (lighting module)
Copy-Item (Join-Path $root 'data\fog.tsv') $lightdir -Force  # haze, ground fog and rain per area (atmosphere module)
Copy-Item (Join-Path $root 'data\particles.tsv') $lightdir -Force  # dust, ash, embers per area (atmosphere module)
$dice = Join-Path $data 'assets\dice'
New-Item -ItemType Directory -Force $dice | Out-Null
Copy-Item (Join-Path $root 'data\d20_numbers.bin') $dice -Force  # real-time d20 number atlas (tools/make_dice_bams.py)
$gore = Join-Path $data 'assets\gore'
New-Item -ItemType Directory -Force $gore | Out-Null
Copy-Item (Join-Path $root 'data\hitmat.2da') $gore -Force    # material rows (gore module; GemRB unhardcoded/pst)
Copy-Item (Join-Path $root 'data\hitarmor.tsv') $gore -Force  # animation -> armor (tools/hitmat.py)
$deaths = Join-Path $data 'assets\deaths'
New-Item -ItemType Directory -Force $deaths | Out-Null
Copy-Item (Join-Path $root 'data\deaths\gibs.bin') $deaths -Force  # BG2's body pieces (tools/death_art.py)
$sfx = Join-Path $data 'assets\statusfx'
New-Item -ItemType Directory -Force $sfx | Out-Null
Copy-Item (Join-Path $root 'data\statusfx_atlas.bin') $sfx -Force  # status-effect particle art (tools/make_statusfx_art.py)
Copy-Item (Join-Path $root 'data\vfx_atlas.bin') $sfx -Force       # fire, smoke, skull, acid flipbooks (tools/make_vfx_atlas.py)
Copy-Item (Join-Path $root 'data\spellwarp.tsv') $sfx -Force       # heat haze / shock waves / frost on the engine's spell effects
$hfe = Join-Path $data 'assets\hires\effects'
New-Item -ItemType Directory -Force $hfe | Out-Null
Copy-Item (Join-Path $root 'data\hires\effects\*.HDS') $hfe -Force  # BG2 status rings and Icewind hit effects, x4 HD ([hires] effects)
foreach ($f in 'statusfx_bg2.bin', 'statusfx_bg2_hd.bin') { $p = Join-Path $sfx $f; if (Test-Path $p) { Remove-Item $p -Confirm:$false } }  # old custom BG2 atlas
$menu = Join-Path $data 'assets\menu'
New-Item -ItemType Directory -Force $menu | Out-Null
Copy-Item (Join-Path $root 'data\menu\*') $menu -Force  # FOREVER on the main menu (tools/make_menu_title.py)
$ctn = Join-Path $data 'assets\containers'
New-Item -ItemType Directory -Force $ctn | Out-Null
Copy-Item (Join-Path $root 'data\containers\*') $ctn -Force  # CONTAINR.2DA: an override folder only while [sound] container_sounds=1 (tools/container_sounds.py)
$steps = Join-Path $data 'assets\footsteps'
New-Item -ItemType Directory -Force $steps | Out-Null
Copy-Item (Join-Path $root 'data\footsteps\*') $steps -Force  # PFS*.WAV, WAL_*.WAV: an override folder only while [sound] footsteps=1 (tools/footsteps.py)
$needle = Join-Path $data 'assets\needle'
New-Item -ItemType Directory -Force $needle | Out-Null
Copy-Item (Join-Path $root 'data\needle\*') $needle -Force  # NEEDLE.ITM with its sound: an override folder only while [sound] needle_sound=1 (tools/make_needle.py)
$oal = Join-Path $data 'openal'  # OpenAL Soft ([sound] surround; third_party/openal-soft)
New-Item -ItemType Directory -Force $oal | Out-Null
Copy-Item (Join-Path $root 'third_party\openal-soft\*') $oal -Force
$ui = Join-Path $data 'assets\ui'
New-Item -ItemType Directory -Force $ui | Out-Null
Copy-Item (Join-Path $root 'data\ui\*') $ui -Force  # the in-game options window's art, cut from the game's own UI (tools/make_options_ui.py)
$mpui = Join-Path $root 'data\mp\mp_ui.menu'  # multiplayer screens ([mp] enabled; tools\mp\build_mp_menu.ps1 makes it)
if (Test-Path $mpui) { $mpd = Join-Path $data 'mp'; New-Item -ItemType Directory -Force $mpd | Out-Null; Copy-Item $mpui $mpd -Force }
$cgd = Join-Path $data 'chargen'  # the character maker's races
New-Item -ItemType Directory -Force $cgd | Out-Null
Copy-Item (Join-Path $root 'data\chargen\races.tsv') $cgd -Force
$cgu = Join-Path $data 'assets\chargen_ui'  # its screens (tools/make_chargen_ui.py)
New-Item -ItemType Directory -Force $cgu | Out-Null
Copy-Item (Join-Path $root 'data\chargen\ui\*') $cgu -Force
$vs = Join-Path $data 'assets\voicesets'  # the character maker's voices (tools/voicesets.py); not in the release zip
New-Item -ItemType Directory -Force $vs | Out-Null
Copy-Item (Join-Path $root 'data\voicesets\*') $vs -Force
$heroes = Join-Path $root 'data\chargen\heroes'  # the eight heroes, made from our own copy of Diablo II: Resurrected (D:\d2r-classes is where they are built); in git, never in a release zip
if (Test-Path "$heroes\DWLK?LFB.BAM") {
  $cga = Join-Path $data 'assets\chargen'
  New-Item -ItemType Directory -Force $cga | Out-Null
  robocopy $heroes $cga *.BAM *.MOS *.PVRZ /PURGE /NJH /NJS /NDL /NFL /NP | Out-Null  # the changed ones only, and none that are no longer made
  if ($LASTEXITCODE -ge 8) { throw "robocopy of the heroes' art failed ($LASTEXITCODE)" }
  $global:LASTEXITCODE = 0
}
$cm = Join-Path $data 'config_media'
New-Item -ItemType Directory -Force $cm | Out-Null
Copy-Item (Join-Path $root 'data\config_media\*') $cm -Force  # previews in the options window (tools/make_config_media.py)
$lang = Join-Path $data 'lang'
New-Item -ItemType Directory -Force $lang | Out-Null
Copy-Item (Join-Path $root 'data\lang\*') $lang -Recurse -Force  # player texts per language (core/text.h; en_US = the list to translate)
# Turn-based hotbar BAMs (tools/make_ui_bams.py): PF* names, nothing of the game's is replaced.
Get-ChildItem (Join-Path $root 'data\override') -File -ErrorAction SilentlyContinue | ForEach-Object { Copy-Item $_.FullName (Join-Path $Game 'override') -Force }
$ini = Join-Path $data 'pst_forever.ini'
if ($ResetIni -or -not (Test-Path $ini)) { Copy-Item (Join-Path $root 'data\pst_forever.ini') $ini -Force }
else {
  # An existing ini keeps its values but gets this build's layout: new keys/sections with their defaults
  # (pst_forever_config.exe --upgrade; the old file is kept as pst_forever.ini.bak).
  $p = Start-Process -FilePath (Join-Path $Game 'pst_forever_config.exe') -ArgumentList '--upgrade', '--game', "`"$Game`"" -Wait -PassThru -NoNewWindow
  if ($p.ExitCode -ne 0) { Write-Host "deploy: ini upgrade failed (exit $($p.ExitCode))"; exit 1 }
}
Write-Host "deploy: ok -> $Game"
} finally { Exit-Game $gameLock }
