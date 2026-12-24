// SPDX-License-Identifier: GPL-2.0-or-later
// Reform Party with the big party (pure, no engine): the UI.MENU menu 'WORLD_PICKPARTY' has six portrait slots, index 0..5 into
// CScreenWorld's pick list (the party but the Nameless One, then whoever wants to join: +0xAC8, room for 10 ids, count
// +0xAF0; lin CScreenWorld::ResetPickParty 428F80, GetPickPartyCharacterId 42B460, RemovePickPartyCharacterId 42B510
// compares all 10). A party of nine has eight others, and somebody may be asking to join: nine slots.
// PickPartyLayout adds slots 6..8 and names every item; the menu's own Lua (pstfPickLayout, each frame) places them: seven
// places, more once the list is longer. Where the screen is wide enough the slots keep the engine's size and spacing (its last
// step, 84 px, goes on to the right) and the Remove/Done buttons, the confirm panel and the texts follow the row by the engine's own gap.
// On a narrower screen the row ends beside the buttons and the slots shrink to fit, in their own shape.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace pstf::party {

constexpr int kPickMaxSlots = 9, kPickMinPlaces = 7;

// PSTF_MoveItem takes an item's click shape along; the menu is 1024 px wide, centred, so x may lie outside it.
inline constexpr const char* kPickLua = R"LUA(
pstfPickKey = nil
function pstfPickPlaces()
	local n = 7
	for k = 7, 8 do
		if worldScreen:GetPickPartyCharacterId(k) ~= -1 then n = k + 1 end
	end
	return n
end
function pstfPickShown(k) return k < pstfPickPlaces() end
-- n places on a screen sw wide: the row's left edge, the step from slot to slot, a slot's width and height, the buttons' x
function pstfPickRow(n, sw)
	local x = {252, 334, 417, 501, 585, 669}
	local last = x[6] + 84 * (n - 6)          -- the engine's own spacing goes on
	local w = last + 80 + 96 + 145 + 34       -- its gap to the buttons, their width, its right margin
	local v = math.min(w, sw)
	local left = math.floor(512 - v / 2)
	if v == w then return left + 252, (last - 252) / (n - 1), 80, 63, left + w - 179 end
	local bx = left + v - 179
	local step = math.min(84, (bx - 12 - (left + 252) + 4) / n)
	local sw1 = math.floor(step) - 4
	return left + 252, step, sw1, math.floor(63 * sw1 / 80 + 0.5), bx
end
function pstfPickLayout()
	local sw = Infinity_GetScreenSize()
	local n = pstfPickPlaces()
	local key = sw .. ' ' .. n
	if key == pstfPickKey then return false end
	pstfPickKey = key
	local put = PSTF_MoveItem or Infinity_SetArea
	local x0, step, w, h, bx = pstfPickRow(n, sw)
	local y = 5 + math.floor((63 - h) / 2)
	for k = 0, 8 do
		if k < n then
			local x = x0 + math.floor(k * step + 0.5)
			put('pstfPickBg' .. k, x, y, w, h)
			put('pstfPickPic' .. k, x + 2, y + 2, w - 4, h - 4)
		end
	end
	local stop = x0 + math.floor((n - 1) * step + 0.5) + w
	for i = 1, 4 do put('pstfPickBtn' .. i, bx, i % 2 == 1 and 3 or 40, 145, 39) end
	local mid = math.floor((x0 + stop) / 2)
	put('pstfPickPanel', x0 - 12, 1, stop + 8 - (x0 - 12), 83)
	put('pstfPickHelp', mid - 293 + 8, 72, 586, 10)
	put('pstfPickSure', mid - 254 - 2, 7, 508, 73)
	return false
end
)LUA";

namespace pick_detail {

// One top-level item of a menu body: its text from the start of its keyword line to after its closing brace's line.
struct Item {
  size_t begin = 0, end = 0;
};

// The matching '}' of the '{' at `open`, skipping "..." strings and `...` Lua blocks; npos if unbalanced.
inline size_t MatchBrace(const std::string& s, size_t open) {
  int depth = 0;
  for (size_t i = open; i < s.size(); ++i) {
    const char c = s[i];
    if (c == '"' || c == '`') {
      const size_t close = s.find(c, i + 1);
      if (close == std::string::npos) return std::string::npos;
      i = close;
    } else if (c == '{') {
      ++depth;
    } else if (c == '}' && --depth == 0) {
      return i;
    }
  }
  return std::string::npos;
}

// The items directly inside the menu body (open..close are the menu's braces).
inline std::vector<Item> Items(const std::string& s, size_t open, size_t close) {
  std::vector<Item> out;
  for (size_t i = open + 1; i < close; ++i) {
    const char c = s[i];
    if (c == '"' || c == '`') {
      const size_t q = s.find(c, i + 1);
      if (q == std::string::npos || q > close) break;
      i = q;
    } else if (c == '{') {
      const size_t m = MatchBrace(s, i);
      if (m == std::string::npos || m > close) break;
      // the item keyword sits on its own line before the brace: the item starts at the line before the brace's line
      size_t line = s.rfind('\n', i);
      line = line == std::string::npos ? 0 : line;
      size_t kw = line > 0 ? s.rfind('\n', line - 1) : std::string::npos;
      kw = kw == std::string::npos ? 0 : kw + 1;
      size_t end = s.find('\n', m);
      end = end == std::string::npos ? m + 1 : end + 1;
      out.push_back({kw, end});
      i = m;
    }
  }
  return out;
}

inline void ReplaceAll(std::string& s, const std::string& from, const std::string& to) {
  for (size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + to.size())) s.replace(at, from.size(), to);
}

}  // namespace pick_detail

