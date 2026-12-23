-- Passenger Co-Op: multiplayer logic for Planescape: Torment Enhanced Edition.
--
-- Written for this mod. The engine (Torment.exe) fixes the NAMES used below: it calls the update*/clear*/match* functions, reads and
-- writes the plain globals, and fills mp_sessions and the multiplayer table itself. What the functions do is implemented here.
-- Texts come from the game's own string table (uiStrings); nothing is copied from another game's files.
--
-- Contents: 1 string helpers  2 state the engine fills  3 callbacks the engine calls  4 labels for the lobby  5 chat notices
--           6 permissions and game options  7 connection screens  8 chat bar

------------------------------------------------------------------------------------------------------------------------------------
-- 1. string helpers
------------------------------------------------------------------------------------------------------------------------------------
mpTokens = {}
function setStringTokenLua(token, value)
	mpTokens[token] = tostring(value)
end
function removeStringTokenLua(token)
	mpTokens[token] = nil
end
function processStringTokensLua(text)
	for token, value in pairs(mpTokens) do
		local pattern = string.gsub(token, '%p', '%%%0')
		text = string.gsub(text, pattern, function() return value end)
	end
	return text
end
-- a uiStrings entry by name; PST keeps some of them as dialog.tlk numbers, which are resolved (and remembered) here
function getUiString(name)
	local text = uiStrings[name]
	if text == nil then return name end
	if tonumber(text) ~= nil then
		text = Infinity_FetchString(tonumber(text))
		uiStrings[name] = text
	end
	return processStringTokensLua(text)
end
-- "^0xAABBGGRR" colour code from a value that is either 8 hex digits, 6 hex digits or either of them with a 0x in front
function mpColorCode(color)
	local c = string.gsub(tostring(color or ''), '^0[xX]', '')
	if string.len(c) == 6 then c = 'ff'..c end
	if string.len(c) ~= 8 then c = 'FFFFFFFF' end
	return '^0x'..c
end

------------------------------------------------------------------------------------------------------------------------------------
-- 2. state the engine fills
------------------------------------------------------------------------------------------------------------------------------------
multiplayer = {}                        -- the engine adds player[n].permissions, character[n], donebuttonclickable, listentojoin, allowreformparty ...
multiplayerLocalPlayerID = 1            -- 1 = the host
multiplayerFromInGame = false           -- true while the in-game Players screen (not the pre-game lobby) is showing
mulitplayerPreexistingDifficulty = 0    -- (sic) the engine reads this spelling when the host presses Start Game
mpErrorText = -1                        -- strref of the text for MP_ERRORONE / MP_ERRORTWO
mpErrorState = -1
multiplayerInPermission = false
multiplayerInPermissionForPlayer = 0
currentMultiplayerSelectPlayer = nil
selectedCharacter = 1
mpSession = {name = '', save = '', chapter = '', time = '', difficulty = 0}

mpPlayerColors = {'FF7A7AFF', 'FFFFAF7A', 'FF7AFFA3', 'FF57F9FF', 'FFF2F188', 'FFFE97FF'}
mpaPlayers = {}
mpaCharacters = {}
for i = 1, 6 do
	mpaPlayers[i] = {name = '', id = 0, color = mpPlayerColors[i]}
	mpaCharacters[i] = {ready = false, name = '', class = '', player = 1, portrait = 'NOPORTLS', inprogress = false, color = 'FFFFFF'}
end

------------------------------------------------------------------------------------------------------------------------------------
-- 4 (first, because the callbacks use them) labels for the lobby
------------------------------------------------------------------------------------------------------------------------------------
-- a player's name in his colour; hostyou adds "(You)" / "(Host)" (or the grey "Empty" for a free slot)
function getMultiplayerPlayerName(slot, newLine, hostyou)
	local name = mpaPlayers[slot].name
	if name ~= '' then name = mpColorCode(mpaPlayers[slot].color)..name..'^-' end
	local sep = ' '
	if newLine then sep = '\n' end
	if hostyou then
		if slot == multiplayerLocalPlayerID then
			name = name..sep..'^0xFFFFFFFF'..getUiString('MULTIPLAYER_PLAYER_YOU')..'^-'
		elseif slot == 1 then
			name = name..sep..'^0xFFFFFFFF'..getUiString('MULTIPLAYER_PLAYER_HOST')..'^-'
		elseif name == '' then
			name = '^0xFF9B9B9B'..getUiString('MULTIPLAYER_EMPTY_PLAYER')..'^-'
		end
	end
	return name
