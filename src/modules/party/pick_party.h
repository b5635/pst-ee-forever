// SPDX-License-Identifier: GPL-2.0-or-later
// Reform Party with 8 (pure, no engine): the UI.MENU menu 'WORLD_PICKPARTY' has six portrait slots, index 0..5 into
// CScreenWorld's pick list (the party but the Nameless One, then whoever wants to join: +0xAC8, room for 10 ids, count
// +0xAF0; lin CScreenWorld::ResetPickParty 428F80, GetPickPartyCharacterId 42B460, RemovePickPartyCharacterId 42B510
// compares all 10). An 8-member party has seven others, so the seventh could be neither seen nor removed there.
// PickPartyLayout adds slots 6.. as copies of slot 5 and lays all of them out again, left of the Remove/Done buttons.
// Seven slots: the seven companions. The Nameless One is never in the list, and with every companion in the party
// nobody is left to ask to join, so an eighth (joiner) slot would always stand empty.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace pstf::party {

// The menu's slots: label at x, its button 2 px right (the engine's own layout: 252/254, 334/336, ... 83-84 px apart).
// The last of `slots` 80 px slots 83 px apart ends at 827, before the buttons at 845 (the menu is 1024 wide): eight start
// at x 166, seven at 249 (the engine's first slot is at 252).
constexpr int kPickMaxSlots = 8, kPickFirstX = 166, kPickStep = 83, kPickButtonDx = 2;
constexpr int PickSlotX(int slot, int slots) { return kPickFirstX + kPickStep * (kPickMaxSlots - slots + slot); }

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

// The item's "area X ..." line gets x.
inline bool SetAreaX(std::string& item, int x) {
  const size_t a = item.find("area ");
  if (a == std::string::npos) return false;
  size_t from = a + 5;
  while (from < item.size() && item[from] == ' ') ++from;
  size_t to = from;
  while (to < item.size() && (item[to] == '-' || (item[to] >= '0' && item[to] <= '9'))) ++to;
  if (to == from) return false;
  item.replace(from, to - from, std::to_string(x));
  return true;
}

inline void ReplaceAll(std::string& s, const std::string& from, const std::string& to) {
  for (size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + to.size())) s.replace(at, from.size(), to);
}

}  // namespace pick_detail

// `ui` = UI.MENU; `slots` = portrait slots wanted (the companions: the Nameless One is never in the list). Returns `ui` unchanged (and `why`) when the menu is not the engine's six-slot one or `slots` <= 6.
inline std::string PickPartyLayout(const std::string& ui, int slots, std::string* why) {
  using namespace pick_detail;
  auto fail = [&](const char* w) {
    if (why) *why = w;
    return ui;
  };
  if (slots <= 6) return fail("six slots or fewer: the engine's menu");
  if (slots > kPickMaxSlots) return fail("more than eight slots do not fit left of the buttons");
  const size_t name = ui.find("name 'WORLD_PICKPARTY'");
  if (name == std::string::npos) return fail("no WORLD_PICKPARTY menu");
  const size_t open = ui.rfind('{', name);
  const size_t close = open == std::string::npos ? std::string::npos : MatchBrace(ui, open);
  if (close == std::string::npos || close < name) return fail("WORLD_PICKPARTY braces do not match");
  const std::vector<Item> items = Items(ui, open, close);
  // slot k = its label (getPickBackground(k)) and its button (GetPickPartyPortrait(k)), in that order
  std::vector<int> label(6, -1), button(6, -1);
  for (size_t i = 0; i < items.size(); ++i) {
    const std::string t = ui.substr(items[i].begin, items[i].end - items[i].begin);
    for (int k = 0; k < 6; ++k) {
      const std::string n = "(" + std::to_string(k) + ")";
      if (t.find("getPickBackground" + n) != std::string::npos) label[k] = static_cast<int>(i);
      if (t.find("GetPickPartyPortrait" + n) != std::string::npos) button[k] = static_cast<int>(i);
    }
    if (t.find("GetPickPartyPortrait(6)") != std::string::npos) return fail("the menu already has a seventh slot");
  }
  for (int k = 0; k < 6; ++k)
    if (label[k] < 0 || button[k] < 0) return fail("a slot's label or button is missing");
  std::string out;
  size_t at = 0;
  for (size_t i = 0; i < items.size(); ++i) {
    out.append(ui, at, items[i].begin - at);
    std::string t = ui.substr(items[i].begin, items[i].end - items[i].begin);
    for (int k = 0; k < 6; ++k) {
      if (static_cast<int>(i) == label[k] && !SetAreaX(t, PickSlotX(k, slots))) return fail("a label has no area");
      if (static_cast<int>(i) == button[k] && !SetAreaX(t, PickSlotX(k, slots) + kPickButtonDx)) return fail("a button has no area");
    }
    out += t;
    at = items[i].end;
    if (static_cast<int>(i) == button[5]) {
      const std::string l5 = ui.substr(items[label[5]].begin, items[label[5]].end - items[label[5]].begin);
      const std::string b5 = ui.substr(items[button[5]].begin, items[button[5]].end - items[button[5]].begin);
      for (int k = 6; k < slots; ++k) {
        std::string l = l5, b = b5;
        ReplaceAll(l, "(5)", "(" + std::to_string(k) + ")");
        ReplaceAll(b, "(5)", "(" + std::to_string(k) + ")");
        SetAreaX(l, PickSlotX(k, slots));
        SetAreaX(b, PickSlotX(k, slots) + kPickButtonDx);
        out += l + b;
      }
    }
  }
  out.append(ui, at, std::string::npos);
  if (why) why->clear();
  return out;
}

}  // namespace pstf::party
