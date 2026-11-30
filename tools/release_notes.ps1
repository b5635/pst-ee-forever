# SPDX-License-Identifier: GPL-2.0-or-later
# Release notes for a tag: its CHANGELOG.md section ("## vX.Y.Z ..." up to the next "## "), then
# docs/RELEASE_INSTALL.md. Exit 1 when CHANGELOG.md has no section for the tag (the release workflow fails).
#   tools\release_notes.ps1 -Tag v0.1.4 [-Out FILE]   (no -Out: prints the notes)
param(
  [Parameter(Mandatory = $true)][string]$Tag,
  [string]$Out = ''
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$lines = Get-Content -Encoding UTF8 (Join-Path $root 'CHANGELOG.md')
$head = '^##\s+' + [regex]::Escape($Tag) + '(\s|$)'
$start = -1
for ($i = 0; $i -lt $lines.Count; $i++) { if ($lines[$i] -match $head) { $start = $i; break } }
if ($start -lt 0) {
  Write-Host "release_notes: CHANGELOG.md has no '## $Tag' section"
  exit 1
}
$end = $lines.Count
for ($i = $start + 1; $i -lt $lines.Count; $i++) { if ($lines[$i] -match '^##\s') { $end = $i; break } }
# GitHub release bodies keep single newlines as line breaks: join a bullet's wrapped lines into one.
$section = New-Object System.Collections.Generic.List[string]
foreach ($l in $lines[($start + 1)..($end - 1)]) {
  if ($l -match '^\s{2,}\S' -and $section.Count -gt 0 -and $section[$section.Count - 1]) {
    $section[$section.Count - 1] += ' ' + $l.Trim()
  } else { $section.Add($l) }
}
$body = @("## What's new in $Tag") + $section + @('', '---', '') +
        (Get-Content -Encoding UTF8 (Join-Path $root 'docs\RELEASE_INSTALL.md'))
$text = ($body -join "`n").Trim() + "`n"
if ($Out) {
  $dir = Split-Path -Parent $Out
  if ($dir -and -not (Test-Path $dir)) { New-Item -ItemType Directory -Force $dir | Out-Null }
  [IO.File]::WriteAllText($Out, $text, (New-Object Text.UTF8Encoding $false))
  Write-Host "release_notes: $Tag -> $Out ($($section.Count) changelog lines)"
} else {
  $text
}
exit 0