end
-- a party member's name in his colour, followed by the class (on a new line or after a comma)
function getMultiplayerCharacterName(slot, newLine, withClass)
	local c = mpaCharacters[slot]
	if c.name == '' then return '' end
	local text = mpColorCode(c.color)..c.name..'^-'
	if withClass and c.class ~= '' then
		if newLine then text = text..'\n'..c.class else text = text..', '..c.class end
	end
	return text
end
function getMultiplayerCharacterReadyText(slot)
	local c = mpaCharacters[slot]
	if c.name == '' then return '' end
	if c.ready then return getUiString('MULTIPLAYER_READY_MESSAGE') end
	return getUiString('MULTIPLAYER_NOT_READY_MESSAGE')
end
function getMultiplayerReadyTooltip(slot)
	if mpaCharacters[slot].ready then return getUiString('MULTIPLAYER_READY_BUTTON_ON_TOOLTIP') end
	return getUiString('MULTIPLAYER_READY_BUTTON_OFF_TOOLTIP')
end
function getStartGameButtonTooltip()
	if multiplayer.donebuttonclickable then return '' end
	return getUiString('MULTIPLAYER_CANNOT_START')
end
-- the slot of the n-th player that is actually present (list rows count present players only); -1 when there is none
function getActivePlayerIndex(n)
	local seen = 0
	for slot = 1, #mpaPlayers do
		if mpaPlayers[slot].name ~= '' then
			seen = seen + 1
			if seen == n then return slot end
		end
	end
	return -1
end
function getMultiplayerPlayerPermissionDescription()
	setStringTokenLua('<PLAYER_NAME_1>', getMultiplayerPlayerName(multiplayerInPermissionForPlayer, false, false))
	local text = getUiString('MULTIPLAYER_CAN_PERFORM')
	removeStringTokenLua('<PLAYER_NAME_1>')
	return text
end

------------------------------------------------------------------------------------------------------------------------------------
-- 5. chat notices ("X has joined the game", "Morte is Ready to Start!" ...), sent by the host only
------------------------------------------------------------------------------------------------------------------------------------
function mpNotice(key, tokens)
	for token, value in pairs(tokens) do setStringTokenLua(token, value) end
	local text = getUiString(key)
	for token in pairs(tokens) do removeStringTokenLua(token) end
	Infinity_SendChatMessage(text, true)
end
function mpNoticePlayer(slot, key)
	mpNotice(key, {['<PLAYER_NAME_1>'] = getMultiplayerPlayerName(slot, false, false)})
end
function mpNoticeCharacter(slot, key, withOwner)
	-- "X has added/removed <character, class>" names the owner and the class; the ready notices name just the character
	local tokens = {['<CHARACTER_NAME_1>'] = getMultiplayerCharacterName(slot, false, withOwner)}
	if withOwner then tokens['<PLAYER_NAME_1>'] = getMultiplayerPlayerName(mpaCharacters[slot].player, false, false) end
	mpNotice(key, tokens)
end
-- the host handed a character to another player
function broadcastCharacterControlChange(slot, newPlayer)
	if mpaCharacters[slot].player == newPlayer then return end
	mpNotice('MULTIPLAYER_SLOT_'..slot..'_ASSIGNED_TO', {
		['<PLAYER_NAME_1>'] = getMultiplayerPlayerName(1, false, false),
		['<PLAYER_NAME_2>'] = getMultiplayerPlayerName(newPlayer, false, false)})
end
-- a permission was switched for a player; row = index into multiplayerPermissions
function broadcastPermissionChange(player, row, allowed)
	local key = 'MULTIPLAYER_IS_NOT_PERMITTED'
	if allowed then key = 'MULTIPLAYER_IS_NOW_PERMITTED' end
	mpNotice(key, {
		['<PLAYER_NAME_1>'] = getMultiplayerPlayerName(player, false, true),
		['<PERMISSION>'] = getUiString(multiplayerPermissions[row][1])})
