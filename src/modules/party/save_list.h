// SPDX-License-Identifier: GPL-2.0-or-later
// Save and load lists with 9 portraits (pure, no engine): each row of UI.MENU's 'LOAD' and 'SAVE' lists has six 27 px
// portraits, 28 px apart from x 345, with free room to the right of them. SaveListLayout adds portraits 6 to 8 as copies
// of portrait 5. The rows' Lua fields portrait6..8 and hasPortrait6..8 come from engine/save_portraits.cpp.
#pragma once

#include <string>

namespace pstf::party {

constexpr int kSaveFaceX = 345, kSaveFaceStep = 28;
constexpr int SaveFaceX(int slot) { return kSaveFaceX + kSaveFaceStep * slot; }

// UI.MENU with `slots` portraits in every save row, or `ui` itself (and *why set) when the rows are not the engine's.
inline std::string SaveListLayout(const std::string& ui, int slots, std::string* why = nullptr) {
  auto fail = [&](const char* w) {
    if (why) *why = w;
    return ui;
  };
  const std::string key = "\"gameSaves.files[rowNumber].portrait5\"", area5 = "area " + std::to_string(SaveFaceX(5)) + " 66 27 27";
  if (slots <= 6) return fail("six portraits are the engine's own");
  if (ui.find("files[rowNumber].portrait6\"") != std::string::npos) return fail("the save rows already have a seventh portrait");
  std::string out;
  size_t from = 0;
  int rows = 0;
  for (size_t at = ui.find(key); at != std::string::npos; at = ui.find(key, at + 1)) {
    size_t begin = ui.rfind("label", at);
    const size_t end = ui.find('}', at);
    if (begin == std::string::npos || begin < from || end == std::string::npos) return fail("portrait 5 of a save row is not a label");
    begin = ui.rfind('\n', begin) + 1;
    const std::string item = ui.substr(begin, end + 1 - begin);
    if (item.find(area5) == std::string::npos) return fail("portrait 5 of a save row is not where the engine has it");
    out.append(ui, from, end + 1 - from);
    for (int k = 6; k < slots; ++k) {
      std::string t = item;
      t.replace(t.find(area5), area5.size(), "area " + std::to_string(SaveFaceX(k)) + " 66 27 27");
      for (size_t p = t.find("ortrait5"); p != std::string::npos; p = t.find("ortrait5", p + 8)) t.replace(p, 8, "ortrait" + std::to_string(k));
      out += "\n" + t;
    }
    from = end + 1;
    ++rows;
  }
  if (!rows) return fail("no save rows with portraits");
  out.append(ui, from, std::string::npos);
  if (why) why->clear();
  return out;
}

}  // namespace pstf::party
