// SPDX-License-Identifier: GPL-2.0-or-later
// What of PassCoop's world HUD Forever moves (mp_ui.menu stays as the builder made it; the text is changed in memory):
//  - the Players button leaves the world screen for the options screen (ESC_MENU, top right corner);
//  - the chat bar can be dragged by a tab like the combat log's (MOVETAB), its place kept in Baldur.lua
//    ('PST Forever' / 'Chat Right|Chat Top': distance from the screen's right and top edge);
//  - guests may pause and resume: the host's game gives each player permission 4 (PAUSING) once, as they join (the engine starts them
//    with permission 7 only). The host can still take it away on the Players screen.
// Pure; unit test test_mp.cpp, in game tools\mp\test_play.ps1 (M7) and test_turns.ps1 (T5).
#pragma once
#include <string>

namespace pstf::mp {

inline constexpr int kChatWidth = 300, kChatBar = 42, kChatPreview = 75, kChatOpen = 190;  // the overlay: bar, with a line under it, opened

// Without the backticks (the unit test runs it as it is). After BarkLua: mpPlayersCueOpacity is the clock of the chat lines over heads.
inline std::string HudLua() {
  return "mpChat = {}\n"
         "local chatW, chatPreview, chatOpen = " + std::to_string(kChatWidth) + ", " + std::to_string(kChatPreview) + ", " + std::to_string(kChatOpen) + "\n"
         R"LUA(local function chatClamp(v, hi) return math.max(0, math.min(v, math.max(0, hi))) end
-- the menu hangs at the top right corner: its offset is minus the distance from the right edge, and the distance from the top
function mpChatPlace()
	local c = mpChat
	if not c.right then
		c.right = tonumber(Infinity_GetINIValue('PST Forever', 'Chat Right', 120)) or 120
		c.top = tonumber(Infinity_GetINIValue('PST Forever', 'Chat Top', 0)) or 0
	end
	if c.movedAt and Infinity_GetClockTicks() - c.movedAt >= 400 then
		c.movedAt = nil
		Infinity_SetINIValue('PST Forever', 'Chat Right', math.floor(c.right))
		Infinity_SetINIValue('PST Forever', 'Chat Top', math.floor(c.top))
	end
	local sw, sh = Infinity_GetScreenSize()
	local x = -math.floor(chatClamp(c.right, sw - chatW))
	local y = math.floor(chatClamp(c.top, sh - (showMpChat == 1 and chatOpen or chatPreview)))
	if x ~= c.x or y ~= c.y then
		c.x, c.y = x, y
		Infinity_SetOffset('MP_CHAT_OVERLAY', x, y)
	end
	return true
end
function mpChatDrag(dx, dy)
	local c = mpChat
	mpChatPlace()
	local sw, sh = Infinity_GetScreenSize()
	c.right = chatClamp(c.right - dx, sw - chatW)
	c.top = chatClamp(c.top + dy, sh - (showMpChat == 1 and chatOpen or chatPreview))
	c.movedAt = Infinity_GetClockTicks()
	mpChatPlace()
end
-- asked for every drawn frame on the world screen; draws nothing
function mpHudWatch()
	mpPlayersCueOpacity()
	mpGivePause()
	if not mpPlayersCue() then
		mpCueSince, mpCueSaid = nil, nil
	elseif not mpCueSince then
		mpCueSince = Infinity_GetClockTicks()
	elseif not mpCueSaid and Infinity_GetClockTicks() - mpCueSince >= 5000 then
		mpCueSaid = true
		Infinity_DisplayString(pstfTx(e:IsHosting() and 'mp.no_character_host' or 'mp.no_character_guest'))
	end
	return false
end
-- pausing for everyone who joined, once: the host may take it away again
mpPauseGiven = {}
function mpGivePause()
	if not e:IsHosting() then return end
	for p = 2, #mpaPlayers do
		local who = mpaPlayers[p]
		local key = who.name ~= '' and (tostring(who.id) .. ' ' .. who.name) or nil
		if key == nil then
			mpPauseGiven[p] = nil
		elseif mpPauseGiven[p] ~= key then
			local flags = multiplayer.player[p] and multiplayer.player[p].permissions
			if flags ~= nil then
				mpPauseGiven[p] = key
				if not (flags[4] or flags['4']) then multiplayerScreen:OnPermissionButtonClick(p - 1, 4) end
			end
		end
	end
end
local startOnOpen = mpStartOnOpen
function mpStartOnOpen(...) -- back at the main menu: the next game's players are new
	mpPauseGiven = {}
	return startOnOpen(...)
end
)LUA";
}

struct HudEdit {
  std::string text, why;  // why: "" = all of it is in
};

