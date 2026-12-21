// SPDX-License-Identifier: GPL-2.0-or-later
// Reform Party with 8 (pure, no engine): the UI.MENU menu 'WORLD_PICKPARTY' has six portrait slots, index 0..5 into
// CScreenWorld's pick list (the party but the Nameless One, then whoever wants to join: +0xAC8, room for 10 ids, count
// +0xAF0; lin CScreenWorld::ResetPickParty 428F80, GetPickPartyCharacterId 42B460, RemovePickPartyCharacterId 42B510
// compares all 10). An 8-member party has seven others, so the seventh could be neither seen nor removed there.
// PickPartyLayout keeps the engine's six slot positions exactly where the menu's art, help text and confirm panel
// expect them (252 334 417 501 585 669, the engine's own spacing) and adds slots 6.. by continuing its last step
// (84) to the right; the Remove/Done buttons then move right of the row by the engine's own gap, the menu grows
// to hold them, and the confirm panel / help text stretch to cover the row. Seven slots: the seven companions.
// The Nameless One is never in the list, and with every companion in the party nobody is left to ask to join, so
// an eighth (joiner) slot would always stand empty.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace pstf::party {

// The engine's six slot labels: label x, its button 2 px right, at the engine's own x (82-84 px apart).
constexpr int kPickMaxSlots = 8, kPickButtonDx = 2, kPickSlotW = 80;
constexpr int kPickEngineX[6] = {252, 334, 417, 501, 585, 669};
// The extra slots continue the engine's last step (669 - 585 = 84) to the right.
constexpr int kPickExtraStep = 84;
// The engine's own gap between the row's end and the buttons (845 - 749), and the menu's right margin
// (1024 - 845 - 145 = 34). With a 7th/8th slot the row ends further right, so the buttons, the menu's width,
// the confirm panel and the help text all follow the row instead of the other way round: the old layout
// re-stretched the whole row leftwards (uniform 83 px, right-aligned at 827), which left the six engine slots
// off the positions the menu is drawn for and pushed the extra slot against the buttons.
constexpr int kPickGap = 96, kPickButtonW = 145, kPickMenuRightMargin = 34;

// Slot k's label x: the engine's own for 0..5, then continued right past the last one (753, 837).
constexpr int PickSlotX(int slot, int slots) {
  (void)slots;
  return slot < 6 ? kPickEngineX[slot] : kPickEngineX[5] + kPickExtraStep * (slot - 5);
}
// The row's right edge, the button x and the menu's width for `slots` slots (the vanilla six-slot menu
// reproduces itself: 749, 845, 1024).
constexpr int PickRowEnd(int slots) { return PickSlotX(slots - 1, slots) + kPickSlotW; }
constexpr int PickButtonX(int slots) { return PickRowEnd(slots) + kPickGap; }
constexpr int PickMenuW(int slots) { return PickButtonX(slots) + kPickButtonW + kPickMenuRightMargin; }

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

// The item's "area a b c d" line gets its `field`-th number replaced by `value` (0 = x, 2 = width); false if the
// item has no area or the field is past its last number.
inline bool SetAreaField(std::string& item, int field, int value) {
  const size_t a = item.find("area ");
  if (a == std::string::npos) return false;
  size_t p = a + 5;
  for (int f = 0; f <= field;) {
    while (p < item.size() && item[p] == ' ') ++p;
    if (p >= item.size()) return false;
    const size_t from = p;
    if (item[p] == '-') ++p;
    const size_t d0 = p;
    while (p < item.size() && item[p] >= '0' && item[p] <= '9') ++p;
    if (p == d0) return false;
    if (f == field) {
      item.replace(from, p - from, std::to_string(value));
      return true;
    }
    ++f;
  }
  return false;
}

inline bool SetAreaX(std::string& item, int x) { return SetAreaField(item, 0, x); }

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
  // The row follows the engine's own positions; everything the row pushes out (buttons, menu width, confirm
  // panel, help text) moves with it, all-or-nothing so a menu nobody can parse stays untouched.
  const int rowEnd = PickRowEnd(slots), buttonX = PickButtonX(slots), menuW = PickMenuW(slots);
  const int rowCenter = (kPickEngineX[0] + rowEnd) / 2;
  std::vector<std::string> out_t(items.size());
  bool sizeDone = false;
  int shrt = 0, reconf = 0, help = 0, confirm = 0;
  for (size_t i = 0; i < items.size(); ++i) {
    std::string t = ui.substr(items[i].begin, items[i].end - items[i].begin);
    for (int k = 0; k < 6; ++k) {
      if (static_cast<int>(i) == label[k] && !SetAreaX(t, PickSlotX(k, slots))) return fail("a label has no area");
      if (static_cast<int>(i) == button[k] && !SetAreaX(t, PickSlotX(k, slots) + kPickButtonDx)) return fail("a button has no area");
    }
    if (t.find("bam SHRTBUTT") != std::string::npos) {
      if (!SetAreaField(t, 0, buttonX)) return fail("a button has no area");
      ++shrt;
    }
    if (t.find("REFCONF") != std::string::npos) {
      if (!SetAreaField(t, 2, rowEnd + 8 - 240)) return fail("the confirm panel has no area");
      ++reconf;
    }
    if (t.find("REFORM_HELP_NORMAL") != std::string::npos) {
      if (!SetAreaField(t, 0, rowCenter + 8 - 293)) return fail("the help text has no area");
      ++help;
    }
    if (t.find("CONFIRM_REMOVE_NORMAL") != std::string::npos) {
      if (!SetAreaField(t, 0, rowCenter - 2 - 254)) return fail("the confirm text has no area");
      ++confirm;
    }
    out_t[i] = t;
  }
  // the buttons are the engine's; the confirm panel and the two texts are where the engine puts them, a menu
  // without them has nothing to re-center and the slots still move
  if (!shrt) return fail("the menu has no SHRTBUTT button");
  std::string out;
  size_t at = 0;
  for (size_t i = 0; i < items.size(); ++i) {
    std::string pre = ui.substr(at, items[i].begin - at);
    if (i == 0) {  // WORLD_PICKPARTY's own size line, between its '{' (open) and its first item; menus before it keep theirs
      const std::string from = "size 1024 85";
      const size_t own = pre.find(from, open - at);
      if (own == std::string::npos) return fail("the menu has no size line");
      pre.replace(own, from.size(), "size " + std::to_string(menuW) + " 85");
      sizeDone = true;
    }
    out += pre;
    out += out_t[i];
    at = items[i].end;
    if (static_cast<int>(i) == button[5]) {
      const std::string l5 = ui.substr(items[label[5]].begin, items[label[5]].end - items[label[5]].begin);
      const std::string b5 = ui.substr(items[button[5]].begin, items[button[5]].end - items[button[5]].begin);
      for (int k = 6; k < slots; ++k) {
        std::string l = l5, b = b5;
        ReplaceAll(l, "(5)", "(" + std::to_string(k) + ")");
        ReplaceAll(b, "(5)", "(" + std::to_string(k) + ")");
        if (!SetAreaX(l, PickSlotX(k, slots))) return fail("a label has no area");
        if (!SetAreaX(b, PickSlotX(k, slots) + kPickButtonDx)) return fail("a button has no area");
        out += l + b;
      }
    }
  }
  out.append(ui, at, std::string::npos);
  if (!sizeDone) return fail("the menu has no size line");
  if (why) why->clear();
  return out;
}

}  // namespace pstf::party