// SPDX-License-Identifier: GPL-2.0-or-later
// Player-facing text in more than one language (pure: no file access, no Windows).
//
// English lives in the code: the code-site texts in core/text_en.h (one PSTF_TEXT row each, used through Tx()) and
// the options catalog (core/options_catalog.cpp). A language file replaces any of them by key:
//   <game>\pst_forever\lang\<code>\strings.tra   (source: data/lang/<code>/strings.tra)
// in WeiDU .tra syntax with named keys (@tbc.too_far = ~Too far!~). data/lang/en_US/strings.tra is the complete list
// with the English text, written by `pstf_tests --write-lang` from the code; a test fails when it is out of date.
// The language is the game's own (Baldur.lua 'Language'/'Text', e.g. de_DE) unless [text] language names one; a key
// the file lacks, or whose {0} placeholders differ from the English ones, keeps the English text.
// How to translate: docs/TRANSLATING.md.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace pstf {

using TextMap = std::map<std::string, std::string>;

struct TraError {
  int line = 0;
  std::string what;
};

// Parses a .tra file: `@key = ~text~` entries (text may span lines; `~~~~~text~~~~~` and `"text"` work too), `//`
// and `/* */` comments, a UTF-8 BOM, CRLF. Keys: letters, digits, `_ . -`. A later duplicate replaces the earlier
// one (reported). Text is kept exactly as written, line breaks as \n.
TextMap ParseTra(std::string_view src, std::vector<TraError>* errors = nullptr);

// One entry in .tra syntax: `@key = ~text~` (the five-tilde form when the text holds a tilde).
std::string TraEntry(std::string_view key, std::string_view text);

// "{0}" .. "{9}" in a text, sorted, each once ("Round {0}: {1}" -> "01").
std::string Placeholders(std::string_view text);
// pattern with {0}.. replaced by args (a missing arg leaves the placeholder as it is).
std::string FormatText(std::string_view pattern, const std::vector<std::string>& args);

// "de-de", "DE_de" -> "de_DE"; "de" -> "de"; anything that is not letters with one _ or - -> "".
std::string NormalizeLang(std::string_view code);
// The game's text language from Baldur.lua: SetPrivateProfileString('Language','Text','de_DE') -> "de_DE"; "" if none.
std::string BaldurLanguage(std::string_view baldur_lua);
// Which language to use. `setting` = [text] language ("auto" or "" = the game's), `game` = BaldurLanguage(),
// `available` = the language folders that exist. Exact match first, then the same language with any region
// ("pt" or "pt_PT" -> "pt_BR" if that is the only Portuguese); none = "en_US".
std::string PickLanguage(std::string_view setting, std::string_view game, const std::vector<std::string>& available);

// The active table: what Tr() reads. `lang` for the log and probes. Returns the keys it refused (placeholders
// that differ from the English, see SetEnglishOf), each as "key: why".
std::vector<std::string> SetActiveText(const std::string& lang, TextMap table);
const std::string& ActiveLanguage();
// The translation of `key`, or `english` when the active language has none. The pointer stays valid for the run.
const char* Tr(std::string_view key, const char* english);
// Goes up by one each time SetActiveText runs (caches of translated text rebuild on a change).
uint32_t TextGeneration();
// How many texts the active language replaces (for the log and probes).
size_t ActiveTextSize();

// Lua source that defines pstfT (key -> text, every code-site text) and pstfTf(fmt, ...) ({0}.. replaced), for the
// menus' Lua. Safe inside a UI.MENU backtick block: no backtick, no raw line break in the strings.
std::string TextLua();
// A Lua string literal for any text: "..." with \\, \", \n escaped and the backtick (which would end a UI.MENU
// Lua block) as \96.
std::string LuaText(std::string_view s);

// The shipped pst_forever.ini (the schema): its comments are the options window's "Technical note" and the details
// of a feature that has none of its own, so they are texts too (ini.<section>.<key>, section.<section>). Set it
// before SetActiveText (the DLL and the window have it embedded); without it those keys are refused.
void SetIniSchema(std::string ini_template);
// An ini key's comment in the active language. A key with no comment of its own shares the one above it (the
// shipped ini's layout), so it shares that key's text: entries[i] of ParseIniEntries(schema).
struct IniEntry;
std::string LocalizedIniHelp(const std::vector<IniEntry>& entries, size_t i);

// Every translatable text: the code-site texts, the options catalog and the ini comments, as key -> English.
struct TextDef {
  std::string key;
  std::string english;
};
std::vector<TextDef> AllTexts();
// data/lang/en_US/strings.tra as this build would write it.
std::string EnglishTemplate();

}  // namespace pstf