end
-- a game option was switched; slot = index into multiplayerGameOptions
function broadcastOptionChange(slot, enabled)
	if multiplayerLocalPlayerID ~= 1 then return end
	local key = 'MULTIPLAYER_GAME_WILL_NO_LONGER'
	if enabled then key = 'MULTIPLAYER_GAME_WILL_NOW' end
	mpNotice(key, {['<SESSION_RULES>'] = getUiString(multiplayerGameOptions[slot][1])})
end

------------------------------------------------------------------------------------------------------------------------------------
-- 3. callbacks the engine calls
------------------------------------------------------------------------------------------------------------------------------------
function updateMultiplayerPlayerSlot(slot, setting, value)
	local player = mpaPlayers[slot]
	if player == nil then return end
	local before = player[setting]
	if setting == 'name' and multiplayerLocalPlayerID == 1 and before ~= value then
		if before == '' and value ~= '' then
			player[setting] = value
			mpNoticePlayer(slot, 'MULTIPLAYER_HAS_JOINED_THE_GAME')
			return
		elseif before ~= '' and value == '' then
			mpNoticePlayer(slot, 'MULTIPLAYER_HAS_LEFT_THE_GAME')   -- announced while the name is still known
		end
	end
	player[setting] = value
end
function updateMultiplayerCharacterSlot(slot, setting, value)
	local character = mpaCharacters[slot]
	if character == nil then return end
	local before = character[setting]
	character[setting] = value
	if multiplayerLocalPlayerID ~= 1 then return end
	if setting == 'color' and mpIsDefaultColor(before) and not mpIsDefaultColor(value) then
		mpNoticeCharacter(slot, 'MULTIPLAYER_HAS_ADDED', true)
	elseif setting == 'ready' and before == false and value == true then
		mpNoticeCharacter(slot, 'MULTIPLAYER_IS_READY_TO_START', false)
	elseif setting == 'ready' and before == true and value == false then
		mpNoticeCharacter(slot, 'MULTIPLAYER_IS_NO_LONGER_READY', false)
	end
end
-- a character slot that has never been given a real colour still carries the placeholder white
function mpIsDefaultColor(color)
	local c = string.gsub(tostring(color or ''), '^0[xX]', '')
	c = string.lower(c)
	return c == 'ffffff' or c == 'ffffffff'
end
function clearCharacterSlot(slot, announce)
	local character = mpaCharacters[slot]
	if character == nil then return end
	if announce and character.name ~= '' then mpNoticeCharacter(slot, 'MULTIPLAYER_HAS_REMOVED', true) end
	character.ready = false
	character.name = ''
	character.class = ''
	character.portrait = 'NOPORTLS'
	character.inprogress = false
	character.color = 'FFFFFF'
end
function clearPlayerSlot(slot, announce)
	local player = mpaPlayers[slot]
	if player == nil then return end
	if announce and player.name ~= '' then mpNoticePlayer(slot, 'MULTIPLAYER_HAS_LEFT_THE_GAME') end
	player.name = ''
	player.id = 0
