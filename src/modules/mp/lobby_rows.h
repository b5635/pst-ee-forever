// SPDX-License-Identifier: GPL-2.0-or-later
// The multiplayer lobby with nine characters (pure): mp_ui.menu (PassCoop's text, data/mp) has six rows of 89 px in the panel at
// 44,90 626x566. LobbyLayout makes nine of them, 59 px apart: a smaller face, name and class on one line with the player under
// it, a smaller Ready box. Every row keeps its own items and Lua; rows 7 to 9 are row 6 renumbered. Unit test: test_mp.cpp.
#pragma once

#include <cstdlib>
#include <string>

#include "modules/party/pick_party.h"

namespace pstf::mp {

constexpr int kLobbyRows = 9, kLobbyTop = 118, kLobbyOldStep = 89, kLobbyStep = 59, kLobbyRowH = 56;

struct LobbyItem {
  int x, y, w, h;      // PassCoop's area, y from its row's top
  int nx, ny, nw, nh;  // ours
};
inline constexpr LobbyItem kLobbyItems[] = {
    {50, 0, 614, 85, 50, 0, 614, kLobbyRowH},  // the row's ground
    {56, 3, 62, 79, 56, 2, 42, 52},            // the face's black square
    {56, 3, 62, 2, 56, 2, 42, 2},              // ... and its four edges
    {56, 80, 62, 2, 56, 52, 42, 2},
    {56, 3, 2, 79, 56, 2, 2, 52},
    {116, 3, 2, 79, 96, 2, 2, 52},
    {58, 5, 58, 75, 58, 4, 38, 48},            // the face
    {126, 6, 250, 52, 106, 4, 276, 24},        // name, class
    {126, 58, 250, 22, 106, 29, 276, 22},      // player
    {388, 26, 150, 34, 388, 11, 150, 34},      // Change Player
    {566, 8, 44, 44, 584, 2, 28, 28},          // Ready box and its click
    {540, 56, 116, 22, 540, 32, 116, 22},      // Ready text
};

// What the added rows need in the lobby's Lua, after the menu text ran: their data, and the host's "slot N given to" line.
inline std::string LobbyRowsLua() {
  return R"LUA(
for i = 7, 9 do
	mpaCharacters[i] = {ready = false, name = '', class = '', player = 1, portrait = 'NOPORTLS', inprogress = false, color = 'FFFFFF'}
	local key = 'MULTIPLAYER_SLOT_' .. i .. '_ASSIGNED_TO'
	if uiStrings[key] == nil then
		uiStrings[key] = string.gsub(getUiString('MULTIPLAYER_SLOT_6_ASSIGNED_TO'), '6', tostring(i))
	end
end
)LUA";
}

// `ui` = mp_ui.menu. Unchanged, with *why set, when the lobby is not the one we know.
inline std::string LobbyLayout(const std::string& ui, std::string* why) {
  using namespace party::pick_detail;
  auto fail = [&](const char* w) {
    if (why) *why = w;
    return ui;
  };
  const size_t name = ui.find("name 'MP_LOBBY'");
  if (name == std::string::npos) return fail("no MP_LOBBY menu");
  const size_t open = ui.rfind('{', name), close = open == std::string::npos ? open : MatchBrace(ui, open);
  if (close == std::string::npos || close < name) return fail("MP_LOBBY braces do not match");
  std::string out, row6;
  size_t at = 0, after6 = 0;
  int moved = 0;
  for (const Item& it : Items(ui, open, close)) {
    std::string t = ui.substr(it.begin, it.end - it.begin);
    out += ui.substr(at, it.begin - at);
    at = it.end;
    const size_t s = t.find("mpSlotUsed("), a = t.find("area ");
    if (s != std::string::npos && a != std::string::npos) {
      const int row = std::atoi(t.c_str() + s + 11);
      int v[4] = {};
      const char* p = t.c_str() + a + 5;
      for (int& n : v) {
        char* end = nullptr;
        n = static_cast<int>(std::strtol(p, &end, 10));
        p = end;
      }
      const LobbyItem* hit = nullptr;
      for (const LobbyItem& k : kLobbyItems)
        if (k.x == v[0] && k.y == v[1] - kLobbyTop - kLobbyOldStep * (row - 1) && k.w == v[2] && k.h == v[3]) hit = &k;
      if (row < 1 || row > 6 || !hit) return fail("a character row is not where it was");
      auto place = [&](std::string item, int r) {
        const std::string area = "area " + std::to_string(hit->nx) + " " + std::to_string(kLobbyTop + kLobbyStep * (r - 1) + hit->ny) + " " +
                                 std::to_string(hit->nw) + " " + std::to_string(hit->nh);
        item.replace(a, static_cast<size_t>(p - t.c_str()) - a, area);
        ReplaceAll(item, "getMultiplayerCharacterName(" + std::to_string(r) + ", true, true)",
                   "getMultiplayerCharacterName(" + std::to_string(r) + ", false, true)");
        return item;
      };
      if (row == 6) {
        // the row's number in its Lua: "(6)", "(6,", "[6]", "6 ~= 1"
        for (int r = 7; r <= kLobbyRows; ++r) {
          std::string c = t;
          const std::string n = std::to_string(r);
          const size_t body = static_cast<size_t>(p - t.c_str());
          std::string rest = c.substr(body);
          ReplaceAll(rest, "(6)", "(" + n + ")");
          ReplaceAll(rest, "(6,", "(" + n + ",");
          ReplaceAll(rest, "[6]", "[" + n + "]");
          ReplaceAll(rest, "6 ~= 1", n + " ~= 1");
          row6 += place(c.substr(0, body) + rest, r);
        }
      }
      t = place(t, row);
      ++moved;
      out += t;
      if (row == 6) after6 = out.size();
      continue;
    }
    out += t;
  }
  if (moved != 6 * 13) return fail("the character rows do not have their 13 items");
  out.append(ui, at, std::string::npos);
  out.insert(after6, row6);
  out += "\n`" + LobbyRowsLua() + "`\n";
  if (why) why->clear();
  return out;
}

}  // namespace pstf::mp
