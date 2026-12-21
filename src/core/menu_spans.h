// SPDX-License-Identifier: GPL-2.0-or-later
// UI.MENU text: where each top-level `menu { ... }` block starts and ends, and its name. Quoted strings ("..." and
// '...'), `...` Lua chunks and `--` comments are skipped, so braces inside action text or Lua never count. Pure,
// unit-tested in tests/unit/test_text_voice.cpp. Used to keep a menu transform inside one menu: other UI mods
// (Book of Torment) split a vanilla menu into several, and a search that runs on past a menu's end edits the next one.
#pragma once
#include <cctype>
#include <string>
#include <vector>

namespace pstf {

struct MenuSpan {
  std::string name;  // name 'X' ("" = none)
  size_t open = 0;   // offset of the word "menu"
  size_t close = 0;  // offset of its closing brace
};

inline std::vector<MenuSpan> MenuSpans(const std::string& ui) {
  std::vector<MenuSpan> out;
  int depth = 0;
  char quote = 0;
  bool lua = false;
  size_t menu_word = std::string::npos, open = 0;
  auto word_before = [&](size_t at, size_t* start) {
    size_t e = at;
    while (e > 0 && std::isspace(static_cast<unsigned char>(ui[e - 1]))) --e;
    size_t b = e;
    while (b > 0 && (std::isalnum(static_cast<unsigned char>(ui[b - 1])) || ui[b - 1] == '_')) --b;
    *start = b;
    return ui.substr(b, e - b);
  };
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
    if (c == '`' && depth == 0) {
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
      if (depth == 0) {
        size_t b = 0;
        menu_word = word_before(i, &b) == "menu" ? b : std::string::npos;
        open = i;
      }
      ++depth;
    } else if (c == '}' && depth > 0 && --depth == 0 && menu_word != std::string::npos) {
      MenuSpan m;
      m.open = menu_word;
      m.close = i;
      // the menu's own name line: the first "name" at depth 1 (nested blocks have names too)
      int d = 0;
      char q = 0;
      for (size_t p = open + 1; p < i; ++p) {
        const char x = ui[p];
        if (q) {
          if (x == q) q = 0;
          continue;
        }
        if (x == '-' && p + 1 < i && ui[p + 1] == '-') {
          const size_t eol = ui.find('\n', p);
          if (eol == std::string::npos || eol >= i) break;
          p = eol;
          continue;
        }
        if (x == '"' || x == '\'') {
          if (d == 0 && m.name.empty() && p >= 4) {
            size_t b = 0;
            if (word_before(p, &b) == "name") {
              const size_t e = ui.find(x, p + 1);
              if (e != std::string::npos && e < i) m.name = ui.substr(p + 1, e - p - 1);
            }
          }
          q = x;
        } else if (x == '{') {
          ++d;
        } else if (x == '}') {
          --d;
        }
      }
      out.push_back(m);
      menu_word = std::string::npos;
    }
  }
  return out;
}

}  // namespace pstf