// UI.MENU with nine slots in Reform Party, or `ui` itself (and *why set) when the menu is not the engine's six-slot one.
inline std::string PickPartyLayout(const std::string& ui, std::string* why) {
  using namespace pick_detail;
  auto fail = [&](const char* w) {
    if (why) *why = w;
    return ui;
  };
  const size_t name = ui.find("name 'WORLD_PICKPARTY'");
  if (name == std::string::npos) return fail("no WORLD_PICKPARTY menu");
  const size_t open = ui.rfind('{', name);
  const size_t close = open == std::string::npos ? std::string::npos : MatchBrace(ui, open);
  if (close == std::string::npos || close < name) return fail("WORLD_PICKPARTY braces do not match");
  const std::string own = ui.substr(open, close - open);
  if (own.find("GetPickPartyPortrait(6)") != std::string::npos) return fail("the menu already has a seventh slot");
  if (own.find("size 1024 85") == std::string::npos) return fail("the menu has no size line");
  const std::vector<Item> items = Items(ui, open, close);
  auto named = [](const std::string& t, const std::string& n, const std::string& more = "") {
    const size_t brace = t.find('{');
    return t.substr(0, brace + 1) + "\n\t\tname \"pstfPick" + n + "\"" + more + t.substr(brace + 1);
  };
  std::string out, label5, button5;
  size_t at = 0;
  int labels = 0, buttons = 0, shrt = 0;
  for (const Item& it : items) {
    std::string t = ui.substr(it.begin, it.end - it.begin);
    out += ui.substr(at, it.begin - at);
    if (!at) out += "\tlabel\n\t{\n\t\tarea 0 0 1 1\n\t\tenabled \"pstfPickLayout()\"\n\t}\n";
    at = it.end;
    bool last = false;
    for (int k = 0; k < 6; ++k) {
      const std::string n = "(" + std::to_string(k) + ")";
      if (t.find("getPickBackground" + n) != std::string::npos) {
        if (k == 5) label5 = t;
        t = named(t, "Bg" + std::to_string(k)), ++labels;
        break;
      }
      if (t.find("GetPickPartyPortrait" + n) != std::string::npos) {
        if (k == 5) button5 = t, last = true;
        t = named(t, "Pic" + std::to_string(k)), ++buttons;
        break;
      }
    }
    if (t.find("bam SHRTBUTT") != std::string::npos) t = named(t, "Btn" + std::to_string(++shrt));
    else if (t.find("REFCONF") != std::string::npos) t = named(t, "Panel");
    else if (t.find("REFORM_HELP_NORMAL") != std::string::npos) t = named(t, "Help");
    else if (t.find("CONFIRM_REMOVE_NORMAL") != std::string::npos) t = named(t, "Sure");
    out += t;
    if (!last) continue;
    for (int k = 6; k < kPickMaxSlots; ++k) {
      const std::string n = std::to_string(k), shown = "\n\t\tenabled \"pstfPickShown(" + n + ")\"";
      std::string l = label5, b = button5;
      ReplaceAll(l, "(5)", "(" + n + ")");
      ReplaceAll(b, "(5)", "(" + n + ")");
      out += named(l, "Bg" + n, shown) + named(b, "Pic" + n, shown);
    }
  }
  if (labels != 6 || buttons != 6 || label5.empty()) return fail("a slot's label or button is missing");
  if (shrt != 4) return fail("the menu does not have its four buttons");
  out.append(ui, at, std::string::npos);
  // the Lua goes in front of the menu
  const size_t head = out.rfind("menu", out.find("name 'WORLD_PICKPARTY'"));
  if (head == std::string::npos || (head && out[head - 1] != '\n')) return fail("the menu's first line is not the engine's");
  out.insert(head, "`" + std::string(kPickLua) + "`\n");
  if (why) why->clear();
  return out;
}

}  // namespace pstf::party
