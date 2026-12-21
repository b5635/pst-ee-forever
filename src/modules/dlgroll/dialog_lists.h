// SPDX-License-Identifier: GPL-2.0-or-later
// UI.MENU text: every list that draws the dialogue replies (`table "dialogTable"`), and the hover die put
// into each of their menus. Pure (no engine access), tested in tests/unit/test_dlgroll_ui.cpp.
//
// Vanilla has one such list, in WORLD_DIALOG at `area 226 24 580 204`. Book of Torment (v2.2,
// lib/g-bt_ui.tpa) renames that menu to dummy_02, makes WORLD_DIALOG a stub with no list and pushes one
// of four skin menus, each with its own list: ORIGINAL_ and PORTRAITS_BACKGROUND_DIALOG (x 397),
// SDB_BACKGROUND_DIALOG (x 920) and TTON_BACKGROUND_DIALOG (x 460). The die goes beside the list it
// belongs to, so it has to know each list's menu and x.
#pragma once
#include <cctype>
#include <cstdlib>
#include <string>
#include <vector>

namespace pstf::dlgroll {

struct DialogList {
  std::string menu;    // name 'X' of the menu that holds the list ("" = no name found)
  int x = 0, y = 0;    // the list's own `area` x and y (inside its menu)
  size_t menuClose = std::string::npos;  // offset of the menu's closing brace in the scanned text
};

namespace detail {

// `body` with every nested {...} block, quoted string and `--` comment blanked out (same length), so only
// the block's own lines are left.
inline std::string OwnLines(const std::string& body) {
  std::string s = body;
  int depth = 0;
  char quote = 0;
  for (size_t i = 0; i < s.size(); ++i) {
    const char c = s[i];
    if (!quote && c == '-' && i + 1 < s.size() && s[i + 1] == '-') {
      while (i < s.size() && s[i] != '\n') s[i++] = ' ';
      continue;
    }
    const bool blank = depth > 0 || quote != 0;
    if (quote) {
      if (c == quote) quote = 0;
    } else if (c == '"' || c == '\'') {
      quote = c;
    } else if (c == '{') {
      ++depth;
    } else if (c == '}') {
      if (depth > 0) --depth;
    }
    if (blank || quote || c == '{' || c == '}' || c == '"' || c == '\'') s[i] = ' ';
  }
  return s;
}

inline bool IsWordChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

// The word right before `at` (white space skipped).
inline std::string WordBefore(const std::string& t, size_t at) {
  size_t e = at;
  while (e > 0 && std::isspace(static_cast<unsigned char>(t[e - 1]))) --e;
  size_t b = e;
  while (b > 0 && IsWordChar(t[b - 1])) --b;
  return t.substr(b, e - b);
}

// Position of keyword `word` as a whole word in `s` from `from`, or npos.
inline size_t FindWord(const std::string& s, const std::string& word, size_t from = 0) {
  for (size_t p = s.find(word, from); p != std::string::npos; p = s.find(word, p + 1)) {
    const bool left = p == 0 || !IsWordChar(s[p - 1]);
    const bool right = p + word.size() >= s.size() || !IsWordChar(s[p + word.size()]);
    if (left && right) return p;
  }
  return std::string::npos;
}

// Reads "N N" (signed integers) after position `p`; false when they are not there.
inline bool TwoInts(const std::string& s, size_t p, int* a, int* b) {
  const char* c = s.c_str() + p;
  char* e = nullptr;
  const long x = std::strtol(c, &e, 10);
  if (e == c) return false;
  c = e;
  const long y = std::strtol(c, &e, 10);
  if (e == c) return false;
  *a = static_cast<int>(x);
  *b = static_cast<int>(y);
  return true;
}

}  // namespace detail

// Every `list` block whose own lines say `table "dialogTable"` and give an `area X Y ...`, in file order.
// Quoted strings ("..." and '...'), `...` Lua chunks and `--` comments are skipped, so braces or the
// same words inside action text or Lua never count.
inline std::vector<DialogList> FindDialogLists(const std::string& ui) {
  struct Open {
    std::string word;  // the word before '{' (menu, list, column, ...)
    size_t at;         // offset of '{'
    int menu;          // index into `menus` of the enclosing menu, -1 = none
  };
  struct Menu {
    size_t open;
    size_t close = std::string::npos;
    std::string name;
  };
  std::vector<Open> stack;
  std::vector<Menu> menus;
  struct Found {
    int menu;
    int x, y;
  };
  std::vector<Found> found;
  char quote = 0;
  bool lua = false;
  for (size_t i = 0; i < ui.size(); ++i) {
    const char c = ui[i];
    if (lua) {
      if (c == '`') lua = false;
      continue;
    }
    if (quote) {
      if (c == quote) quote = 0;
      continue;
    }
    if (c == '`') {
      lua = true;
      continue;
    }
    if (c == '"' || c == '\'') {
      quote = c;
      continue;
    }
    if (c == '-' && i + 1 < ui.size() && ui[i + 1] == '-') {
      const size_t eol = ui.find('\n', i);
      if (eol == std::string::npos) break;
      i = eol;
      continue;
    }
    if (c == '{') {
      const std::string w = detail::WordBefore(ui, i);
      int menu = stack.empty() ? -1 : stack.back().menu;
      if (w == "menu") {
        menus.push_back({i, std::string::npos, std::string()});
        menu = static_cast<int>(menus.size()) - 1;
      }
      stack.push_back({w, i, menu});
      continue;
    }
    if (c == '}' && !stack.empty()) {
      const Open o = stack.back();
      stack.pop_back();
      const std::string own = detail::OwnLines(ui.substr(o.at + 1, i - o.at - 1));
      if (o.word == "menu" && o.menu >= 0) {
        Menu& m = menus[o.menu];
        m.close = i;
        // name 'X' (the quotes were blanked: read the name from the original text at that spot)
        const size_t n = detail::FindWord(own, "name");
        if (n != std::string::npos) {
          const size_t q = ui.find_first_of("'\"", o.at + 1 + n);
          if (q != std::string::npos) {
            const size_t q2 = ui.find(ui[q], q + 1);
            if (q2 != std::string::npos) m.name = ui.substr(q + 1, q2 - q - 1);
          }
        }
      } else if (o.word == "list") {
        const size_t t = detail::FindWord(own, "table");
        if (t == std::string::npos) continue;
        const size_t q = ui.find_first_of("'\"", o.at + 1 + t);
        if (q == std::string::npos || ui.compare(q + 1, 11, "dialogTable") != 0 || q + 12 >= ui.size() ||
            ui[q + 12] != ui[q])
          continue;
        const size_t a = detail::FindWord(own, "area");
        int x = 0, y = 0;
        if (a == std::string::npos || !detail::TwoInts(own, a + 4, &x, &y)) continue;
        found.push_back({o.menu, x, y});
      }
    }
  }
  std::vector<DialogList> out;
  for (const auto& f : found) {
    DialogList d;
    d.x = f.x;
    d.y = f.y;
    if (f.menu >= 0) {
      d.menu = menus[f.menu].name;
      d.menuClose = menus[f.menu].close;
    }
    out.push_back(d);
  }
  return out;
}

// The hover die for list number `n` (1-based) in `menu`: a button named pstfDlgIcon<n> that Lua places
// beside that list (pstfDlgIconOn in dlgroll_menu.cpp).
inline std::string DialogDieItem(int n, const DialogList& l) {
  const std::string name = "pstfDlgIcon" + std::to_string(n);
  return "\tbutton\n\t{\n\t\tname \"" + name + "\"\n\t\tarea 0 0 36 36\n\t\tenabled \"pstfDlgIconOn('" + name +
         "', '" + l.menu + "', " + std::to_string(l.x) + ")\"\n\t\tbam \"PFDICON\"\n\t\tframe lua \"pstfDlgIconFrame()\"\n"
         "\t\tignoreEvents\n\t}\n";
}

// `ui` with one hover die added to the menu of every dialogue list (as the menu's last item). `lists`
// gets the lists that got one. A list outside a named menu gets none.
inline std::string InsertDialogDice(const std::string& ui, std::vector<DialogList>* lists = nullptr) {
  std::vector<DialogList> all = FindDialogLists(ui), used;
  std::vector<std::string> items;
  for (const auto& l : all) {
    if (l.menu.empty() || l.menuClose == std::string::npos) continue;
    used.push_back(l);
    items.push_back(DialogDieItem(static_cast<int>(used.size()), l));
  }
  std::string s = ui;
  for (size_t k = used.size(); k-- > 0;) s.insert(used[k].menuClose, items[k]);  // from the end: offsets stay valid
  if (lists) *lists = used;
  return s;
}

}  // namespace pstf::dlgroll
