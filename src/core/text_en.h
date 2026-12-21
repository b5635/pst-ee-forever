// SPDX-License-Identifier: GPL-2.0-or-later
// The code-site player texts in English (pure). Each row of core/text_en.inc, PSTF_TEXT(section, name, "English"),
// makes the key "section.name", the id T::section_name and its English text. Use Tx(T::x) where the text is shown,
// Txf(T::x, {..}) for one with {0}.. placeholders, and pstfT['section.name'] / pstfTf(..) in the menus' Lua
// (core/text.h TextLua). A language file replaces the English by key; see docs/TRANSLATING.md.
// New text: add a row (keep the section's rows together), then `pstf_tests --write-lang` updates
// data/lang/en_US/strings.tra.
#pragma once
#include <cstddef>
#include <string>
#include <vector>

#include "core/text.h"

namespace pstf {

enum class T : int {
#define PSTF_TEXT(sec, name, en) sec##_##name,
#include "core/text_en.inc"
#undef PSTF_TEXT
};

struct CodeText {
  const char* key;
  const char* english;
};

inline constexpr CodeText kTexts[] = {
#define PSTF_TEXT(sec, name, en) {#sec "." #name, en},
#include "core/text_en.inc"
#undef PSTF_TEXT
};
inline constexpr size_t kTextCount = sizeof(kTexts) / sizeof(kTexts[0]);

// The text in the active language (English when the language file has none).
inline const char* Tx(T t) {
  const CodeText& d = kTexts[static_cast<int>(t)];
  return Tr(d.key, d.english);
}
// The text with {0}, {1}, .. replaced by args.
inline std::string Txf(T t, const std::vector<std::string>& args) { return FormatText(Tx(t), args); }

}  // namespace pstf
