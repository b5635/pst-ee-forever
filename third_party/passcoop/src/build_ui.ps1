# Builds the Passenger Co-Op multiplayer UI for Planescape: Torment EE.
# Input : <Root>\work\PST_UI.menu.orig  (the game's own, unmodified UI.menu, extracted from the player's installation by extract_ui.ps1)
#         <Root>\lua\mp_logic.lua       (the multiplayer logic written for this mod)
#         mp_ui.ps1 (the screens, built from PST:EE's own art by name), make_placeholder.ps1
# Output: <Root>\build\UI.menu (+ NOPORTLS.BMP, a generated placeholder portrait)
# Nothing of the game is stored in this mod: the result is made on the player's machine from the player's own files.
param(
  [string]$Root = (Split-Path $PSScriptRoot -Parent)
)
$ErrorActionPreference = 'Stop'
$lat = [Text.Encoding]::GetEncoding(28591)
$work = Join-Path $Root 'work'; $build = Join-Path $Root 'build'
$pst  = [IO.File]::ReadAllLines((Join-Path $work 'PST_UI.menu.orig'), $lat)

# 1) The multiplayer SCREENS are authored in mp_ui.ps1 on PST:EE's own art (PST frames, buttons, gem toggles, backgrounds); the logic is
#    lua\mp_logic.lua. Nothing from any other game is used.
. (Join-Path $PSScriptRoot 'mp_ui.ps1')
function Remove-Menus([string]$text, [string[]]$names) {
  $src = $text -split "`r?`n"
  $outl = New-Object System.Collections.Generic.List[string]
  $removed = New-Object System.Collections.Generic.List[string]
  $i = 0
  while ($i -lt $src.Length) {
    if ($src[$i] -match '^menu\s*$' -and ($i + 1) -lt $src.Length -and $src[$i + 1] -match '^\{\s*$') {
      $j = $i + 2
      while ($j -lt $src.Length -and $src[$j] -notmatch '^\}\s*$') { $j++ }
      $nm = $null
      for ($k = $i; $k -le [Math]::Min($i + 8, $j); $k++) { if ($src[$k] -match "^\s*name\s+['""]([^'""]+)['""]") { $nm = $Matches[1]; break } }
      if ($nm -ne $null -and ($names -contains $nm)) { $removed.Add($nm); $i = $j + 1; continue }
      for ($k = $i; $k -le $j; $k++) { $outl.Add($src[$k]) }
      $i = $j + 1; continue
    }
    $outl.Add($src[$i]); $i++
  }
  $script:lastRemoved = $removed.ToArray()
  return ($outl -join "`r`n")
}
# PST's own message box + cloud-save popup (frame/button art missing in PST:EE) are re-skinned in mp_ui.ps1: cut PST's versions out of its menu text
$pst = (Remove-Menus ($pst -join "`r`n") @('LuaMessageBox', 'CloudSaveUpdateMenu')) -split "`r?`n"
$removedPst = $script:lastRemoved