end
-- details of the game the lobby belongs to; only the difficulty matters here (the host's Start Game hands it back to the engine)
function updateMultiplayerSessionData(sessionName, saveName, chapterText, timePlayed, difficulty)
	mpSession = {name = sessionName, save = saveName, chapter = chapterText, time = timePlayed, difficulty = difficulty or 0}
	if difficulty ~= nil and difficulty > 0 then mulitplayerPreexistingDifficulty = difficulty end
end
-- (the engine reports which game the session is for; PST:EE has just one)
function matchMultiplayerGameType(gameVersion)
end

------------------------------------------------------------------------------------------------------------------------------------
-- 6. permissions and game options (rows are what the Rules and Game Options dialogs show; [5] is the engine's permission number)
------------------------------------------------------------------------------------------------------------------------------------
multiplayerPermissions = {}
for _, spec in ipairs({{'GOLD', 0}, {'TRAVEL', 1}, {'VIEW', 3}, {'DIALOGUE', 2}, {'PAUSE', 4}}) do
	local key = 'MULTIPLAYER_PERMISSIONS_' .. spec[1]
	table.insert(multiplayerPermissions, {key, key .. '_TOOLTIP', false, false, spec[2]})
end
multiplayerGameOptions = {
	{'LISTEN_JOIN_LABEL',   'LISTEN_JOIN_TOOLTIP',   false, false},
	{'ALLOW_REFORM_LABEL',  'ALLOW_REFORM_TOOLTIP',  false, false},
}

------------------------------------------------------------------------------------------------------------------------------------
-- 7. connection screens
------------------------------------------------------------------------------------------------------------------------------------
connection = {}                         -- the engine puts connection.currentPlayers here (names already in a session)
mp_sessions = {}                        -- the engine fills this with the games it found; entries have name, players, flags, ...
mp_shownSessions = {}                   -- the rows of the join list: {actualIndex = index into mp_sessions}
selectedMp = 0                          -- selected row of mp_shownSessions (0 = none)
selectedIndex = 0                       -- sessionIDString of the selected game, so the selection survives a refresh
passwordReq = 0                         -- set by Infinity_GetPasswordRequired(index)
passwordMp = ''
connectionIsHosting = false
connectionFilterNoPasswords = 0
connectionFilterNoFullGames = 0
connectionPlayerNameEdit = ''
connectionSessionNameEdit = ''
connectionSessionPasswordEdit = ''
connectionPasswordPasswordEdit = ''
connectionNameNameEdit = ''
connectionTCPIPEdit = ''
connectionPasswordProtected = 0
connectionLocalNetworkGame = 0
mpMaxPlayers = 6

-- fill mp_shownSessions from mp_sessions, honouring the two filters; keeps the selection on the same game when it is still listed
function connectionBuildGameList()
	local count = 0
	local keepSelection = false
	for index = 1, #mp_sessions do
		local session = mp_sessions[index]
		if session ~= nil and session['flags'] ~= nil then
			Infinity_GetPasswordRequired(index)
			local hidden = (connectionFilterNoPasswords == 1 and passwordReq ~= 0)
				or (connectionFilterNoFullGames == 1 and session['players'] == mpMaxPlayers)
			if not hidden then
				count = count + 1
				mp_shownSessions[count] = {actualIndex = index, updated_at = session['updated_at']}
				if session['sessionIDString'] == selectedIndex then
					selectedMp = count
					keepSelection = true
				end
			end
		end
	end
	for row = #mp_shownSessions, count + 1, -1 do mp_shownSessions[row] = nil end
	if not keepSelection then selectedMp = 0 end
end
function mpShownSession(row)
	local shown = mp_shownSessions[row]
	if shown == nil then return nil end
	return mp_sessions[shown['actualIndex']]
end
function connectionGetGameName(row)
	local session = mpShownSession(row)
	if session == nil then return '' end
	return session['name']
end
function connectionGetNumPlayers(row)
	local session = mpShownSession(row)
	if session == nil then return 0 end
	return session['players']
end
function gameHasPassword(row)
	if mpShownSession(row) == nil then return '' end
	Infinity_GetPasswordRequired(mp_shownSessions[row]['actualIndex'])
	if passwordReq ~= 0 then return getUiString('YES') end
	return getUiString('NO')
end
function joinGameEnabled()
	if selectedMp <= 0 or mp_shownSessions[selectedMp] == nil or mp_shownSessions[selectedMp]['actualIndex'] == nil then return 0 end
	return 1
end
function chooseNetworkProtocol(number)
	connectionScreen:SelectServiceProvider(number)
end
function mpHasText(text)
	return text ~= nil and string.find(text, '%S') ~= nil
end
function connectionCreateGameClickable()
	local ok = mpHasText(connectionPlayerNameEdit) and mpHasText(connectionSessionNameEdit)
	if connectionPasswordProtected == 1 then ok = ok and mpHasText(connectionSessionPasswordEdit) end
	return ok
end
-- keep a value of the Multiplayer section of the game's settings file
function mpRememberSetting(name, value)
	Infinity_SetINIValue('Multiplayer', name, value)
end
-- the fields of the Create Game dialog start from what was used last time (kept in the game's own settings file); the first time the
-- player name is "Default Player" and the game is named after it
function connectionSetDefaultGameSettings()
	if connectionPlayerNameEdit == '' then
		connectionPlayerNameEdit = Infinity_GetINIString('Multiplayer', 'Player Name', getUiString('MULTIPLAYER_DEFAULT_PLAYER'))
		mpRememberSetting('Player Name', connectionPlayerNameEdit)
	end
	if connectionSessionNameEdit == '' then
		local stored = Infinity_GetINIString('Multiplayer', 'Session Name', '')
		if stored == '' or stored == getUiString('MULTIPLAYER_ENTER_GAME_NAME') then
			stored = connectionPlayerNameEdit.."'s game"
		end
		connectionSessionNameEdit = stored
		mpRememberSetting('Session Name', connectionSessionNameEdit)
	end
	if connectionSessionPasswordEdit == '' then
		local stored = Infinity_GetINIString('Multiplayer', 'Session Password', '')
		if stored == getUiString('MULTIPLAYER_ENTER_GAME_PASSWORD') then stored = '' end   -- the placeholder text is not a password
		connectionSessionPasswordEdit = stored
	end
	if connectionSessionPasswordEdit ~= '' then connectionPasswordProtected = 1 else connectionPasswordProtected = 0 end
	connectionLocalNetworkGame = 1
end

------------------------------------------------------------------------------------------------------------------------------------
-- 8. chat bar
------------------------------------------------------------------------------------------------------------------------------------
mpChatTable = {}                        -- lines that arrived while the chat bar was collapsed (the newest is shown as a short preview)
showMpChat = 0                          -- 1 while the bar is expanded
chatViewed = 1                          -- 0 = unread message waiting (the icon pulses)
mpChatEditOverlay = ''
mpChatEdit = ''
mpChatboxScrollToBottom = nil           -- the engine sets this when a line is added; the scroll callback below consumes it
-- every incoming line comes through here (the engine calls it); the vote and bark code get to see it first
function updateMPChatPreview(message)
	if mpOnChatMessage ~= nil then mpOnChatMessage(message) end
	if showMpChat == 0 then table.insert(mpChatTable, {text = message}) end
end
function updateChatViewed()
	if showMpChat == 0 then chatViewed = 0 end
end
-- scroll callback of the chat text: when a new line asked for it, jump to the bottom; otherwise leave scrolling to the engine
function mpChatboxScroll(top, height, contentHeight)
	if mpChatboxScrollToBottom ~= nil and mpChatboxScrollToBottom ~= 0 and contentHeight > height then
		mpChatboxScrollToBottom = nil
		return height - contentHeight
	end
	if contentHeight <= height then mpChatboxScrollToBottom = nil end
	return nil
end
-- the preview line: shown for about two seconds (displayTime counts down), fading at the end
function getMPMessage()
	local newest = mpChatTable[#mpChatTable]
	if newest ~= nil and newest.displayTime ~= nil then return newest.text end
	return nil
end
function getMPMessageOpacity()
	local newest = mpChatTable[#mpChatTable]
	if newest == nil then return 0 end
	if newest.displayTime == nil then
		newest.displayTime = 500
		Infinity_ScaleToText('mpChatPreview')
		local x, y, w, h = Infinity_GetArea('mpChatPreview')
		Infinity_SetArea('mpChatPreview', x, y, w, h + 16)   -- room for the padding
	end
	if newest.displayTime > 0 then newest.displayTime = newest.displayTime - 4 end
	if newest.displayTime > 255 then return 255 end
	return newest.displayTime
end
function getChatIconOpacity()
	if chatViewed == 1 then return 255 end
	return (math.sin(Infinity_GetFrameCounter() / 15) / 2 + 0.5) * 255
end
function getChatBarTooltip()
	if showMpChat == 0 then return getUiString('MULTIPLAYER_CHAT_BAR_COLLAPSED') end
	return getUiString('MULTIPLAYER_CHAT_BAR_EXPANDED')
end
-- the input line grows with its text; the box behind it and the handle below follow
function resizeMpEditBox()
	Infinity_ScaleToText('mpChatEdit')
	local x, y, w, h = Infinity_GetArea('mpChatEdit')
	local margin = 20
	if h + margin < 42 then h = 42 - margin end
	Infinity_SetArea('mpChatEdit', x, y, w, h)
	Infinity_SetArea('mpChatEditBackground', nil, nil, nil, h + margin)
	Infinity_SetArea('mpChatHandle', nil, y + h + margin / 2, nil, nil)
end
