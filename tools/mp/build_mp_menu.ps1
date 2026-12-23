# Builds data\mp\mp_ui.menu (the multiplayer screens and their Lua) and data\override\NOPORTLS.BMP (the empty-slot
# portrait) from PSTEE-PassCoop's own builder (third_party\passcoop\src, unchanged, MIT).
#
# PassCoop's build_ui.ps1 reads the game's UI.menu, edits it and appends its menus. Forever makes the edits in memory
# at run time (src\modules\mp\mp_menu.h), so here the builder gets a small stand-in UI.menu that holds only the anchors
# it looks for, followed by a split mark; everything after the mark is what PassCoop appends: that is mp_ui.menu.
# No game file is read or stored.
#
#   powershell -ExecutionPolicy Bypass -File tools\mp\build_mp_menu.ps1      (then tools\deploy.ps1)
$ErrorActionPreference = 'Stop'
$repo = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$pc = Join-Path $repo 'third_party\passcoop\src'
$tmp = Join-Path ([IO.Path]::GetTempPath()) ('pstf_mp_' + [Guid]::NewGuid().ToString('N'))
$lat = [Text.Encoding]::GetEncoding(28591)
$mark = '--PSTF-MP-SPLIT--'
# The anchors of PST:EE 3.2.2's UI.menu that build_ui.ps1 asserts (the same text as tests\unit\test_mp.cpp).
$stub = @"
menu
{
	name 'START_MAIN'
	onOpen
	"
		hasSaveGames = game:HasSaveGames()
	"
}
``
	function getDialogRowClickable(row)
		return dialogTable[row].marker ~= nil
	end
	function getDialogEntryText(row)
		local text = dialogTable[row].text
		return text
	end
	function addDialogMessage(text,marker,makeTop)
		local tab = {}
	end
``
menu
{
	name 'WORLD_DIALOG'
	onOpen
	"
			Infinity_SetBackground('BACKGROUND_DIALOG')
	"
	list
	{
		action
		"
			if(not getDialogRowClickable(worldPlayerDialogSelection)) then return end
			worldScreen:OnDialogReplyClick(dialogTable[worldPlayerDialogSelection].marker)
			worldPlayerDialogSelection = 0
		"
		hover
		"
			if(gameOptions.m_bConfirmDialog == true) then return end
			if(not dialogTable[mouseoverRow]) then return end
		"
	}
}
menu
{
	name "WORLD_ACTIONBAR"
	onOpen
	"
			openGemMenus(false)
	"
	onClose
	"
			closeGemMenus(false)
	"
}
$mark
"@
try {
  New-Item -ItemType Directory -Force (Join-Path $tmp 'work'), (Join-Path $tmp 'lua'), (Join-Path $tmp 'build') | Out-Null
  [IO.File]::WriteAllText((Join-Path $tmp 'work\PST_UI.menu.orig'), ($stub -replace "`r?`n", "`r`n"), $lat)
  Copy-Item (Join-Path $pc 'lua\mp_logic.lua') (Join-Path $tmp 'lua') -Force
  & (Join-Path $pc 'build_ui.ps1') -Root $tmp | Write-Host
  $all = [IO.File]::ReadAllText((Join-Path $tmp 'build\UI.menu'), $lat)
  $at = $all.IndexOf($mark)
  if ($at -lt 0 -or $all.IndexOf($mark, $at + 1) -ge 0) { throw "split mark not found once in PassCoop's output" }
  $tail = $all.Substring($at + $mark.Length).TrimStart("`r", "`n")
  $out = Join-Path $repo 'data\mp\mp_ui.menu'
  New-Item -ItemType Directory -Force (Split-Path $out) | Out-Null  # not in a fresh clone
  [IO.File]::WriteAllText($out, $tail, $lat)
  Copy-Item (Join-Path $tmp 'build\NOPORTLS.BMP') (Join-Path $repo 'data\override\NOPORTLS.BMP') -Force
  "wrote $out ($($tail.Length) bytes) and data\override\NOPORTLS.BMP"
} finally {
  if (Test-Path -LiteralPath $tmp) { Remove-Item -LiteralPath $tmp -Recurse -Force }
}
