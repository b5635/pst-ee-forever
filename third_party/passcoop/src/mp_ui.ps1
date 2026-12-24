# Passenger Co-Op: self-contained multiplayer UI for Planescape: Torment EE.
# Dot-sourced by build_ui.ps1. Produces menu text that uses ONLY resources PST:EE itself ships (its own frames, buttons, gem toggles, backgrounds)
# plus plain "fill" rectangles, so the mod ships no game art at all (it refers to PST's own resources by name).
# The lobby / connection LOGIC (Lua state, engine callbacks) is lua\mp_logic.lua; this file only authors the screens.
#
# PST art used (all verified present in PST's chitin.key):
#   LOADBG   full-screen frame with a big dark panel (PST's Load screen); drawn at x -171 so it covers the 1366-wide UI space (PST does the same with CONBG)
#   POPUP2   wide dialog frame (917x393)        - small dialogs (PST's Quit / info popups)
#   POPUP1   tall dialog frame (750x580)        - form dialogs (PST's item / spell description popups)
#   POPUPIMG emblem for the dialog frames       WIDEBUTT / SHRTBUTT / NORMBUTT   purple pill buttons       CHECKBUT   gem toggle (frame 0 off, 2 on)
#
# Conventions: a "text spec" is a uiStrings key ("KEY") or, with a leading '=', a Lua expression ("=getUiString('KEY')"). Lua expressions are
# written with single quotes (they sit inside double-quoted menu properties); any double quote is converted automatically.
$script:NL = "`r`n"
function UI-Join([string[]]$parts) { return ($parts -join $script:NL) }
function UI-Lua([string]$s) { if ($s.StartsWith('=')) { $s = $s.Substring(1) }; return $s.Replace('"', "'") }
function UI-TextProps([string]$text) {
  if ($text.StartsWith('=')) { return "`t`ttext lua `"" + (UI-Lua $text) + "`"" }
  return "`t`ttext `"$text`""
}
function UI-Label([int]$x, [int]$y, [int]$w, [int]$h, [string]$text, [string]$style = 'label', [string]$align = 'left center', [string]$extra = '', [string]$enabled = '') {
  $l = @("`tlabel", "`t{", "`t`tarea $x $y $w $h")
  if ($enabled -ne '') { $l += "`t`tenabled `"$(UI-Lua $enabled)`"" }
  $l += @((UI-TextProps $text), "`t`ttext style `"$style`"", "`t`talign $align")
  if ($extra -ne '') { $l += $extra }
  $l += "`t}"
  return UI-Join $l
}
function UI-Fill([int]$x, [int]$y, [int]$w, [int]$h, [string]$rgba, [string]$enabled = '') {
  $l = @("`tlabel", "`t{", "`t`tarea $x $y $w $h")
  if ($enabled -ne '') { $l += "`t`tenabled `"$(UI-Lua $enabled)`"" }
  $l += @("`t`tfill $rgba", "`t}")
  return UI-Join $l
}
# a dark translucent panel with a thin bronze edge (PST's frames are rust/bronze coloured)
function UI-Box([int]$x, [int]$y, [int]$w, [int]$h, [string]$fill = '0 0 0 150', [string]$edge = '122 82 52 255', [string]$enabled = '') {
  $e = 2
  return UI-Join @(
    (UI-Fill $x $y $w $h $fill $enabled),
    (UI-Fill $x $y $w $e $edge $enabled), (UI-Fill $x ($y + $h - $e) $w $e $edge $enabled),
    (UI-Fill $x $y $e $h $edge $enabled), (UI-Fill ($x + $w - $e) $y $e $h $edge $enabled))
}
# structural check of a Lua snippet (block openers vs. 'end'/'until'), so a typo in a handwritten action fails the build instead of the game
function UI-CheckLua([string]$lua, [string]$where) {
  $s = [regex]::Replace($lua, '--[^\r\n]*', '')
  $s = [regex]::Replace($s, "'(?:[^'\\\r\n]|\\.)*'", "''")
  $s = [regex]::Replace($s, '"(?:[^"\\\r\n]|\\.)*"', '""')
  $open = ([regex]::Matches($s, '\b(function|if|do|repeat)\b')).Count
  $close = ([regex]::Matches($s, '\b(end|until)\b')).Count
  if ($open -ne $close) { throw "Lua in $where is unbalanced (openers $open, closers $close):`r`n$lua" }
  $p = ([regex]::Matches($s, '\(')).Count - ([regex]::Matches($s, '\)')).Count
  if ($p -ne 0) { throw "Lua in $where has unbalanced parentheses ($p):`r`n$lua" }
}
function UI-ActionLines([string]$action, [string]$kw = 'action', [int]$tabs = 2) {
  UI-CheckLua $action $kw
  $t = "`t" * $tabs
  $l = @("$t$kw", "$t`"")
  foreach ($a in ($action -split "`r?`n")) { if ($a.Trim() -ne '') { $l += "$t`t$a" } }
  $l += "$t`""
  return $l
}
# a PST pill button. art: widebutt (3.1:1, 170x54 like PST's own), shrtbutt (3.7:1, short wide ones), normbutt (2.4:1)
function UI-Btn([int]$x, [int]$y, [int]$w, [int]$h, [string]$text, [string]$action, [string]$art = 'widebutt', [string]$on = '', [string]$clickable = '', [string]$enabled = '', [string]$tooltip = '') {
  $l = @("`tbutton", "`t{", "`t`tarea $x $y $w $h", "`t`tbam $art", "`t`tsequence 0", (UI-TextProps $text), "`t`ttext style `"button`"")
  if ($on -ne '') { $l += "`t`ton $on" }
  if ($clickable -ne '') { $l += "`t`tclickable lua `"$(UI-Lua $clickable)`"" }
  if ($enabled -ne '') { $l += "`t`tenabled `"$(UI-Lua $enabled)`"" }
  if ($tooltip -ne '') { $l += "`t`ttooltip lua `"$(UI-Lua $tooltip)`"" }
  $l += (UI-ActionLines $action)
  $l += "`t}"
  return UI-Join $l
}
# a gem toggle: the gem is a label (frame from a Lua expression: 0 off / 2 on), a transparent button on top handles the click
function UI-Gem([int]$x, [int]$y, [int]$size, [string]$frameExpr, [string]$action, [string]$tooltip = '', [string]$enabled = '') {
  $l = @("`tlabel", "`t{", "`t`tarea $x $y $size $size", "`t`tbam checkbut", "`t`tframe lua `"$(UI-Lua $frameExpr)`"")
  if ($enabled -ne '') { $l += "`t`tenabled `"$(UI-Lua $enabled)`"" }
  $l += "`t}"
  $b = @("`tbutton", "`t{", "`t`tarea $x $y $size $size")
  if ($enabled -ne '') { $b += "`t`tenabled `"$(UI-Lua $enabled)`"" }
  if ($tooltip -ne '') { $b += "`t`ttooltip lua `"$(UI-Lua $tooltip)`"" }
  $b += (UI-ActionLines $action)
  $b += "`t}"
  return UI-Join @((UI-Join $l), (UI-Join $b))
}
# a single-line text field on a dark box
function UI-Edit([int]$x, [int]$y, [int]$w, [int]$h, [string]$name, [string]$var, [int]$maxChars = 0, [string]$enabled = '', [string]$action = '', [string]$align = 'center center') {
  $e = @("`tedit", "`t{", "`t`tname `"$name`"")
  if ($enabled -ne '') { $e += "`t`tenabled `"$(UI-Lua $enabled)`"" }
  $e += @("`t`tarea $x $y $w $h", "`t`tvar $var", "`t`ttext style `"edit`"", "`t`ttext align $align", "`t`tmaxlines 1")
  if ($maxChars -gt 0) { $e += "`t`tmaxchars $maxChars" }
  if ($action -ne '') { $e += (UI-ActionLines $action) }
  $e += "`t}"
  return UI-Join @((UI-Box ($x - 6) ($y - 4) ($w + 12) ($h + 8) '0 0 0 190' '122 82 52 255' $enabled), (UI-Join $e))
}
function UI-OnOpenClose([string]$onOpen, [string]$onClose) {
  $l = @()
  if ($onOpen -ne '') { $l += (UI-ActionLines $onOpen 'onOpen' 1) }
  if ($onClose -ne '') { $l += (UI-ActionLines $onClose 'onClose' 1) }
  return UI-Join $l
}
# small dialog on PST's wide popup frame (like PST's Quit / info popups). emblem: POPUPIMG sequence 1 (the Lady, info) or 2 (the serpent, question)
function UI-DialogSmall([string]$name, [int]$emblem, [string[]]$body, [string[]]$buttons, [string]$onOpen = '', [string]$onClose = '') {
  $img = if ($emblem -eq 2) { 'area 93 96 186 186' } else { 'area 81 65 204 220' }
  $l = @("menu", "{", "`tname '$name'", "`talign center center", "`tmodal", "`tpopupSound 1")
  $oc = UI-OnOpenClose $onOpen $onClose; if ($oc -ne '') { $l += $oc }
  $l += @("`tlabel", "`t{", "`t`tarea 0 0 917 393", "`t`tmosaic POPUP2", "`t}")
  $l += @("`tlabel", "`t{", "`t`t$img", "`t`tbam `"POPUPIMG`"", "`t`tsequence $emblem", "`t}")
  $l += $body
  $l += $buttons
  $l += @("`tlabel", "`t{", "`t`tarea 0 0 1 1", "`t`tenabled `"mpPilotTick()`"", "`t}")
  $l += "}"
  return UI-Join $l
}
# small dialog buttons sit where PST puts them: y 320, 170x54 (right = x 706, middle = x 522, left = x 338)
$script:SBX = @{ left = 338; mid = 522; right = 706 }
function UI-SmallBtn([string]$pos, [string]$text, [string]$action, [string]$on = '', [string]$clickable = '', [string]$enabled = '') {
  return UI-Btn $script:SBX[$pos] 320 170 54 $text $action 'widebutt' $on $clickable $enabled
}
# the text area of a small dialog: x 336..876
function UI-SmallText([int]$y, [int]$h, [string]$text, [string]$style = 'label_parchment', [string]$align = 'center center') {
  return UI-Label 336 $y 540 $h $text $style $align
}
# form dialog on PST's tall popup frame; the content panel is x 285..705, y 135..475, title in the header bar, buttons y 506
function UI-DialogForm([string]$name, [string]$title, [string[]]$body, [string[]]$buttons, [string]$onOpen = '', [string]$onClose = '') {
  $l = @("menu", "{", "`tname '$name'", "`talign center center", "`tmodal", "`tpopupSound 1")
  $oc = UI-OnOpenClose $onOpen $onClose; if ($oc -ne '') { $l += $oc }
  $l += @("`tlabel", "`t{", "`t`tarea 0 0 750 580", "`t`tmosaic popup1", "`t}")
  $l += (UI-Label 283 82 310 40 $title 'title' 'center center')
  $l += $body
  $l += $buttons
  $l += @("`tlabel", "`t{", "`t`tarea 0 0 1 1", "`t`tenabled `"mpPilotTick()`"", "`t}")
  $l += "}"
  return UI-Join $l
}
function UI-FormBtn([string]$pos, [string]$text, [string]$action, [string]$on = '', [string]$clickable = '', [string]$enabled = '') {
  $x = if ($pos -eq 'left') { 392 } else { 556 }
  return UI-Btn $x 506 150 54 $text $action 'normbutt' $on $clickable $enabled
}
# a full page on PST's Load-screen frame (menu space 1024x768; the frame itself is 1366 wide, so it starts at -171)
function UI-Page([string]$name, [string]$title, [string[]]$body, [string]$onOpen = '', [string]$onClose = '') {
  $l = @("menu", "{", "`tname '$name'", "`talign center center", "`tsize 1024 768", "`tignoreEsc")
  $oc = UI-OnOpenClose $onOpen $onClose; if ($oc -ne '') { $l += $oc }
  $l += @("`tlabel", "`t{", "`t`tarea -171 0 1366 768", "`t`tmosaic LOADBG", "`t}")
  if ($title -ne '') { $l += (UI-Label 273 20 400 34 $title 'title' 'center center' "`t`ttext font `"exocet`"`r`n`t`ttext shadow 1") }
  $l += $body
  $l += @("`tlabel", "`t{", "`t`tarea 0 0 1 1", "`t`tenabled `"mpPilotTick()`"", "`t}")
  $l += "}"
  return UI-Join $l
}
# footer button x positions on a page (PST's Load screen puts 170x54 buttons at y 684)
$script:FB = @(42, 234, 426, 618, 812)

$script:mpUiMenus = [ordered]@{}
function Add-UiMenu([string]$name, [string]$text) { $script:mpUiMenus[$name] = $text }
function UI-Raw([string]$s) { return ($s -replace "`r?`n", $script:NL).TrimEnd() }
# every Lua expression embedded in a menu property ("text lua", "clickable lua", "enabled", "frame lua", "tooltip lua") must be balanced too
function UI-CheckMenuProps([string]$menuText, [string]$name) {
  foreach ($m in [regex]::Matches($menuText, '(?m)^\s*(?:text lua|clickable lua|enabled|frame lua|tooltip lua|opacity lua|bitmap lua)\s+["''](.*)["'']\s*$')) {
    $e = $m.Groups[1].Value
    $p = ([regex]::Matches($e, '\(')).Count - ([regex]::Matches($e, '\)')).Count
    $b = ([regex]::Matches($e, '\[')).Count - ([regex]::Matches($e, '\]')).Count
    if ($p -ne 0 -or $b -ne 0) { throw "menu ${name}: unbalanced brackets in property: $($m.Value.Trim())" }
  }
}

# ---------------------------------------------------------------------------------------------------------------------------------------------
# Lua helpers for the screens (the multiplayer logic itself is lua\mp_logic.lua)
$script:mpUiLua = (UI-Raw @'
`
-- Passenger Co-Op: helpers for the PST-native multiplayer screens
function mpCheckFrame(on)
	if on then return 2 end
	return 0
end
function mpReadyFrame(slot)
	if mpaCharacters[slot]['ready'] == true then return 2 end
	return 0
end
-- a party slot is shown only when the save put a character there (PST has no character creation in the lobby)
function mpSlotUsed(slot)
	return mpaCharacters[slot]['name'] ~= ''
end
-- text with the blanks at both ends cut off (also accepts numbers and nil)
function mpTrim(s)
	s = string.gsub(tostring(s or ""), "^%s+", "")
	s = string.gsub(s, "%s+$", "")
	return s
end
-- engine index (into mp_sessions) of the game picked in the join list; nil when nothing is picked
function mpPickedIndex()
	local row = mp_shownSessions[selectedMp]
	if row == nil then return nil end
	return row['actualIndex']
end
-- keep the picked game selected across a refresh of the list
function mpRememberPicked()
	local index = mpPickedIndex()
	if index ~= nil then selectedIndex = mp_sessions[index]['sessionIDString'] end
end
-- connect to the picked game (password '' when it has none)
function mpJoinPicked(password)
	local index = mpPickedIndex()
	if index == nil then return end
	mp_sessions[index]['password'] = password
	Infinity_JoinMultiplayerGame(index)
end
-- a player name exists: ask for the password if the game wants one, otherwise close the join screens and connect
function mpJoinOrAskPassword(screensToClose)
	local index = mpPickedIndex()
	if index == nil then return end
	Infinity_GetPasswordRequired(index)
	if passwordReq ~= 0 then
		Infinity_PushMenu('CONNECTION_PASSWORD')
		return
	end
	for closed = 1, screensToClose do Infinity_PopMenu() end
	mpJoinPicked(passwordMp)
end
function mpJoinButtonClick()
	if mpPickedIndex() == nil then return end
	if mpTrim(connectionPlayerNameEdit) == '' then
		Infinity_PushMenu('CONNECTION_NAME')
	else
		mpJoinOrAskPassword(2)
	end
end
function mpNameDialogDone()
	local name = mpTrim(connectionNameNameEdit)
	if name == '' then return end
	connectionPlayerNameEdit = name
	Infinity_PopMenu()
	mpJoinOrAskPassword(2)
end
function mpPasswordDialogDone()
	local word = mpTrim(connectionPasswordPasswordEdit)
	if word == '' then return end
	Infinity_PopMenu()
	mpJoinPicked(word)
end
-- the password dialog starts with the password last used for a game of that name
function mpPasswordDialogOpen()
	local index = mpPickedIndex()
	connectionPasswordPasswordEdit = ''
	if index ~= nil and mp_sessions[index]['name'] == Infinity_GetINIString('Multiplayer', 'Session Name', '') then
		local remembered = Infinity_GetINIString('Multiplayer', 'Session Password', '')
		connectionPasswordPasswordEdit = remembered
	end
	Infinity_FocusTextEdit('connectionPasswordPasswordEditArea')
end
-- Create Game dialog: tidy the three fields, then ask new game or saved game
function mpCreateGameDone()
	connectionPlayerNameEdit = mpTrim(connectionPlayerNameEdit)
	connectionSessionNameEdit = mpTrim(connectionSessionNameEdit)
	if connectionPasswordProtected == 1 then
		connectionSessionPasswordEdit = mpTrim(connectionSessionPasswordEdit)
	else
		connectionSessionPasswordEdit = ''
	end
	Infinity_PushMenu('CONNECTION_NEWORSAVED')
end
-- the dialogs are closed: this PC hosts (local network games), then the engine opens the new game or load game flow
function mpHandOver(newGame, difficulty)
	if connectionLocalNetworkGame == 1 then
		connectionIsHosting = true
		chooseNetworkProtocol(2)
	end
	if newGame then
		if difficulty ~= nil then mulitplayerPreexistingDifficulty = difficulty end
		connectionScreen:OnNewGameButtonClick()
	else
		connectionScreen:OnLoadGameButtonClick()
	end
end
-- Change Player: give the selected character to the selected player
function mpPickPlayerApply()
	local chosen = getActivePlayerIndex(currentMultiplayerSelectPlayer)
	local character = mpaCharacters[selectedCharacter]
	if character['ready'] == true and character['player'] ~= chosen then
		multiplayerScreen:OnReadyButtonClick(selectedCharacter - 1)
	end
	broadcastCharacterControlChange(selectedCharacter, chosen)
	multiplayerScreen:OnPlayerSelection(chosen - 1)
	Infinity_PopMenu()
end
-- Rules dialog: pass the rows the host changed to the engine and to the other players
function mpPermissionsApply()
	local who = multiplayerInPermissionForPlayer
	for number = #multiplayerPermissions, 1, -1 do
		local row = multiplayerPermissions[number]
		if row[3] ~= row[4] then
			broadcastPermissionChange(who, number, row[3])
			multiplayerScreen:OnPermissionButtonClick(who - 1, row[5])
		end
	end
	multiplayerInPermission = false
	multiplayerScreen:OnDoneButtonClick()
	Infinity_PopMenu()
end
-- Rules dialog opens: take the engine's flags for the chosen player
function mpPermissionsLoad()
	local flags = multiplayer.player[multiplayerInPermissionForPlayer].permissions
	for number = 1, #multiplayerPermissions do
		local row = multiplayerPermissions[number]
		local granted = (flags[row[5]] == true)
		row[3] = granted
		row[4] = granted
	end
end
-- Game Options dialog: pass the changed rules on
function mpOptionsApply()
	local join, reform = multiplayerGameOptions[1], multiplayerGameOptions[2]
	if join[3] ~= join[4] then
		broadcastOptionChange(1, join[3])
		multiplayerScreen:ToggleListenToJoin()
	end
	if reform[3] ~= reform[4] then
		broadcastOptionChange(2, reform[3])
		multiplayerScreen:ToggleAllowReformParty()
	end
	if mpAutoAssignEdit ~= mpAutoAssign then mpAutoSaveAssign(mpAutoAssignEdit) end
	Infinity_PopMenu()
end
function mpOptionsOpen()
	mpAutoLoadSettings()
	mpAutoAssignEdit = mpAutoAssign
	local current = {multiplayer.listentojoin, multiplayer.allowreformparty}
	for number = 1, 2 do
		multiplayerGameOptions[number][3] = current[number]
		multiplayerGameOptions[number][4] = current[number]
	end
end
-- Double click on an inventory slot. In a multiplayer game the click that lifts an item and puts it back travels over the network, so for a
-- moment the slot holds no item. PST's own handler then asks the engine to open a container without a name, which crashed the host. Wait for
-- the item instead, as PST already does for ground slots.
function mpSlotHasItem(slotName)
	local character = characters ~= nil and characters[id] or nil
	if character == nil or character.equipment == nil then return false end
	local slot = character.equipment[slotName]
	if slot == nil or slot.item == nil then return false end
	return slot.item.res ~= nil and slot.item.res ~= ''
end
if slotDoubleClick ~= nil and slotDoubleClick ~= mpSlotDoubleClick then
	mpPlainSlotDoubleClick = slotDoubleClick
	function mpSlotDoubleClick(slotName, force)
		local ground = string.sub(slotName, 1, 6) == 'ground'
		if (force ~= nil or not ground) and not mpSlotHasItem(slotName) then
			if force == nil then doubleClickEventScheduled = slotName end
			return
		end
		return mpPlainSlotDoubleClick(slotName, force)
	end
	slotDoubleClick = mpSlotDoubleClick
end
-- The start screen's buttons (START_MAIN) land on top of a dialog the engine pushes while it returns to the start screen (e.g. "The
-- multiplayer session has been terminated."). Two defences, because it is not known which dialog the engine uses: START_MAIN hides while one
-- of these is on the menu stack (mpStartMenuVisible), and when START_MAIN opens, any such dialog already on the stack is popped and pushed
-- again so that it ends up on top (mpStartOnOpen). mpStartLast is shown in a small line on the start screen to say what was found.
mpStartBlockers = {'CONNECTION_ERROR', 'POPUP_INFO', 'POPUP_TWOBUTTON', 'POPUP_THREEBUTTON', 'POPUP_REQUESTER', 'LuaMessageBox',
	'MP_ERRORONE', 'MP_ERRORTWO', 'CONNECTION_WAITING_FOR_SERVER', 'CONNECTION_WAITING_FOR_PROVIDER', 'CONNECTION_JOINING'}
mpStartLast = 'start screen: not opened yet'
function mpStartBlocked()
	local names = {}
	for i = 1, #mpStartBlockers do
		local ok, on = pcall(Infinity_IsMenuOnStack, mpStartBlockers[i])
		if ok and (on == true or on == 1) then names[#names + 1] = mpStartBlockers[i] end
	end
	return names
end
function mpStartMenuVisible()
	local ok, names = pcall(mpStartBlocked)
	if not ok then return true end
	return #names == 0
end
function mpStartOnOpen()
	local ok, names = pcall(mpStartBlocked)
	if not ok then mpStartLast = 'start screen: stack check failed: '..tostring(names); return end
	if #names == 0 then
		mpStartLast = 'start screen opened, no dialog on the stack'
		return
	end
	mpStartLast = 'start screen opened, dialog(s) on the stack: '..table.concat(names, ',')..' (pushed again on top)'
	for i = 1, #names do
		pcall(Infinity_PopMenu, names[i])
		pcall(Infinity_PushMenu, names[i])
	end
end
-- Chat key: Enter opens the chat bar (when no dialogue or confirmation owns Enter) and focuses the line; the next Enter sends what is there and
-- closes the bar (on an empty line it just closes it).
mpChatOpenedFrame = -1000
mpChatClosedFrame = -1000
function mpChatHotkeyEnabled()
	if not e:IsMultiplayer() then return false end
	local ok1, dlg = pcall(Infinity_IsMenuOnStack, 'worldPlayerDialogChoicesList')
	local ok2, msg = pcall(Infinity_IsMenuOnStack, 'WORLD_BOTTOM_MESSAGE')
	if ok1 and (dlg == true or dlg == 1) then return false end
	if ok2 and (msg == true or msg == 1) then return false end
	return true
end
-- Players button cue (world HUD): the button pulses when somebody has joined and no character is theirs yet (host: open Players and assign
-- one, or just open it and the hand-out runs; Player 2: waiting for the host).
function mpPlayersCue()
	if not e:IsMultiplayer() then return false end
	if mpaPlayers == nil or mpaCharacters == nil then return false end
	if e:IsHosting() then
		for p = 2, #mpaPlayers do
			if mpaPlayers[p]['name'] ~= '' and not mpAutoControls(p) then return true end
		end
		return false
	end
	local me = multiplayerLocalPlayerID
	return me ~= nil and mpaPlayers[me] ~= nil and mpaPlayers[me]['name'] ~= '' and not mpAutoControls(me)
end
function mpPlayersCueOpacity()
	if not mpPlayersCue() then return 0 end
	return 150 + 105 * math.sin(Infinity_GetFrameCounter() / 10)
end
function mpPlayersTooltip()
	local t = 'Players, permissions, kick and character assignment (multiplayer).'
	if mpPlayersCue() then
		if e:IsHosting() then
			t = 'A player has joined without a character. Open this to hand one over.'
		else
			t = 'You have no character yet: the host hands you one.'
		end
	end
	return t..' Last chat bark: '..tostring(mpBarkStatus)
end
function mpChatEnterKey()
	local f = Infinity_GetFrameCounter()
	if showMpChat == 0 then
		-- the Enter that has just closed the bar must not open it again
		if f - mpChatClosedFrame < 10 then return end
		showMpChat = 1
		chatViewed = 1
		mpChatboxScrollToBottom = 1
		mpChatOpenedFrame = f
	end
	Infinity_FocusTextEdit('mpChatEdit')
end
function mpChatSendAndClose()
	local f = Infinity_GetFrameCounter()
	local hasText = string.find(mpChatEditOverlay or '', '%S') ~= nil
	-- the Enter that opened the bar a moment ago can arrive on the empty line too
	if not hasText and f - mpChatOpenedFrame < 15 then return end
	if hasText then
		Infinity_SendChatMessage(mpChatEditOverlay, false); pcall(mpOnOwnChat, mpChatEditOverlay)
		mpChatboxScrollToBottom = 1
	end
	mpChatEditOverlay = ''
	resizeMpEditBox()
	showMpChat = 0
	Infinity_FocusTextEdit('')
	mpChatClosedFrame = f
end
function mpPlayerShown(p)
	return mpaPlayers[p]['name'] ~= ''
end
function mpHostRow(p)
	return multiplayerLocalPlayerID == 1 and p ~= 1 and mpaPlayers[p]['name'] ~= ''
end
function mpPermToggle(i)
	if multiplayerLocalPlayerID == 1 then
		multiplayerPermissions[i][3] = not multiplayerPermissions[i][3]
	end
end
-- Seamless joining. The host hands each joining player the next free party member, and every window readies the characters its own
-- player controls, so the only click left in the pre-game lobby is the host's Start Game. The lobby's Change Player and ready gems still
-- work for anything the host wants done differently. mpAutoAssign (host's Game Options has a switch) and mpAutoReady turn the two parts off.
mpAutoAssign = true
mpAutoReady = true
mpAutoStatus = 'auto: waiting'
mpAutoLoaded = false
mpAutoSeen = {}          -- player index -> frame the player was first seen in this lobby (lets the join settle before acting)
mpAutoDone = {}          -- player index -> true once that player has been handled
mpAutoReadySeen = {}     -- "slot:player" -> frame a character of mine was first seen unready
mpAutoReadyDone = {}     -- "slot:player" -> true once the ready click went out or the character has been ready for a while
mpAutoTrueSince = {}     -- "slot:player" -> frame the character was first seen ready
mpAutoLast = 0
mpAutoAssignEdit = true  -- the Game Options gem
function mpAutoLoadSettings()
	if mpAutoLoaded then return end
	mpAutoLoaded = true
	local ok, v = pcall(Infinity_GetINIString, 'Multiplayer', 'Auto Assign', '1')
	if ok and v == '0' then mpAutoAssign = false end
end
function mpAutoSaveAssign(on)
	mpAutoAssign = on
	local v = '0'
	if on then v = '1' end
	pcall(Infinity_SetINIValue, 'Multiplayer', 'Auto Assign', v)
end
function mpAutoReset()
	mpAutoSeen = {}
	mpAutoDone = {}
	mpAutoReadySeen = {}
	mpAutoReadyDone = {}
	mpAutoTrueSince = {}
	mpAutoLast = 0
	mpAutoStatus = 'auto: waiting'
end
function mpAutoControls(p)
	for c = 1, #mpaCharacters do
		if mpaCharacters[c]['name'] ~= '' and mpaCharacters[c]['player'] == p then return true end
	end
	return false
end
-- the same sequence the Change Player dialog runs when its Done is pressed
function mpAutoAssignTo(c, p)
	multiplayerScreen:SetModifiedCharacterSlot(c - 1)
	currentMultiplayerSelectPlayer = p
	if (not multiplayerFromInGame) and mpaCharacters[c]['ready'] == true and mpaCharacters[c]['player'] ~= p then
		multiplayerScreen:OnReadyButtonClick(c - 1)
	end
	broadcastCharacterControlChange(c, p)
	multiplayerScreen:OnPlayerSelection(p - 1)
end
-- called every frame from mpLobbyActive(); acts at most every 20 frames
function mpAutoTick()
	if multiplayerScreen == nil then return end
	local st = multiplayerScreen:GetEngineState()
	if st ~= 1 and st ~= 2 then return end
	local f = Infinity_GetFrameCounter()
	if f >= mpAutoLast and f - mpAutoLast < 20 then return end
	mpAutoLast = f
	mpAutoLoadSettings()
	if mpAutoAssign and multiplayerLocalPlayerID == 1 then
		for p = 2, #mpaPlayers do
			if mpaPlayers[p]['name'] ~= '' then
				if mpAutoSeen[p] == nil then mpAutoSeen[p] = f end
				if (not mpAutoDone[p]) and f - mpAutoSeen[p] >= 60 then
					mpAutoDone[p] = true
					if not mpAutoControls(p) then
						local pick = nil
						for c = 2, #mpaCharacters do
							if mpaCharacters[c]['name'] ~= '' and mpaCharacters[c]['player'] == 1 then pick = c; break end
						end
						if pick ~= nil then
							mpAutoAssignTo(pick, p)
							mpAutoStatus = 'auto: gave '..tostring(mpaCharacters[pick]['name'])..' to player '..p
						else
							mpAutoStatus = 'auto: no free character for player '..p
						end
					end
				end
			else
				mpAutoSeen[p] = nil
				mpAutoDone[p] = nil
			end
		end
	end
	if mpAutoReady and st == 1 then
		for c = 1, #mpaCharacters do
			local ch = mpaCharacters[c]
			if ch['name'] ~= '' and ch['player'] == multiplayerLocalPlayerID then
				local key = c..':'..ch['player']
				if ch['ready'] == true then
					-- ready for a while: the player (or an earlier click) has settled it, so a later manual un-ready is respected.
					-- A short-lived "ready" right after an assignment is the old owner's state arriving late, and does not count.
					mpAutoReadySeen[key] = nil
					if mpAutoTrueSince[key] == nil then mpAutoTrueSince[key] = f end
					if f - mpAutoTrueSince[key] >= 60 then mpAutoReadyDone[key] = true end
				elseif not mpAutoReadyDone[key] then
					mpAutoTrueSince[key] = nil
					if mpAutoReadySeen[key] == nil then mpAutoReadySeen[key] = f end
					if f - mpAutoReadySeen[key] >= 40 then
						mpAutoReadyDone[key] = true
						mpReadyClick(c)
						mpAutoStatus = 'auto: readied '..tostring(ch['name'])
					end
				end
			end
		end
	end
end
`
'@)

# ---------------------------------------------------------------------------------------------------------------------------------------------
# LOBBY. MULTIPLAYER (the menu the engine opens) only draws the frame; MP_LOBBY, pushed on top of it, draws and handles everything,
# because in PST:EE only the top-most menu receives clicks.
Add-UiMenu 'MULTIPLAYER' (UI-Join @(
  "menu", "{", "`tname 'MULTIPLAYER'", "`talign center center", "`tsize 1024 768", "`tignoreesc",
  "`tonOpen", "`t`"",
  "`t`texistingDifficulty = Infinity_GetOption(12, 8) + 1;",
  "`t`tmultiplayerFromInGame = multiplayerScreen:GetEngineState() == 2",
  "`t`tmpLobbyOpen = true",
  "`t`tmpUnstickFrame = nil",
  "`t`tmpChatMenuOpen = false",
  "`t`tmpAutoReset()",
  "`t`tInfinity_PushMenu('MP_LOBBY')",
  "`t`"",
  "`tonClose `"mpLobbyOpen = false; mpChatMenuOpen = false; Infinity_PopMenu('MP_LOBBY')`"",
  "`tlabel", "`t{", "`t`tarea -171 0 1366 768", "`t`tmosaic LOADBG", "`t}",
  "}"))

$lob = New-Object System.Collections.Generic.List[string]
$lob.Add((UI-Label 273 20 400 34 "=(multiplayerFromInGame and 'Party' or 'Multiplayer')" 'title' 'center center' "`t`ttext font `"exocet`"`r`n`t`ttext shadow 1"))
# party panel: only the characters that exist in the save (an empty slot, or creating/editing a character, means nothing in PST: the party comes from the save)
$lob.Add((UI-Box 44 90 626 566 '0 0 0 120'))
$lob.Add((UI-Label 56 94 200 22 "=getUiString('CHARACTER_LABEL')" 'label' 'left center'))
for ($r = 1; $r -le 6; $r++) {
  $y = 118 + ($r - 1) * 89
  $used = "mpSlotUsed($r)"
  $shade = if ($r % 2 -eq 1) { '46 30 22 140' } else { '22 18 16 140' }
  $lob.Add((UI-Fill 50 $y 614 85 $shade $used))
  $lob.Add((UI-Box 56 ($y + 3) 62 79 '0 0 0 200' '122 82 52 255' $used))
  $lob.Add((UI-Join @("`tlabel", "`t{", "`t`tarea 58 $($y + 5) 58 75", "`t`tenabled `"$used`"", "`t`tbitmap lua 'mpaCharacters[$r][`"portrait`"]'", "`t`tsequence 1", "`t`talign center center", "`t}")))
  $lob.Add((UI-Label 126 ($y + 6) 250 52 "=getMultiplayerCharacterName($r, true, true)" 'label' 'left top' '' $used))
  $lob.Add((UI-Label 126 ($y + 58) 250 22 "=getMultiplayerPlayerName(mpaCharacters[$r]['player'], false, true)" 'label' 'left center' '' $used))
  $lob.Add((UI-Btn 388 ($y + 26) 150 34 "=getUiString('MULTIPLAYER_CHANGE_PLAYER_BUTTON')" "mpChangePlayerClick($r)" 'shrtbutt' '' '' "$used and multiplayerLocalPlayerID == 1 and $r ~= 1"))
  $lob.Add((UI-Gem 566 ($y + 8) 44 "mpReadyFrame($r)" "mpReadyClick($r)" "getMultiplayerReadyTooltip($r)" "$used and not multiplayerFromInGame"))
  $lob.Add((UI-Label 540 ($y + 56) 116 22 "=getMultiplayerCharacterReadyText($r)" 'label' 'center center' '' "$used and not multiplayerFromInGame"))
}
# players panel
$lob.Add((UI-Box 684 90 316 390 '0 0 0 120'))
$lob.Add((UI-Label 696 94 292 24 "=getUiString('PLAYERS_LABEL')" 'label' 'left center'))
for ($p = 1; $p -le 6; $p++) {
  $y = 124 + ($p - 1) * 58
  $lob.Add((UI-Fill 690 $y 304 54 $(if ($p % 2 -eq 1) { '46 30 22 140' } else { '22 18 16 140' }) "mpPlayerShown($p)"))
  $lob.Add((UI-Label 698 $y 152 54 "=getMultiplayerPlayerName($p, true, true)" 'label' 'left center' '' "mpPlayerShown($p)"))
  $lob.Add((UI-Btn 854 ($y + 10) 64 34 "='Kick'" "mpKickClick($p)" 'shrtbutt' '' '' "mpHostRow($p)" "getUiString('MULTIPALYER_KICK_TOOLTIP')"))
  $lob.Add((UI-Btn 924 ($y + 10) 64 34 "=getUiString('RULES_LABEL')" "mpPermissionsClick($p)" 'shrtbutt' '' '' "mpHostRow($p)" "getUiString('MULTIPALYER_PERMISSION_TOOLTIP')"))
}
# chat + footer
$lob.Add((UI-Btn $script:FB[3] 684 170 54 "=getUiString('MULTIPLAYER_CHAT_LABEL')" 'mpOpenChat()'))
$lob.Add((UI-Btn $script:FB[0] 684 170 54 'LOGOUT_BUTTON' 'mpLeaveClick()'))
$lob.Add((UI-Btn $script:FB[1] 684 170 54 'MULTIPLAYER_GAME_OPTIONS_BUTTON' 'mpGameOptionsClick()' 'widebutt' '' '' 'multiplayerLocalPlayerID == 1'))
$lob.Add((UI-Btn $script:FB[4] 684 170 54 'START_GAME_BUTTON' 'mpStartClick()' 'widebutt' '' 'multiplayer.donebuttonclickable' 'not multiplayerFromInGame' 'getStartGameButtonTooltip()'))
$lob.Add((UI-Btn $script:FB[4] 684 170 54 'DONE_BUTTON' 'mpStartClick()' 'widebutt' 'escape' 'multiplayer.donebuttonclickable' 'multiplayerFromInGame' 'getStartGameButtonTooltip()'))
$lob.Add((UI-Join @("`tlabel", "`t{", "`t`tarea 410 686 204 50", "`t`ttext lua `"mpDebugText()`"", "`t`ttext style `"label`"", "`t`ttext point 9", "`t`ttext align left top", "`t`tignoreEvents", "`t}")))
Add-UiMenu 'MP_LOBBY' (UI-Join @("menu", "{", "`tname 'MP_LOBBY'", "`talign center center", "`tsize 1024 768", "`tignoreEsc", "`tenabled `"mpLobbyActive()`"", (UI-Join $lob.ToArray()), "}"))

# ---------------------------------------------------------------------------------------------------------------------------------------------
# JOIN PAGE (CONNECTION): the list of games found on the network + direct connection
$cn = New-Object System.Collections.Generic.List[string]
$cn.Add((UI-Label 273 54 400 18 '=mpPilotLine()' 'label' 'center center' "`t`ttext point 9"))
$cn.Add((UI-Label 60 90 200 28 "=getUiString('PLAYER_NAME_LABEL')" 'label' 'left center'))
$cn.Add((UI-Edit 262 92 250 24 'ConnectionPlayerNameEditArea' 'connectionPlayerNameEdit' 32 '' '' 'left center'))
$cn.Add((UI-Gem 560 88 34 'mpCheckFrame(connectionFilterNoPasswords == 1)' "connectionFilterNoPasswords = 1 - connectionFilterNoPasswords`r`nconnectionBuildGameList()" "getUiString('CONNECTION_NO_PASSWORDS_TOOLTIP')"))
$cn.Add((UI-Label 600 88 150 34 'CONNECTION_NOT_PASSWORD_PROTECTED_LABEL' 'label' 'left center'))
$cn.Add((UI-Gem 770 88 34 'mpCheckFrame(connectionFilterNoFullGames == 1)' "connectionFilterNoFullGames = 1 - connectionFilterNoFullGames`r`nconnectionBuildGameList()" "getUiString('CONNECTION_NO_FULL_GAMES_TOOLTIP')"))
$cn.Add((UI-Label 810 88 170 34 'CONNECTION_NOT_FULL_LABEL' 'label' 'left center'))
$cn.Add((UI-Box 44 132 936 28 '60 38 26 200'))
$cn.Add((UI-Label 60 134 480 24 "=getUiString('GAME_NAME_LABEL')" 'label' 'left center'))
$cn.Add((UI-Label 664 134 140 24 "=getUiString('PASSWORD_LABEL')" 'label' 'left center'))
$cn.Add((UI-Label 812 134 120 24 "=getUiString('PLAYERS_LABEL')" 'label' 'left center'))
$cn.Add((UI-Box 44 160 936 506 '0 0 0 130'))
$cn.Add((UI-Raw @'
	list -- sessions found on the network
	{
		column
		{
			width 100
			label
			{
				area 0 0 924 36
				enabled "selectedMp == rowNumber"
				fill 120 78 40 150
			}
			label
			{
				area 16 0 590 36
				text lua "connectionGetGameName(rowNumber)"
				text style "list"
				align left center
			}
			label
			{
				area 614 0 140 36
				text lua "gameHasPassword(rowNumber)"
				text style "list"
				align left center
			}
			label
			{
				area 762 0 130 36
				text lua "connectionGetNumPlayers(rowNumber)"
				text style "list"
				align left center
			}
		}

		area 50 164 924 498
		rowheight 38
		table "mp_shownSessions"
		var selectedMp
		scrollbar 'cgscrl1'
		action
		"
			mpRememberPicked()
		"
	}
'@))
$cn.Add((UI-Btn $script:FB[0] 684 170 54 'BACK_BUTTON' "Infinity_PopMenu()`r`nconnectionScreen:OnMainCancelButtonClick()" 'widebutt' 'escape'))
$cn.Add((UI-Btn $script:FB[1] 684 170 54 'CONNECTION_CREATE_NEW_GAME_BUTTON' "Infinity_PushMenu('CONNECTION_CREATE')"))
$cn.Add((UI-Btn $script:FB[2] 684 170 54 'CONNECTION_DIRECT_CONNECTION_BUTTON' 'mpDirectConnectAction()' 'widebutt' '' '' '' "getUiString('CONNECTION_DIRECT_CONNECT_TOOLTIP')"))
$cn.Add((UI-Btn $script:FB[3] 684 170 54 "='Refresh'" "selectedMp = 0`r`nmp_shownSessions = {}`r`nmp_sessions = {}`r`nconnectionScreen:ClearSessions()" 'widebutt' '' '' '' "getUiString('CONNECTION_REFRESH_TOOLTIP')"))
$cn.Add((UI-Btn $script:FB[4] 684 170 54 'JOIN_BUTTON' 'mpJoinButtonClick()' 'widebutt' '' 'joinGameEnabled()'))
Add-UiMenu 'CONNECTION' (UI-Page 'CONNECTION' "=getUiString('JOIN_GAME_TITLE')" $cn.ToArray() (UI-Raw @'
connectionFilterNoPasswords = 0
connectionFilterNoFullGames = 0
connectionIsHosting = false
connectionBuildGameList()
if connectionPlayerNameEdit == '' then
	connectionSetDefaultGameSettings()
end
'@))

# ---------------------------------------------------------------------------------------------------------------------------------------------
# DIRECT CONNECTION: type an address
Add-UiMenu 'CONNECTION_IP' (UI-DialogSmall 'CONNECTION_IP' 1 @(
  (UI-SmallText 70 110 "='You must enter a valid IP address. An IP address consists of four numbers between 0 and 255 separated by periods, e.g. 127.0.0.1'" 'label_parchment' 'left center'),
  (UI-Edit 346 200 510 30 'ConnectionTCPIPEditArea' 'connectionTCPIPEdit' 0 '' '' 'left center')
) @(
  (UI-SmallBtn 'mid' 'CANCEL_BUTTON' "Infinity_PopMenu()`r`nchooseNetworkProtocol(1)" 'escape'),
  (UI-SmallBtn 'right' 'DONE_BUTTON' 'mpJoinIpAction()' 'return' "(connectionTCPIPEdit ~= nil and connectionTCPIPEdit ~= '')")
) "Infinity_FocusTextEdit('ConnectionTCPIPEditArea')")

# CREATE GAME (host): names and password
$createAct = 'mpCreateGameDone()'
Add-UiMenu 'CONNECTION_CREATE' (UI-DialogForm 'CONNECTION_CREATE' 'CREATEGAME_TITLE' @(
  (UI-Label 292 134 400 24 'PLAYER_NAME_LABEL' 'label_parchment' 'left center'),
  (UI-Edit 296 164 396 28 'connectionPlayerNameEditArea' 'connectionPlayerNameEdit' 32 '' '' 'left center'),
  (UI-Label 292 208 400 24 'SESSION_NAME_LABEL' 'label_parchment' 'left center'),
  (UI-Edit 296 238 396 28 'connectionSessionNameEditArea' 'connectionSessionNameEdit' 0 '' '' 'left center'),
  (UI-Gem 292 286 38 'mpCheckFrame(connectionPasswordProtected == 1)' "connectionPasswordProtected = 1 - connectionPasswordProtected`r`nif connectionPasswordProtected == 1 then`r`n`tInfinity_FocusTextEdit('connectionSessionPasswordEditArea')`r`nend" "getUiString('CONNECTION_PASSWORD_PROTECTED_TOOLTIP')"),
  (UI-Label 340 284 350 42 'CONNECTION_PASSWORD_PROTECTED' 'label_parchment' 'left center'),
  (UI-Label 292 338 400 24 'CHOOSE_PASSWORD_LABEL' 'label_parchment' 'left center' '' 'connectionPasswordProtected == 1'),
  (UI-Edit 296 368 396 28 'connectionSessionPasswordEditArea' 'connectionSessionPasswordEdit' 0 'connectionPasswordProtected == 1' '' 'left center')
) @(
  (UI-FormBtn 'left' 'BACK_BUTTON' 'Infinity_PopMenu()' 'escape'),
  (UI-FormBtn 'right' 'CREATEGAME_BUTTON' 'mpCreateGameAction()' '' 'connectionCreateGameClickable()')
) 'connectionSetDefaultGameSettings()')

# NEW OR SAVED GAME
$loadAct = UI-Raw @'
Infinity_PopMenu()
Infinity_PopMenu()
Infinity_PopMenu()
mpHandOver(false)
'@
Add-UiMenu 'CONNECTION_NEWORSAVED' (UI-DialogSmall 'CONNECTION_NEWORSAVED' 2 @(
  (UI-SmallText 78 50 'CONNECTION_NEW_OR_SAVED_GAME_TITLE' 'title' 'center center'),
  (UI-SmallText 140 90 'CONNECTION_SELECT_GAME_TYPE_LABEL')
) @(
  (UI-SmallBtn 'left' 'BACK_BUTTON' 'Infinity_PopMenu()' 'escape'),
  (UI-Btn $script:SBX['mid'] 320 170 54 'NEW_GAME_BUTTON' "Infinity_PushMenu('CHARGEN_DIFFICULTY_MP')" 'widebutt' '' '' '' "getUiString('CONNECTION_NEW_GAME_TOOLTIP')"),
  (UI-Btn $script:SBX['right'] 320 170 54 'LOAD_BUTTON' 'mpLoadSavedAction()' 'widebutt' '' '' '' "getUiString('CONNECTION_LOAD_GAME_TOOLTIP')")
))

# JOINING A SESSION THAT HAS A PASSWORD
$pwJoin = 'mpPasswordDialogDone()'
Add-UiMenu 'CONNECTION_PASSWORD' (UI-DialogSmall 'CONNECTION_PASSWORD' 1 @(
  (UI-SmallText 70 40 'PASSWORD_REQUIRED_LABEL' 'title' 'center center'),
  (UI-SmallText 118 40 'ENTER_PASSWORD_LABEL'),
  (UI-Edit 346 190 510 34 'connectionPasswordPasswordEditArea' 'connectionPasswordPasswordEdit' 0 '' (UI-Raw @'
if key_pressed == 13 then
	mpPasswordDialogDone()
	return -1
end
return 1
'@) 'center center')
) @(
  (UI-SmallBtn 'mid' 'BACK_BUTTON' 'Infinity_PopMenu()' 'escape'),
  (UI-SmallBtn 'right' 'DONE_BUTTON' $pwJoin '' "connectionPasswordPasswordEdit ~='' and string.find(connectionPasswordPasswordEdit, '%S') ~= nil")
) 'mpPasswordDialogOpen()')

# JOINING WITHOUT A PLAYER NAME
$nameJoin = 'mpNameDialogDone()'
Add-UiMenu 'CONNECTION_NAME' (UI-DialogSmall 'CONNECTION_NAME' 1 @(
  (UI-SmallText 78 50 'PLAYER_NAME_LABEL' 'title' 'center center'),
  (UI-Edit 346 170 510 34 'connectionNameNameEditArea' 'connectionNameNameEdit' 0 '' (UI-Raw @'
if key_pressed == 13 then
	mpNameDialogDone()
	return -1
end
return 1
'@) 'center center')
) @(
  (UI-SmallBtn 'mid' 'BACK_BUTTON' 'Infinity_PopMenu()' 'escape'),
  (UI-SmallBtn 'right' 'DONE_BUTTON' $nameJoin '' "connectionNameNameEdit ~='' and string.find(connectionNameNameEdit, '%S') ~= nil")
) "connectionNameNameEdit = ''`r`nInfinity_FocusTextEdit('connectionNameNameEditArea')")

# PLAYER NAME PICK (when the session already has players)
Add-UiMenu 'CONNECTION_PLAYERNAME' (UI-DialogForm 'CONNECTION_PLAYERNAME' 'PLAYER_NAME_LABEL' @(
  (UI-Label 292 134 400 24 'CURRENT_PLAYERS_LABEL' 'label_parchment' 'left center'),
  (UI-Box 290 160 410 210 '0 0 0 150'),
  (UI-Raw @'
	list
	{
		column
		{
			width 100
			label
			{
				area 0 0 -1 -1
				text lua "connection.currentPlayers[rowNumber].name"
				text style "edit"
				align center center
			}
		}
		action
		"
		"
		rowheight 40
		area 296 164 398 202
		table "connection.currentPlayers"
		var connectionSelectedPlayer
	}
'@),
  (UI-Label 292 384 400 24 'PLAYER_NAME_LABEL' 'label_parchment' 'left center'),
  (UI-Edit 296 414 396 28 'connectionPlayerNameEditArea' 'connectionPlayerNameEdit' 32 '' '' 'center center')
) @(
  (UI-FormBtn 'right' 'DONE_BUTTON' "Infinity_PopMenu();`r`nInfinity_PopMenu();`r`nconnectionScreen:SetPlayerName(connectionPlayerNameEdit)" 'return' "connectionPlayerNameEdit ~= ''")
) "connectionPlayerNameEdit = Infinity_GetINIString('Multiplayer', 'Player Name', 'Player Name')`r`nInfinity_FocusTextEdit('connectionPlayerNameEditArea')")

# STATUS DIALOGS
Add-UiMenu 'CONNECTION_JOINING' (UI-DialogSmall 'CONNECTION_JOINING' 1 @(
  (UI-SmallText 70 200 "='Joining selected session... This may take a while, please wait.'")
) @(
  (UI-SmallBtn 'right' 'CANCEL_BUTTON' 'Infinity_PopMenu()' 'escape')
))
Add-UiMenu 'CONNECTION_ERROR' (UI-DialogSmall 'CONNECTION_ERROR' 1 @(
  (UI-SmallText 70 200 '=Infinity_FetchString(CONNECTION_ERROR_MESSAGE)')
) @(
  (UI-SmallBtn 'right' 'DONE_BUTTON' 'Infinity_PopMenu()' 'escape')
))
Add-UiMenu 'CONNECTION_WAITING_FOR_PROVIDER' (UI-DialogSmall 'CONNECTION_WAITING_FOR_PROVIDER' 1 @(
  (UI-SmallText 70 200 'CONNECTION_FINDING_DEVICES')
) @(
  (UI-SmallBtn 'mid' 'CANCEL_BUTTON' "Infinity_PopMenu('CONNECTION_WAITING_FOR_PROVIDER')`r`nInfinity_PopMenu('CONNECTION');`r`nconnectionScreen:OnMainCancelButtonClick()" 'escape'),
  (UI-SmallBtn 'right' 'CONNECTION_LOCAL_NETWORK_GAME' "Infinity_PopMenu('CONNECTION_WAITING_FOR_PROVIDER')" 'return')
))
Add-UiMenu 'CONNECTION_WAITING_FOR_SERVER' (UI-DialogSmall 'CONNECTION_WAITING_FOR_SERVER' 1 @(
  (UI-SmallText 70 200 'CONNECTION_WAITING_FOR_SERVER')
) @(
  (UI-SmallBtn 'right' 'CANCEL_BUTTON' "Infinity_PopMenu('CONNECTION_WAITING_FOR_SERVER')`r`nconnectionScreen:CancelJoinGame();" 'escape')
))

# ---------------------------------------------------------------------------------------------------------------------------------------------
# LOBBY DIALOGS
Add-UiMenu 'MP_ERRORONE' (UI-DialogSmall 'MP_ERRORONE' 1 @(
  (UI-SmallText 70 200 '=Infinity_FetchString(mpErrorText)')
) @(
  (UI-SmallBtn 'right' 'DONE_BUTTON' 'Infinity_PopMenu()' 'return')
))
Add-UiMenu 'MP_ERRORTWO' (UI-DialogSmall 'MP_ERRORTWO' 2 @(
  (UI-SmallText 70 200 '=Infinity_FetchString(mpErrorText)')
) @(
  (UI-SmallBtn 'mid' 'CANCEL_BUTTON' 'Infinity_PopMenu()' 'escape'),
  (UI-SmallBtn 'right' 'MODIFY_BUTTON' "Infinity_PopMenu()`r`nmultiplayerScreen:ModifyCharacters()" 'return' '' 'mpErrorState == 2'),
  (UI-SmallBtn 'right' 'KICK_BUTTON' "Infinity_PopMenu()`r`nmultiplayerScreen:KickPlayer()" 'return' '' 'mpErrorState == 3'),
  (UI-SmallBtn 'right' 'LOGOUT_BUTTON' "Infinity_PopMenu()`r`nmultiplayerScreen:Logout()" 'return' '' 'mpErrorState == 4')
))
# PICK THE PLAYER A CHARACTER BELONGS TO
Add-UiMenu 'MP_PICKPLAYER' (UI-DialogForm 'MP_PICKPLAYER' 'SELECT_PLAYER_TITLE' @(
  (UI-Label 292 134 400 56 'SELECT_PLAYER_DESCRIPTION' 'label_parchment' 'center center'),
  (UI-Box 290 200 410 260 '0 0 0 150'),
  (UI-Raw @'
	list
	{
		column
		{
			width 100
			label
			{
				area 0 0 384 40
				enabled "currentMultiplayerSelectPlayer == rowNumber and getActivePlayerIndex(rowNumber) ~= -1"
				fill 120 78 40 150
			}
			label
			{
				area 0 0 380 40
				text lua "getMultiplayerPlayerName(getActivePlayerIndex(rowNumber), false, true)"
				text style "normal"
				align left center
			}
		}
		action
		"
		"
		rowheight 40
		area 306 206 388 248
		table "multiplayer.player"
		var currentMultiplayerSelectPlayer
	}
'@)
) @(
  (UI-FormBtn 'left' 'CANCEL_BUTTON' 'Infinity_PopMenu()' 'escape'),
  (UI-FormBtn 'right' 'DONE_BUTTON' 'mpPickPlayerApply()')))

# PERMISSIONS (host sets what a player may do)
$permBody = New-Object System.Collections.Generic.List[string]
$permBody.Add((UI-Label 292 132 400 60 '=getMultiplayerPlayerPermissionDescription()' 'title' 'center center'))
for ($i = 1; $i -le 5; $i++) {   # (there is no "Modify characters" permission: PST has no character editing here)
  $y = 206 + ($i - 1) * 50
  $permBody.Add((UI-Gem 296 $y 38 "mpCheckFrame(multiplayerPermissions[$i][3] == true)" "mpPermToggle($i)" "getUiString(multiplayerPermissions[$i][2])"))
  $permBody.Add((UI-Label 346 ($y - 2) 350 42 "=getUiString(multiplayerPermissions[$i][1])" 'normal' 'left center'))
}
Add-UiMenu 'MP_PERMISSIONS' (UI-DialogForm 'MP_PERMISSIONS' 'PERMISSIONS_TITLE' $permBody.ToArray() @(
  (UI-FormBtn 'left' 'CANCEL_BUTTON' "multiplayerScreen:OnCancelButtonClick()`r`nInfinity_PopMenu()" 'escape'),
  (UI-FormBtn 'right' 'DONE_BUTTON' 'mpPermissionsApply()' 'return' '' 'multiplayerLocalPlayerID == 1')
) 'mpPermissionsLoad()')

# GAME OPTIONS (host). Importing existing characters does not exist in PST, so only the two session rules are offered.
$optBody = New-Object System.Collections.Generic.List[string]
for ($i = 1; $i -le 2; $i++) {
  $y = 170 + ($i - 1) * 70
  $optBody.Add((UI-Gem 300 $y 42 "mpCheckFrame(multiplayerGameOptions[$i][3] == true)" "multiplayerGameOptions[$i][3] = not multiplayerGameOptions[$i][3]" "getUiString(multiplayerGameOptions[$i][2])"))
  $optBody.Add((UI-Label 358 ($y - 4) 340 50 "=getUiString(multiplayerGameOptions[$i][1])" 'normal' 'left center'))
}
$optBody.Add((UI-Gem 300 310 42 'mpCheckFrame(mpAutoAssignEdit == true)' 'mpAutoAssignEdit = not mpAutoAssignEdit' "='Hand a joining player the next free party member, ready to go'"))
$optBody.Add((UI-Label 358 306 340 50 "='Give a joining player the next free character automatically'" 'normal' 'left center'))
Add-UiMenu 'MP_OPTIONS' (UI-DialogForm 'MP_OPTIONS' 'OPTIONS_BUTTON' $optBody.ToArray() @(
  (UI-FormBtn 'left' 'CANCEL_BUTTON' "multiplayerScreen:OnCancelButtonClick()`r`nInfinity_PopMenu()" 'escape'),
  (UI-FormBtn 'right' 'DONE_BUTTON' 'mpOptionsApply()' 'return')
) 'mpOptionsOpen()')

# DIFFICULTY (host, new game)
Add-UiMenu 'CHARGEN_DIFFICULTY_MP' (UI-Page 'CHARGEN_DIFFICULTY_MP' "=getUiString('DIFFICULTY_LABEL')" @(
  (UI-Box 44 90 936 576 '0 0 0 130'),
  (UI-Raw @'
	list
	{
		column
		{
			width 100
			label
			{
				area 0 0 900 78
				enabled "currentDifficulty == rowNumber"
				fill 120 78 40 150
			}
			label
			{
				area 14 0 220 78
				text lua "getUiString(difficulties[rowNumber].name)"
				text style "label"
				text align left center
			}
			label
			{
				area 244 0 650 78
				text lua "getUiString(difficulties[rowNumber].description)"
				text style "list"
				text align left center
			}
		}
		area 50 96 924 564
		rowheight 80
		table "difficulties"
		var "currentDifficulty"
		scrollbar 'cgscrl1'
		action
		"
		"
	}
'@),
  (UI-Btn $script:FB[0] 684 170 54 'BACK_BUTTON' 'Infinity_PopMenu()' 'widebutt' 'escape'),
  (UI-Btn $script:FB[4] 684 170 54 'DONE_BUTTON' (UI-Raw @'
Infinity_PopMenu('CHARGEN_DIFFICULTY_MP')
Infinity_PopMenu('CONNECTION_NEWORSAVED')
Infinity_PopMenu('CONNECTION_CREATE')
Infinity_PopMenu('CONNECTION')
mpHandOver(true, currentDifficulty)
'@))
) 'currentDifficulty = 2')

# ---------------------------------------------------------------------------------------------------------------------------------------------
# CHAT BAR (world + lobby): unchanged behaviour; the two chat icons become PST's gem, and the resize handle is just an invisible anchor
Add-UiMenu 'MP_CHAT_OVERLAY' (UI-Raw @'
menu
{
	name "MP_CHAT_OVERLAY"
	enabled "e:IsMultiplayer()"
	align right top
	ignoreEsc
	offset -120 0
	onOpen
	"
		chatViewed = 1
	"
	label
	{
		name "mpChatDisplayBackground"
		enabled "showMpChat"
		area 0 0 300 186
		rectangle 4
		rectangle opacity 200
	}
	label
	{
		area 0 0 300 42
		rectangle 0
	}
	label
	{
		area 6 5 32 32
		bam "checkbut"
		frame 2
		opacity lua "getChatIconOpacity()"
	}
	label
	{
		area 6 5 32 32
		bam "checkbut"
		frame 0
		opacity lua "255 - getChatIconOpacity()"
	}
	label
	{
		area 42 0 252 42
		text "MULTIPLAYER_CHAT_LABEL"
		text style "label"
	}
	button
	{
		area 0 0 300 42
		toggle "showMpChat"
		tooltip lua "getChatBarTooltip()"
		action
		"
			chatViewed = 1
			mpChatboxScrollToBottom = 1
			if showMpChat == 1 then
				Infinity_FocusTextEdit('mpChatEdit')
			else
				Infinity_FocusTextEdit('')
			end
		"
	}
	label
	{
		name "mpChatPreview"
		enabled "showMpChat == 0"
		opacity lua "getMPMessageOpacity()"
		area 0 42 300 33
		text style "normal"
		text lua "getMPMessage()"
		pad 8 8 8 8
		rectangle 1
		ignoreEvents
	}
	text
	{
		name "mpChatDisplay"
		enabled "showMpChat"
		area 18 46 264 90
		text lua "mpChatText"
		scrollbar 'cgscrl1'
		scrollbar func "mpChatboxScroll"
		text style normal
	}
	label
	{
		name "mpChatEditBackground"
		enabled "showMpChat"
		area 0 138 300 42
		rectangle 0
	}
	edit
	{
		name "mpChatEdit"
		enabled "showMpChat"
		area 10 148 290 22
		var mpChatEditOverlay
		scrollbar 'cgscrl1'
		text style "edit"
		maxchars 255
		fill 112 111 111 64
		action
		"
			--On return pressed
			if (key_pressed == 13) then
				mpChatSendAndClose()
				return -1
			end
			return 1
		"
		actionalt
		"
			resizeMpEditBox()
		"
	}
	label
	{
		name "mpChatHandle"
		area 104 180 95 4
	}
	button
	{
		area 0 0 2 2
		on return
		enabled "mpChatHotkeyEnabled()"
		action
		"
			mpChatEnterKey()
		"
	}
}
'@)

# ---------------------------------------------------------------------------------------------------------------------------------------------
# Two of PST's OWN popups (generic engine message box, cloud-save status) reference frame/button art PST:EE does not ship (shared-EE leftovers).
# Here they get the same PST frame as everything else (build_ui.ps1 cuts PST's versions out).
Add-UiMenu 'LuaMessageBox' (UI-DialogSmall 'LuaMessageBox' 1 @(
  (UI-SmallText 70 200 '=messages[messageBoxCurMessage]')
) @(
  (UI-SmallBtn 'right' 'DONE_BUTTON' (UI-Raw @'
local shown = messageBoxCurMessage
messageBoxMessages[shown] = nil
if(getNextMessage() == 0) then
	messageBoxCurMessage = nil
	Infinity_PopMenu()
end
'@) 'return')
))
Add-UiMenu 'CloudSaveUpdateMenu' (UI-DialogSmall 'CloudSaveUpdateMenu' 1 @(
  (UI-SmallText 70 200 '=CheckCloudSaveStatus()')
) @(
  (UI-SmallBtn 'right' 'SKIP_BUTTON' 'Infinity_PopMenu()' 'escape')
))

# ---------------------------------------------------------------------------------------------------------------------------------------------
# One-click session start (start-screen Host / Join): the real buttons and the autopilot share these action functions
$directAct = "connectionIsHosting = false`nchooseNetworkProtocol(2)"
$joinIpAct = "Infinity_PopMenu()`nconnectionScreen:JoinGameIPAddress(connectionTCPIPEdit)"
$pilotCore = UI-Raw @'
-- One-click session start. The start screen's Host and Join buttons run an "autopilot": it presses, in order, the same buttons a player would
-- (the actions are the global functions below, shared with the real buttons), each one only after the menu it belongs to is on the stack and has
-- been there a moment. Saving the choice of save game is left to the player. A step that never comes up ends the autopilot after about 30 s.
-- The "Finding the network devices" popup only has a stub button here (it just closes the popup), so it is closed automatically, always.
mpPilot = nil
mpPilotStatus = ''
mpPilotLastFrame = -1
mpWaitingSince = nil
-- shown under the start-screen buttons and on the join page: only when something went wrong (the screens show normal progress themselves)
function mpPilotLine()
	if mpShowDebug then return mpPilotStatus end
	if string.find(mpPilotStatus, ': stopped, ', 1, true) ~= nil or string.find(mpPilotStatus, ': error in ', 1, true) ~= nil then
		return mpPilotStatus
	end
	return ''
end
function mpOnStack(name)
	local ok, on = pcall(Infinity_IsMenuOnStack, name)
	return ok and (on == true or on == 1)
end
function mpPilotStart(name, steps)
	mpPilot = {name = name, steps = steps, i = 1, since = Infinity_GetFrameCounter(), seen = nil}
	mpPilotStatus = name..': starting'
end
-- evaluated every frame by an invisible label in each connection menu; always returns false (nothing to draw)
function mpPilotTick()
	local f = Infinity_GetFrameCounter()
	if f == mpPilotLastFrame then return false end
	mpPilotLastFrame = f
	if mpOnStack('CONNECTION_WAITING_FOR_PROVIDER') then
		if mpWaitingSince == nil then
			mpWaitingSince = f
		elseif f - mpWaitingSince >= 20 then
			mpWaitingSince = nil
			pcall(Infinity_PopMenu, 'CONNECTION_WAITING_FOR_PROVIDER')
		end
	else
		mpWaitingSince = nil
	end
	local p = mpPilot
	if p == nil then return false end
	local s = p.steps[p.i]
	if s == nil then
		mpPilotStatus = p.name..': done'
		mpPilot = nil
		return false
	end
	if f - p.since > 1800 then
		mpPilotStatus = p.name..': stopped, '..s.label..' did not come up'
		mpPilot = nil
		return false
	end
	if not mpOnStack(s.menu) then
		p.seen = nil
		return false
	end
	if p.seen == nil then p.seen = f end
	if f - p.seen < (s.delay or 15) then return false end
	if s.ready ~= nil and not s.ready() then return false end
	p.i = p.i + 1
	p.since = f
	p.seen = nil
	mpPilotStatus = p.name..': '..s.label
	local ok, err = pcall(s.run)
	if not ok then
		mpPilotStatus = p.name..': error in '..s.label..': '..tostring(err)
		mpPilot = nil
	end
	return false
end
function mpHostPilot()
	mpPilotStart('host', {
		{menu = 'CONNECTION', label = 'create game', run = function() Infinity_PushMenu('CONNECTION_CREATE') end},
		{menu = 'CONNECTION_CREATE', label = 'confirm the names', ready = connectionCreateGameClickable, run = mpCreateGameAction},
		{menu = 'CONNECTION_NEWORSAVED', label = 'load a saved game', run = mpLoadSavedAction},
	})
	startEngine:OnMultiPlayerButtonClick()
end
function mpJoinPilot()
	mpPilotStart('join', {
		{menu = 'CONNECTION', label = 'direct connection', run = mpDirectConnectAction},
		{menu = 'CONNECTION_IP', label = 'join the last address', run = function()
			if connectionTCPIPEdit == nil or connectionTCPIPEdit == '' then
				local ok, v = pcall(Infinity_GetINIString, 'Multiplayer', 'TCP/IP Address', 'localhost')
				if ok and v ~= nil and v ~= '' then connectionTCPIPEdit = v else connectionTCPIPEdit = 'localhost' end
			end
			mpJoinIpAction()
		end},
	})
	startEngine:OnMultiPlayerButtonClick()
end
'@
$script:mpPilotLua = "``
" + "function mpCreateGameAction()`n" + $createAct + "`nend`n" + "function mpLoadSavedAction()`n" + $loadAct + "`nend`n" + "function mpDirectConnectAction()`n" + $directAct + "`nend`n" + "function mpJoinIpAction()`n" + $joinIpAct + "`nend`n" + $pilotCore + "`n``"

# ---------------------------------------------------------------------------------------------------------------------------------------------
# self-checks (a failure stops the build)
UI-CheckLua ($script:mpPilotLua -replace '`', '') 'mpPilotLua'
foreach ($n in $script:mpUiMenus.Keys) { UI-CheckMenuProps $script:mpUiMenus[$n] $n }
UI-CheckLua ($script:mpUiLua -replace '`', '') 'mpUiLua'