inline HudEdit MoveHud(const std::string& ui) {
  HudEdit r{ui, ""};
  std::string& t = r.text;
  const auto swap = [&](size_t from, const std::string& a, const std::string& b, const char* what) {
    const size_t p = from == std::string::npos ? from : t.find(a, from);
    if (p == std::string::npos) return void(r.why += (r.why.empty() ? "" : ", ") + std::string(what));
    t.replace(p, a.size(), b);
  };
  const std::string nl = t.find("\r\n") != std::string::npos ? "\r\n" : "\n";
  // the button's menu: only what is asked for every frame is left, and PassCoop's debug line
  const size_t players = t.find("name 'MP_WORLD_PLAYERS'");
  const size_t cue = players == std::string::npos ? players : t.find("\tlabel", players);
  const size_t debug = cue == std::string::npos ? cue : t.find("\tlabel", cue + 1);
  const size_t button = debug == std::string::npos ? debug : t.find("\tbutton", debug);
  const size_t end = button == std::string::npos ? button : t.find("\n}", button);
  if (end == std::string::npos) {
    r.why = "the Players button";
  } else {
    t.erase(button, end + 1 - button);
    t.replace(cue, debug - cue, "\tlabel" + nl + "\t{" + nl + "\t\tenabled \"mpHudWatch()\"" + nl + "\t\tarea 0 0 1 1" + nl + "\t\tignoreEvents" + nl + "\t}" + nl);
  }
  const size_t chat = t.find("name \"MP_CHAT_OVERLAY\"");
  swap(chat, "enabled \"e:IsMultiplayer()\"", "enabled \"e:IsMultiplayer() and mpChatPlace()\"", "the chat bar's place");
  const size_t bar = chat == std::string::npos ? chat : t.find("\tbutton", chat);
  swap(bar, "area 0 0 300 42", "area 0 0 240 42", "the chat bar's click");
  const size_t preview = bar == std::string::npos ? bar : t.find("name \"mpChatPreview\"", bar);
  const size_t at = preview == std::string::npos ? preview : t.rfind("\tlabel", preview);
  if (at == std::string::npos) r.why += (r.why.empty() ? "" : ", ") + std::string("the chat bar's tab");
  else
    t.insert(at, "\thandle" + nl + "\t{" + nl + "\t\tname \"mpChatTab\"" + nl + "\t\tarea 244 13 50 16" + nl + "\t\tmosaic \"MOVETAB\"" + nl +
                     "\t\tactionDrag \"mpChatDrag(motionX, motionY)\"" + nl + "\t}" + nl);
  return r;
}

// UI.MENU: the Players button on the options screen of a multiplayer game. "" = no such screen.
inline std::string AddPlayersButton(const std::string& ui) {
  const size_t at = ui.find("name \"ESC_MENU\"");
  for (size_t p = at == std::string::npos ? at : ui.find("\n}", at); p != std::string::npos; p = ui.find("\n}", p + 1)) {
    const char c = p + 2 < ui.size() ? ui[p + 2] : '\n';
    if (c != '\n' && c != '\r') continue;
    std::string t = ui;
    t.insert(p, "\n\tbutton -- pst_forever: players, permissions and who plays whom\n\t{\n\t\tname \"PSTF_PLAYERS_BUTTON\"\n"
                "\t\tenabled \"e:IsMultiplayer() and not optionsFromStart()\"\n\t\tarea 890 68 104 102\n\t\tbam OPTBUTT\n\t\tsequence 0\n"
                "\t\ttext lua \"pstfTx('mp.players')\"\n\t\ttext style \"button\"\n\t\ttext point 16\n\t\tpad 16 16 16 16\n"
                "\t\ttooltip lua \"pstfTx('mp.players_tip')\"\n\t\taction \"e:GetActiveEngine():OnLeftPanelButtonClick(8)\"\n\t}");
    return t;
  }
  return "";
}

// UI.MENU: the game-over box. In a multiplayer game it asks for two texts by Baldur's Gate's numbers (19377 for the host, 11331 for a
// guest), which are lines of a zombie's dialogue in Torment: it shows the reason the engine gave, as alone. "" = no such code.
inline std::string FixDeathText(const std::string& ui) {
  std::string t = ui;
  const size_t at = t.find("function worldDeathText()");
  const size_t end = at == std::string::npos ? at : t.find("function worldDeathQuitText()", at);
  if (end == std::string::npos) return "";
  int n = 0;
  for (const char* bad : {"Infinity_FetchString(11331)", "Infinity_FetchString(19377)"}) {
    const size_t p = t.find(bad, at);
    if (p == std::string::npos || p > end) continue;
    t.replace(p, 27, "(worldDeathStr == 0xffffffff and '' or Infinity_FetchString(worldDeathStr))");
    ++n;
  }
  return n == 2 ? t : "";
}

}  // namespace pstf::mp