# 1f) Controls layer. Clicks reach the chat overlay (pushed on top of the lobby) but not the lobby's own buttons, so this menu
#     is pushed on top and holds transparent buttons placed over the lobby's controls, running the same actions.
$ctlLua = @"
``
-- Passenger Co-Op: controls layer helpers
mpLobbyOpen = false
-- The engine's own embedded Lua runs Infinity_SetOverlay('MP_CHAT_OVERLAY'); in PST:EE that overlay takes ALL clicks, so the lobby
-- underneath is dead (PST's QuitMenu "No" button clears it with Infinity_SetOverlay(nil), which is why X -> No freed the lobby).
-- Clear it ourselves ~1s after the lobby appears. Chat is then reopened as a normal menu with the Chat button.
mpAutoUnstick = true
mpUnstickFrame = nil
mpChatMenuOpen = false
function mpUnstickTick()
	if (not mpAutoUnstick) or mpUnstickFrame == -1 then
		return
	end
	local f = Infinity_GetFrameCounter()
	if mpUnstickFrame == nil then
		mpUnstickFrame = f
	elseif f - mpUnstickFrame >= 60 then
		Infinity_SetOverlay(nil)
		mpUnstickFrame = -1
		mpDebugLast = "overlay cleared at frame "..f
	end
end
function mpOpenChat()
	mpDebugLast = "Chat button"
	if not mpChatMenuOpen then
		mpChatMenuOpen = true
		Infinity_PushMenu('MP_CHAT_OVERLAY')
	end
end
function mpLobbyActive()
	if not mpLobbyOpen then return false end
	local st = multiplayerScreen:GetEngineState()
	local active = (st == 1 or st == 2)   -- 1 = pre-game lobby, 2 = in-game arbitration screen
	if active then
		mpUnstickTick()
		if mpAutoTick ~= nil then
			local okAuto, errAuto = pcall(mpAutoTick)
			if not okAuto then mpAutoStatus = 'auto error: '..tostring(errAuto) end
		end
	end
	return active
end
function mpChangePlayerClick(row)
	mpDebugLast = "Change Player row "..row
	selectedCharacter = row
	if multiplayerLocalPlayerID == 1 and row ~= 1 then
		multiplayerScreen:SetModifiedCharacterSlot(row - 1)
		currentMultiplayerSelectPlayer = mpaCharacters[row]['player']
		Infinity_PushMenu('MP_PICKPLAYER')
	end
end
function mpKickClick(p)
	mpDebugLast = "Kick player "..p
	if mpaPlayers[p]['name'] ~= '' then
		multiplayerScreen:OnKickPlayerButtonClick(p - 1)
	end
end
function mpPermissionsClick(p)
	mpDebugLast = "Permissions player "..p
	if mpaPlayers[p]['name'] ~= '' and multiplayerLocalPlayerID == 1 then
		multiplayerInPermission = true
		multiplayerInPermissionForPlayer = p
		Infinity_PushMenu('MP_PERMISSIONS')
	end
end
function mpGameOptionsClick()
	mpDebugLast = "Game Options"
	if multiplayerLocalPlayerID == 1 then
		Infinity_PushMenu('MP_OPTIONS')
	end
end
function mpStartClick()
	if multiplayer.donebuttonclickable then
		mpDebugLast = "Start Game sent"
		multiplayerScreen:OnMainDoneButtonClick(mulitplayerPreexistingDifficulty)
	else
		mpDebugLast = "Start Game blocked (not all ready)"
	end
end
function mpLeaveClick()
	mpDebugLast = "Leave Game"
	multiplayerScreen:OnLogoutButtonClick()
end
``
"@
$dbgLua = @'
`
-- Passenger Co-Op: developer readouts (lobby footer, start screen, chat barks). Hidden unless mpShowDebug is set to true in the console.
mpShowDebug = false
function mpStartDebugLine()
	if not mpShowDebug then return "" end
	return mpStartLast
end
mpDebugLast = "no click seen yet"
mpProbeCount = 0
function mpProbe(where)
	mpProbeCount = mpProbeCount + 1
	local x, y = Infinity_GetMousePosition()
	mpDebugLast = "probe#"..mpProbeCount.." "..where.." mouse="..tostring(x)..","..tostring(y)
end
function mpReadyClick(slot)
	mpDebugLast = "Ready click slot "..slot.." owner="..tostring(mpaCharacters[slot]['player']).." me="..tostring(multiplayerLocalPlayerID).." inGame="..tostring(multiplayerFromInGame)
	if multiplayerFromInGame == false and multiplayerLocalPlayerID == mpaCharacters[slot]['player'] then
		multiplayerScreen:OnReadyButtonClick(slot - 1)
		mpDebugLast = mpDebugLast.." SENT"
	else
		mpDebugLast = mpDebugLast.." BLOCKED"
	end
end
function mpDebugTextInner()
	local es = "?"
	if multiplayerScreen ~= nil then es = tostring(multiplayerScreen:GetEngineState()) end
	local dn = "nil"
	if multiplayer ~= nil then dn = tostring(multiplayer.donebuttonclickable) end
	local mx, my = Infinity_GetMousePosition()
	return "dbg me="..tostring(multiplayerLocalPlayerID).." eng="..es.." inGame="..tostring(multiplayerFromInGame).." done="..dn.."\n"..mpDebugLast.."\n"..tostring(mpAutoStatus).." r1="..tostring(mpaCharacters[1]['ready']).." r2="..tostring(mpaCharacters[2]['ready']).."\nmouse="..tostring(mx)..","..tostring(my).." frame="..tostring(Infinity_GetFrameCounter()).." ctl="..tostring(mpLobbyActive())
end
function mpDebugText()
	if not mpShowDebug then return "" end
	local ok, s = pcall(mpDebugTextInner)
	if ok then return s else return "dbg error: "..tostring(s) end
end
`
'@


# 3) Multiplayer button on the PST start screen
$btn = @(
'	button',
'	{',
'		bam "widebutt"',
'		sequence 0',
'		area 427 662 170 54',
'		align center center',
'		text style "button"',
'		text "MULTIPLAYER_BUTTON"',
'		action',
'		"',
'			startEngine:OnMultiPlayerButtonClick()',
'		"',
'	}',
'	button',
'	{',
'		bam "shrtbutt"',
'		sequence 0',
'		area 288 674 124 40',
'		align center center',
'		text style "button"',
'		text lua "''Host''"',
'		tooltip lua "''Host: starts a game with your last session name and password and goes straight to the saved-game list. Use Multiplayer to change them.''"',
'		tooltip target "START_TOOLTIP_TARGET"',
'		action',
'		"',
'			mpHostPilot()',
'		"',
'	}',
'	button',
'	{',
'		bam "shrtbutt"',
'		sequence 0',
'		area 612 674 124 40',
'		align center center',
'		text style "button"',
'		text lua "''Join''"',
'		tooltip lua "''Join: connects to the last address used (localhost the first time) and joins the game there''"',
'		tooltip target "START_TOOLTIP_TARGET"',
'		action',
'		"',
'			mpJoinPilot()',
'		"',
'	}',
'	label',
'	{',
'		area 12 710 700 20',
'		text lua "mpPilotLine()"',
'		text style "label"',
'		text point 9',
'		align left center',
'		ignoreEvents',
'	}',
'	label',
'	{',
'		area 12 730 700 22',
'		text lua "mpStartDebugLine()"',
'		text style "label"',
'		text point 9',
'		align left center',
'		ignoreEvents',
'	}')
$startIdx = -1
for ($i=0; $i -lt $pst.Length; $i++) { if ($pst[$i] -match "^\s*name\s+'START_MAIN'") { $startIdx = $i; break } }
if ($startIdx -lt 0) { throw 'START_MAIN not found' }
$endIdx = -1
for ($i=$startIdx; $i -lt $pst.Length; $i++) { if ($pst[$i] -match '^}\s*$') { $endIdx = $i; break } }
if ($endIdx -lt 0) { throw 'START_MAIN end not found' }
"START_MAIN: line $($startIdx+1) .. $($endIdx+1); inserting button before closing brace"

$out = New-Object System.Collections.Generic.List[string]
for ($i=0; $i -lt $pst.Length; $i++) {
  if ($i -eq $endIdx) { foreach ($l in $btn) { $out.Add($l) } }
  $out.Add($pst[$i])
  # the engine pushes our error dialog ("session terminated") while it returns to the start screen, and START_MAIN lands on top of it;
  # START_MAIN hides while that dialog is open (mpStartMenuVisible in mp_ui.ps1)
  if ($i -eq $startIdx) { $out.Add("`tenabled `"mpStartMenuVisible()`"") }
  if ($i -gt $startIdx -and $i -lt $endIdx -and $pst[$i] -match '^\s*hasSaveGames = game:HasSaveGames\(\)\s*$' -and -not $script:startOnOpenDone) { $out.Add(($pst[$i] -replace 'hasSaveGames.*', 'mpStartOnOpen()')); $script:startOnOpenDone = $true }
}
$out.Add('')
$out.Add('')
$out.Add('`')
foreach ($l in ([IO.File]::ReadAllText((Join-Path $Root 'lua\mp_logic.lua'), $lat) -split "`r?`n")) { $out.Add($l) }
$out.Add('`')
$out.Add('')
foreach ($l in ($dbgLua -split "`r?`n")) { $out.Add($l) }
$out.Add('')
foreach ($l in ($ctlLua -split "`r?`n")) { $out.Add($l) }
foreach ($l in ($mpUiLua -split "`r?`n")) { $out.Add($l) }
foreach ($l in ($mpPilotLua -split "`r?`n")) { $out.Add($l) }
foreach ($nm in $mpUiMenus.Keys) { $out.Add(''); foreach ($l in ($mpUiMenus[$nm] -split "`r?`n")) { $out.Add($l) } }
New-Item -ItemType Directory -Force -Path $build | Out-Null
# 4) Hooks into PST's own world UI (each is an exact-match replacement; the build fails if PST's text is not what we expect).
#    a) dialogue vote for the client: numbered marker-less rows highlight and send a chat line instead of selecting
#    b) in-world multiplayer chat: push MP_CHAT_OVERLAY as a normal menu when the world HUD opens
$voteLua = @'
`
-- Passenger Co-Op: dialogue vote (client side). The joining player cannot choose dialogue options; its choice rows arrive as plain
-- numbered lines without a marker. Hovering highlights them and clicking sends "[Vote] n. text" to the chat so the host sees it.
mpVotedText = nil
mpSuggested = {}
-- The engine feeds dialogue lines through addDialogMessage(text, marker, makeTop). The first choice line after a non-choice line means a new
-- set of choices has started, so old votes (which may match by text) must go. This works for mouse, keyboard and any other way of answering.
mpPrevWasChoice = false
function mpOnDialogLine(text, marker)
	if text == nil or text == "" then return end
	local isChoice = (marker ~= nil)
	if isChoice and not mpPrevWasChoice then
		mpSuggested = {}
		mpVotedText = nil
	end
	mpPrevWasChoice = isChoice
end
function mpPlainText(s)
	s = string.gsub(s, "%^0x%x%x%x%x%x%x%x%x", "")
	s = string.gsub(s, "%^%a", "")
	s = string.gsub(s, "%^%-", "")
	return s
end
-- Developer aid, off by default (mpVoteDebugOn): posts what a clicked dialogue row really looks like to the chat.
mpVoteDebugOn = false
function mpVoteDebug(row)
	if (not mpVoteDebugOn) or (not e:IsMultiplayer()) or e:IsHosting() then return end
	local r = nil
	if row ~= nil and dialogTable ~= nil then r = dialogTable[row] end
	local txt = "nil"
	local mk = "nil"
	if r ~= nil then
		mk = tostring(r.marker)
		if r.text ~= nil then txt = string.sub((string.gsub(r.text, "%^", "~")), 1, 70) end
	end
	Infinity_SendChatMessage("[dbg] row="..tostring(row).." marker="..mk.." vote="..tostring(mpIsVoteRow(row)).." text="..txt, false)
end
mpDbgSeen = {}
function mpVoteDebugOnce(row)
	if (not mpVoteDebugOn) or row == nil or dialogTable == nil or dialogTable[row] == nil then return end
	if (not e:IsMultiplayer()) or e:IsHosting() then return end
	local key = tostring(row)..":"..tostring(dialogTable[row].text)
	if mpDbgSeen[key] then return end
	mpDbgSeen[key] = true
	mpVoteDebug(row)
end
function mpIsVoteRow(row)
	if row == nil or dialogTable == nil then return false end
	if (not e:IsMultiplayer()) or e:IsHosting() then return false end
	local r = dialogTable[row]
	if r == nil or r.text == nil then return false end
	-- the engine recolours the choices the local player may actually pick with ^0xff212eff (red); those are never votes
	if string.find(r.text, "^0xff212eff", 1, true) ~= nil then return false end
	return string.find(mpPlainText(r.text), "^[%s%p]*%d+[%.%)]") ~= nil
end
function mpVoteDialog(row)
	local r = dialogTable[row]
	if r == nil or r.text == nil then return end
	mpVotedText = r.text
	Infinity_SendChatMessage("[Vote] "..mpPlainText(r.text), false)
end
-- an option's text without colour codes, its number and surrounding blanks: the key used to match a vote to a dialogue row
function mpOptionKey(s)
	s = mpPlainText(s)
	s = string.gsub(s, "^[%s%p]*%d+[%.%)]%s*", "")
	s = string.gsub(s, "^%s+", "")
	s = string.gsub(s, "%s+$", "")
	return s
end
-- A short interface sound for every line a player says, in every window (the sender's too), once per line. System notices stay quiet.
mpChatSound = "INT_01"       -- a sound of the game; "" turns it off. Others can be tried in the console: Infinity_PlaySound('INT_12A')
mpChatSoundKey = nil
mpChatSoundFrame = -1000
function mpPlayChatSound(plain)
	if mpChatSound == nil or mpChatSound == "" or plain == nil or mpaPlayers == nil then return end
	local who = string.match(plain, "^%s*([^:]+):%s*.+$")
	if who == nil then return end
	local said = false
	for p = 1, #mpaPlayers do
		if mpaPlayers[p].name ~= "" and mpBarkNorm(mpaPlayers[p].name) == mpBarkNorm(who) then said = true; break end
	end
	if not said then return end
	local frame = Infinity_GetFrameCounter()
	local key = mpBarkNorm(plain)
	if key == mpChatSoundKey and frame - mpChatSoundFrame < 15 then return end
	mpChatSoundKey = key
	mpChatSoundFrame = frame
	Infinity_PlaySound(mpChatSound)
end
-- called for every incoming chat message (hooked into updateMPChatPreview): remember "[Vote]" suggestions
function mpOnChatMessage(message)
	if message == nil then return end
	local plain = mpPlainText(message)
	pcall(mpPlayChatSound, plain)
	pcall(mpBarkFromChat, plain)
	local who, v = string.match(plain, "^%s*(.-):%s*%[Vote%]%s*(.*)$")
	if v == nil then return end
	mpSuggested[mpOptionKey(v)] = who
end
function mpDecorateVote(row, text)
	local r = dialogTable[row]
	if r ~= nil and r.text ~= nil then
		if mpVotedText ~= nil and r.text == mpVotedText then
			text = text.."  ^0xFF55FF55<- your pick^-"
		elseif next(mpSuggested) ~= nil then
			local who = mpSuggested[mpOptionKey(r.text)]
			if who ~= nil then
				text = text.."  ^0xFF55FFFF<- "..who.." suggests^-"
			end
		end
	end
	if row == worldPlayerDialogSelection and r ~= nil and mpIsVoteRow(row) then
		text = "^0xFF55FFFF>^- "..text
	end
	return text
end

-- Passenger Co-Op: chat barks. A chat line also floats above the speaking player's character, like an NPC bark.
-- Only vanilla engine facilities are used: the text goes into a script token; dialog.tlk entry 68632 is a silent string that consists of
-- nothing but that token ("<DURATIONNOAND>", used by the game only when it spells out a length of time; combat rewrites <WEAPONNAME>,
-- the token used before, so barks showed weapon names); the script action DisplayStringHeadNoLog shows that string over a party member, started through the
-- debug console object (C:Eval(action, party slot)). The patched exe runs this one command at once, so barks also appear in combat. The head string travels over the network as "string 68632 over that sprite" and each
-- window resolves the token from ITS OWN token table (seen in the first test: the other window showed its own stale token value),
-- so EVERY window sets the token for every chat line, while only the window that owns the speaking character starts the action (one start per
-- line; the game passes it on to the others). A bark is purely cosmetic.
mpBarkEnabled = true
mpBarkRunOn = "owner"       -- who starts the action: "owner" of the speaking character (host if nobody owns it); "host"; "both"; "all"
mpBarkAction = "DisplayStringHeadNoLog"
mpBarkToken = "DURATIONNOAND"
mpBarkStrref = 68632
mpBarkMaxChars = 140
mpBarkStatus = "none yet"
mpBarkSeen = {}
mpBarkSeenReset = 0
mpBarkSeenCount = 0
mpBarkRanCount = 0
function mpBarkNorm(s)
	return string.lower(mpTrim(mpPlainText(tostring(s or ""))))
end
function mpBarkNote(msg)
	mpBarkStatus = tostring(msg)
end
-- the character a speaker plays: {slot = 0-based party slot, name, owner = player index, how}; or nil and a reason
function mpBarkResolve(who)
	local w = mpBarkNorm(who)
	if w == "" then return nil, "empty speaker name" end
	local charName = nil
	local charSlot = nil
	local owner = nil
	if mpaPlayers ~= nil and mpaCharacters ~= nil then
		-- the speaker is a player: take that player's first character
		for p = 1, #mpaPlayers do
			if mpBarkNorm(mpaPlayers[p].name) == w then
				for c = 1, #mpaCharacters do
					local ch = mpaCharacters[c]
					if ch.player == p and ch.name ~= nil and ch.name ~= "" then charName = ch.name; charSlot = c - 1; owner = p; break end
				end
				if charName == nil then return nil, "player '"..tostring(who).."' has no character" end
				break
			end
		end
		-- or the speaker is named like a character
		if charName == nil then
			for c = 1, #mpaCharacters do
				local n = mpaCharacters[c].name
				if n ~= nil and n ~= "" and mpBarkNorm(n) == w then charName = n; charSlot = c - 1; owner = mpaCharacters[c].player; break end
			end
		end
	end
	if charName == nil then charName = who end
	local cn = mpBarkNorm(charName)
	if cn ~= "" then
		-- the HUD portraits are the truth for the party order: find the one whose tooltip carries the character's name
		for i = 0, 5 do
			local ok, tip = pcall(Infinity_GetPortraitTooltip, i)
			if ok and tip ~= nil and string.find(mpBarkNorm(tip), cn, 1, true) ~= nil then
				return {slot = i, name = tostring(charName), owner = owner, how = tostring(charName).." portrait "..i}, "ok"
			end
		end
	end
	if charSlot ~= nil then
		return {slot = charSlot, name = tostring(charName), owner = owner, how = tostring(charName).." slot guess "..charSlot}, "ok"
	end
	return nil, "no character found for '"..tostring(who).."'"
end
function mpBarkSetToken(text)
	local ok, err = pcall(Infinity_SetToken, mpBarkToken, text)
	if not ok then
		ok, err = pcall(function() game:SetToken(mpBarkToken, text) end)
	end
	return ok, err
end
-- run a script action through the console; a nil slot means "the console's default party member"
function mpBarkEval(action, slot)
	if C == nil then return false, "console object C is missing" end
	local ok, err
	if slot == nil then
		ok, err = pcall(function() C:Eval(action) end)
	else
		ok, err = pcall(function() C:Eval(action, slot) end)
	end
	if not ok then return false, "Eval failed: "..tostring(err) end
	return true, "Eval called"
end
-- called for every incoming chat line (plain text, "Name: text") and for the local player's own lines
function mpBarkFromChat(plain)
	if not mpBarkEnabled or plain == nil then return end
	if not e:IsMultiplayer() then return end
	if worldScreen == nil or e:GetActiveEngine() ~= worldScreen then return end
	local who, msg = string.match(plain, "^%s*([^:]+):%s*(.+)$")
	if who == nil or msg == nil then return end
	if string.find(msg, "^%[Vote%]") ~= nil or string.find(msg, "^%[dbg%]") ~= nil then return end
	local frame = Infinity_GetFrameCounter()
	if frame - mpBarkSeenReset > 3000 then mpBarkSeen = {}; mpBarkSeenReset = frame end
	local key = mpBarkNorm(who)..":"..msg
	if mpBarkSeen[key] ~= nil and frame - mpBarkSeen[key] < 90 then return end
	mpBarkSeen[key] = frame
	mpBarkSeenCount = mpBarkSeenCount + 1
	if string.len(msg) > mpBarkMaxChars then msg = string.sub(msg, 1, mpBarkMaxChars - 3).."..." end
	-- every window keeps the token in step with the chat, because each screen resolves the head string with its own token table
	local okT, errT = mpBarkSetToken(msg)
	local tk = "token ok"
	if not okT then tk = "token FAILED: "..tostring(errT) end
	local r, why = mpBarkResolve(who)
	if r == nil then mpBarkNote("'"..tostring(who).."': "..why.."; "..tk); return end
	local mine = (r.owner ~= nil and r.owner == multiplayerLocalPlayerID)
	local run = false
	if mpBarkRunOn == "all" then run = true
	elseif mpBarkRunOn == "host" then run = e:IsHosting()
	elseif mpBarkRunOn == "both" then run = (e:IsHosting() or mine)
	else run = (mine or (r.owner == nil and e:IsHosting())) end
	local desc = tostring(who).." -> "..r.how.." owner="..tostring(r.owner)
	if not run then mpBarkNote(desc.." (not started here); "..tk); return end
	local ok, res = mpBarkEval(mpBarkAction.."(Myself,"..tostring(mpBarkStrref)..")", r.slot)
	if ok then mpBarkRanCount = mpBarkRanCount + 1 end
	mpBarkNote(desc.." slot "..r.slot..": "..res.."; "..tk)
end
-- the local player's own chat line (the chat box calls this right after sending)
function mpOnOwnChat(text)
	if text == nil or text == "" then return end
	if mpaPlayers == nil or mpaPlayers[multiplayerLocalPlayerID] == nil then
		mpBarkNote("own line: no player entry for me="..tostring(multiplayerLocalPlayerID))
		return
	end
	local who = mpaPlayers[multiplayerLocalPlayerID].name
	if who == nil or who == "" then mpBarkNote("own line: my player name is empty"); return end
	pcall(mpPlayChatSound, who..": "..text)
	mpBarkFromChat(who..": "..text)
end
-- console tests (any window):
--   mpBarkTest(1)                                    bark "Test bark" over party slot 1 (slots count from 0)
--   mpBarkTry("DisplayStringHeadNoLog(Player2,68632)")    run any script action after putting "Try bark" in the token; optional 2nd argument = party slot
function mpBarkTest(slot)
	mpBarkSetToken("Test bark")
	local ok, res = mpBarkEval(mpBarkAction.."(Myself,"..tostring(mpBarkStrref)..")", slot or 0)
	mpBarkNote("test slot "..tostring(slot or 0)..": "..tostring(res))
	return ok, res
end
function mpBarkTry(action, slot)
	mpBarkSetToken("Try bark")
	local ok, res = mpBarkEval(action, slot)
	mpBarkNote("try "..tostring(action).." slot "..tostring(slot)..": "..tostring(res))
	return ok, res
end
function mpBarkDebugText()
	if not mpShowDebug then return "" end
	local ok, s = pcall(function()
		return "bark: "..tostring(mpBarkStatus).."\nme="..tostring(multiplayerLocalPlayerID).." host="..tostring(e:IsHosting()).." run="..tostring(mpBarkRunOn).." seen="..mpBarkSeenCount.." started="..mpBarkRanCount
	end)
	if ok then return s end
	return "bark readout error: "..tostring(s)
end
`
'@
$out.Add(''); foreach ($l in ($voteLua -split "`r?`n")) { $out.Add($l) }
# In-world "Players" button: PST's HUD has no multiplayer arbitration button. The engine opens its in-game party/permissions screen
# when the active engine gets OnLeftPanelButtonClick(8); PST's own HUD only wires buttons 1..7.
$playersMenu = @'
menu
{
	name 'MP_WORLD_PLAYERS'
	align left top
	size 600 80
	enabled "e:IsMultiplayer()"
	ignoreEsc
	ignoreFocus 1
	label
	{
		area 0 0 150 48
		bam 'shrtbutt'
		sequence 0
		frame 1
		opacity lua "mpPlayersCueOpacity()"
		ignoreEvents
	}
	label
	{
		area 150 4 440 74
		text lua "mpBarkDebugText()"
		text style "label"
		text point 9
		text align left top
		ignoreEvents
	}
	button
	{
		area 6 6 138 36
		bam 'shrtbutt'
		sequence 0
		text lua "'Players'"
		text style 'button'
		tooltip lua "mpPlayersTooltip()"
		action
		"
			e:GetActiveEngine():OnLeftPanelButtonClick(8)
		"
	}
}
'@
$out.Add(''); foreach ($l in ($playersMenu -split "`r?`n")) { $out.Add($l) }
$script:text = ($out -join "`r`n")
function Patch-Once([string]$pattern, [scriptblock]$ev, [string]$what) {
  $c = [regex]::Matches($script:text, $pattern).Count
  if ($c -ne 1) { throw "PST hook '$what': expected 1 match, found $c" }
  $script:text = [regex]::Replace($script:text, $pattern, $ev)
}
Patch-Once 'function getDialogRowClickable\(row\)\s*\r?\n\s*return dialogTable\[row\]\.marker ~= nil\s*\r?\n\s*end' { param($m) "function getDialogRowClickable(row)`r`n`t`treturn dialogTable[row].marker ~= nil or mpIsVoteRow(row)`r`n`tend" } 'getDialogRowClickable'
Patch-Once 'if\(not getDialogRowClickable\(worldPlayerDialogSelection\)\) then return end\s*\r?\n(\s*)worldScreen:OnDialogReplyClick\(dialogTable\[worldPlayerDialogSelection\]\.marker\)\s*\r?\n\s*worldPlayerDialogSelection = 0' {
  param($m) $i = $m.Groups[1].Value
  "mpVoteDebug(worldPlayerDialogSelection)`r`n" + $i + "if(not getDialogRowClickable(worldPlayerDialogSelection)) then return end`r`n" +
  $i + "if(mpIsVoteRow(worldPlayerDialogSelection)) then`r`n" +
  $i + "`tmpVoteDialog(worldPlayerDialogSelection)`r`n" +
  $i + "`tworldPlayerDialogSelection = 0`r`n" +
  $i + "`treturn`r`n" +
  $i + "end`r`n" +
  $i + "mpSuggested = {}`r`n" +
  $i + "worldScreen:OnDialogReplyClick(dialogTable[worldPlayerDialogSelection].marker)`r`n" +
  $i + "worldPlayerDialogSelection = 0" } 'dialogue list click'
Patch-Once 'if\(gameOptions\.m_bConfirmDialog == true\) then return end\s*\r?\n(\s*)if\(not dialogTable\[mouseoverRow\]' { param($m) $i = $m.Groups[1].Value
  "if(gameOptions.m_bConfirmDialog == true) then return end`r`n" + $i + "mpVoteDebugOnce(mouseoverRow)`r`n" + $i + "if(not dialogTable[mouseoverRow]" } 'dialogue list hover'
Patch-Once 'function addDialogMessage\(text,marker,makeTop\)\s*\r?\n(\s*)local tab = \{\}' { param($m) $i = $m.Groups[1].Value
  "function addDialogMessage(text,marker,makeTop)`r`n" + $i + "mpOnDialogLine(text, marker)`r`n" + $i + "local tab = {}" } 'addDialogMessage'
Patch-Once 'local text = dialogTable\[row\]\.text' { param($m) "local text = dialogTable[row].text`r`n`t`ttext = mpDecorateVote(row, text)" } 'getDialogEntryText'
Patch-Once "Infinity_SetBackground\('BACKGROUND_DIALOG'\)" { param($m) "Infinity_SetBackground('BACKGROUND_DIALOG')`r`n`t`t`tmpVotedText = nil`r`n`t`t`tmpSuggested = {}" } 'WORLD_DIALOG onOpen'
$wi = $script:text.IndexOf("name `"WORLD_ACTIONBAR`"`r`n")
if ($wi -lt 0) { throw "PST hook 'WORLD_ACTIONBAR': menu not found" }
$ci = $script:text.IndexOf('closeGemMenus(false)', $wi); $oi = $script:text.IndexOf('openGemMenus(false)', $wi)
if ($oi -lt 0 -or $ci -lt 0 -or $ci -le $oi -or ($ci - $wi) -gt 2500) { throw "PST hook 'WORLD_ACTIONBAR': open/close anchors not where expected ($wi/$oi/$ci)" }
$script:text = $script:text.Insert($ci + 'closeGemMenus(false)'.Length, "`r`n`t`t`tInfinity_PopMenu('MP_CHAT_OVERLAY')`r`n`t`t`tInfinity_PopMenu('MP_WORLD_PLAYERS')")
$script:text = $script:text.Insert($oi + 'openGemMenus(false)'.Length, "`r`n`t`t`tif e:IsMultiplayer() then`r`n`t`t`t`tInfinity_PopMenu('MP_CHAT_OVERLAY')`r`n`t`t`t`tInfinity_PushMenu('MP_CHAT_OVERLAY')`r`n`t`t`t`tInfinity_PopMenu('MP_WORLD_PLAYERS')`r`n`t`t`t`tInfinity_PushMenu('MP_WORLD_PLAYERS')`r`n`t`t`tend")
$out = New-Object System.Collections.Generic.List[string]
foreach ($l in ($script:text -split "`r`n")) { $out.Add($l) }
# Self-contained check: build\ may hold only the generated menu and our own placeholder portrait. Anything else would mean game assets got into the mod.
& (Join-Path $PSScriptRoot 'make_placeholder.ps1') -Out (Join-Path $build 'NOPORTLS.BMP') | Out-Null
$extra = @(Get-ChildItem $build -File | Where-Object { $_.Name -notin @('UI.menu', 'NOPORTLS.BMP') })
if ($extra.Count -gt 0) { throw ("build\ contains files that are neither the generated UI nor our placeholder: " + (($extra | ForEach-Object { $_.Name }) -join ', ')) }
[IO.File]::WriteAllLines((Join-Path $build 'UI.menu'), $out, $lat)
"Wrote build\UI.menu : $($out.Count) lines (PST original $($pst.Length), start-screen additions $($btn.Count), mod menus and Lua appended)"
