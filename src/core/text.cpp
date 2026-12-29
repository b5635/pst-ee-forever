// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/text.h"

#include <algorithm>
#include <cctype>
#include <deque>
#include <mutex>
#include <set>

#include "core/ini_doc.h"
#include "core/options_catalog.h"
#include "core/text_en.h"

namespace pstf {
namespace {

bool KeyChar(char c) {
  return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '.' || c == '-';
}

struct Active {
  std::string lang = "en_US";
  TextMap table;
};

// Every table ever made active stays alive: Tr() hands out pointers into it for the whole run.
std::mutex g_mu;
std::deque<Active>& Tables() {
  static std::deque<Active> t;
  return t;
}
const Active* g_active = nullptr;
uint32_t g_gen = 0;
std::string g_schema;

// The entry whose comment entries[i] shows: itself, or the first one above it in the section with the same text.
size_t HelpOwner(const std::vector<IniEntry>& e, size_t i) {
  while (i > 0 && e[i - 1].section == e[i].section && e[i - 1].help == e[i].help) --i;
  return i;
}

}  // namespace

TextMap ParseTra(std::string_view s, std::vector<TraError>* errors) {
  TextMap out;
  auto err = [&](int line, std::string what) {
    if (errors) errors->push_back({line, std::move(what)});
  };
  size_t i = 0;
  int line = 1;
  if (s.substr(0, 3) == "\xEF\xBB\xBF") i = 3;
  auto adv = [&](size_t n) {
    for (size_t k = 0; k < n && i < s.size(); ++k, ++i)
      if (s[i] == '\n') ++line;
  };
  auto skip_space = [&] {
    for (;;) {
      while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) adv(1);
      if (s.compare(i, 2, "//") == 0) {
        while (i < s.size() && s[i] != '\n') adv(1);
      } else if (s.compare(i, 2, "/*") == 0) {
        const size_t end = s.find("*/", i + 2);
        if (end == std::string_view::npos) {
          err(line, "unterminated /* comment");
          adv(s.size() - i);
        } else {
          adv(end + 2 - i);
        }
      } else {
        return;
      }
    }
  };
  for (;;) {
    skip_space();
    if (i >= s.size()) break;
    const int at = line;
    if (s[i] != '@') {
      err(at, "expected @key");
      while (i < s.size() && s[i] != '\n') adv(1);
      continue;
    }
    adv(1);
    const size_t k0 = i;
    while (i < s.size() && KeyChar(s[i])) adv(1);
    const std::string key(s.substr(k0, i - k0));
    if (key.empty()) {
      err(at, "empty key after @");
      while (i < s.size() && s[i] != '\n') adv(1);
      continue;
    }
    skip_space();
    if (i >= s.size() || s[i] != '=') {
      err(at, "expected = after @" + key);
      while (i < s.size() && s[i] != '\n') adv(1);
      continue;
    }
    adv(1);
    skip_space();
    std::string_view close;
    if (s.compare(i, 5, "~~~~~") == 0) {
      close = "~~~~~";
    } else if (i < s.size() && s[i] == '~') {
      close = "~";
    } else if (i < s.size() && s[i] == '"') {
      close = "\"";
    } else {
      err(at, "@" + key + ": the text must start with ~ or \"");
      while (i < s.size() && s[i] != '\n') adv(1);
      continue;
    }
    adv(close.size());
    const size_t end = s.find(close, i);
    if (end == std::string_view::npos) {
      err(at, "@" + key + ": the text has no closing " + std::string(close));
      adv(s.size() - i);
      break;
    }
    std::string text;
    for (size_t p = i; p < end; ++p)
      if (s[p] != '\r') text += s[p];
    adv(end + close.size() - i);
    if (out.count(key)) err(at, "@" + key + " appears twice (the later one counts)");
    out[key] = std::move(text);
  }
  return out;
}

std::string TraEntry(std::string_view key, std::string_view text) {
  const bool tilde = text.find('~') != std::string_view::npos;
  const char* q = tilde ? "~~~~~" : "~";
  return "@" + std::string(key) + " = " + q + std::string(text) + q + "\n";
}

std::string Placeholders(std::string_view t) {
  std::set<char> d;
  for (size_t i = 0; i + 2 < t.size(); ++i)
    if (t[i] == '{' && std::isdigit(static_cast<unsigned char>(t[i + 1])) && t[i + 2] == '}') d.insert(t[i + 1]);
  return std::string(d.begin(), d.end());
}

std::string FormatText(std::string_view p, const std::vector<std::string>& args) {
  std::string out;
  for (size_t i = 0; i < p.size(); ++i) {
    if (p[i] == '{' && i + 2 < p.size() && std::isdigit(static_cast<unsigned char>(p[i + 1])) && p[i + 2] == '}') {
      const size_t n = static_cast<size_t>(p[i + 1] - '0');
      if (n < args.size()) {
        out += args[n];
        i += 2;
        continue;
      }
    }
    out += p[i];
  }
  return out;
}

std::string NormalizeLang(std::string_view c) {
  std::string a, b;
  bool second = false;
  for (char ch : c) {
    if (ch == '_' || ch == '-') {
      if (second) return "";
      second = true;
      continue;
    }
    if (!std::isalpha(static_cast<unsigned char>(ch))) return "";
    (second ? b : a) += ch;
  }
  if (a.empty() || (second && b.empty())) return "";
  for (char& ch : a) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  for (char& ch : b) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
  return second ? a + "_" + b : a;
}

std::string BaldurLanguage(std::string_view lua) {
  // SetPrivateProfileString('Language','Text','de_DE') with ' or " and any spacing; the last one wins (the engine
  // runs the file top to bottom).
  std::string found;
  size_t at = 0;
  while ((at = lua.find("SetPrivateProfileString", at)) != std::string_view::npos) {
    at += 23;
    std::vector<std::string> args;
    size_t i = at;
    while (i < lua.size() && lua[i] != '(' && lua[i] != '\n') ++i;
    if (i >= lua.size() || lua[i] != '(') continue;
    ++i;
    while (args.size() < 3 && i < lua.size()) {
      while (i < lua.size() && (lua[i] == ' ' || lua[i] == '\t' || lua[i] == ',')) ++i;
      if (i >= lua.size() || (lua[i] != '\'' && lua[i] != '"')) break;
      const char q = lua[i++];
      const size_t e = lua.find(q, i);
      if (e == std::string_view::npos) break;
      args.emplace_back(lua.substr(i, e - i));
      i = e + 1;
    }
    if (args.size() < 3) continue;
    auto low = [](std::string v) {
      for (char& ch : v) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
      return v;
    };
    if (low(args[0]) == "language" && low(args[1]) == "text") {
      const std::string n = NormalizeLang(args[2]);
      if (!n.empty()) found = n;
    }
  }
  return found;
}

std::string PickLanguage(std::string_view setting, std::string_view game, const std::vector<std::string>& available) {
  std::string want = NormalizeLang(setting);
  if (want.empty() || want == "auto") want = NormalizeLang(game);
  if (want.empty() || want == "en_US") return "en_US";
  for (const std::string& a : available)
    if (NormalizeLang(a) == want) return NormalizeLang(a);
  const std::string base = want.substr(0, want.find('_'));
  for (const std::string& a : available) {
    const std::string n = NormalizeLang(a);
    if (!n.empty() && n.substr(0, n.find('_')) == base) return n;
  }
  return "en_US";
}

std::vector<std::string> SetActiveText(const std::string& lang, TextMap table) {
  std::vector<std::string> refused;
  std::map<std::string, std::string> english;
  for (const TextDef& d : AllTexts()) english[d.key] = d.english;
  for (auto it = table.begin(); it != table.end();) {
    const auto en = english.find(it->first);
    if (en == english.end()) {
      refused.push_back(it->first + ": no such text in this build");
      it = table.erase(it);
    } else if (Placeholders(en->second) != Placeholders(it->second)) {
      refused.push_back(it->first + ": placeholders {" + Placeholders(it->second) + "} differ from the English {" +
                        Placeholders(en->second) + "}");
      it = table.erase(it);
    } else {
      ++it;
    }
  }
  std::lock_guard<std::mutex> lock(g_mu);
  Tables().push_back({lang, std::move(table)});
  g_active = &Tables().back();
  ++g_gen;
  return refused;
}

const std::string& ActiveLanguage() {
  static const std::string en = "en_US";
  return g_active ? g_active->lang : en;
}

uint32_t TextGeneration() { return g_gen; }

size_t ActiveTextSize() { return g_active ? g_active->table.size() : 0; }

const char* Tr(std::string_view key, const char* english) {
  const Active* a = g_active;
  if (!a) return english;
  const auto it = a->table.find(std::string(key));
  return it == a->table.end() ? english : it->second.c_str();
}

std::string LuaText(std::string_view s) {
  std::string q = "\"";
  for (char c : s) {
    switch (c) {
      case '\\': q += "\\\\"; break;
      case '"': q += "\\\""; break;
      case '\n': q += "\\n"; break;
      case '\r': break;
      case '`': q += "\\96"; break;
      default: q += c;
    }
  }
  return q + "\"";
}

std::string TextLua() {
  std::string s = "pstfT = {\n";
  for (size_t i = 0; i < kTextCount; ++i)
    s += "\t[" + LuaText(kTexts[i].key) + "] = " + LuaText(Tr(kTexts[i].key, kTexts[i].english)) + ",\n";
  s += "}\n"
       "-- f with {0}, {1}, .. replaced by the arguments (a missing one stays as it is)\n"
       "function pstfTf(f, ...)\n"
       "\tlocal a = {...}\n"
       "\treturn (string.gsub(f, '{(%d)}', function(n)\n"
       "\t\tlocal v = a[tonumber(n) + 1]\n"
       "\t\tif v == nil then return '{' .. n .. '}' end\n"
       "\t\treturn tostring(v)\n"
       "\tend))\n"
       "end\n"
       "-- the text of key k in the player's language, {0}.. filled from the rest; an unknown key shows itself\n"
       "function pstfTx(k, ...)\n"
       "\tlocal t = pstfT[k] or k\n"
       "\tif select('#', ...) == 0 then return t end\n"
       "\treturn pstfTf(t, ...)\n"
       "end\n";
  return s;
}

void SetIniSchema(std::string ini_template) { g_schema = std::move(ini_template); }

std::string LocalizedIniHelp(const std::vector<IniEntry>& e, size_t i) {
  if (i >= e.size() || e[i].help.empty()) return i < e.size() ? e[i].help : std::string();
  return Tr("ini." + e[HelpOwner(e, i)].Id(), e[i].help.c_str());
}

std::vector<TextDef> AllTexts() {
  std::vector<TextDef> out;
  for (size_t i = 0; i < kTextCount; ++i) out.push_back({kTexts[i].key, kTexts[i].english});
  CatalogTexts(&out);
  if (!g_schema.empty()) {
    const std::vector<IniEntry> e = ParseIniEntries(g_schema);
    std::set<std::string> sections;
    for (const IniEntry& x : e)
      if (sections.insert(x.section).second) out.push_back({"section." + x.section, SectionTitle(x.section)});
    for (size_t i = 0; i < e.size(); ++i)
      if (!e[i].help.empty() && HelpOwner(e, i) == i) out.push_back({"ini." + e[i].Id(), e[i].help});
  }
  return out;
}

std::string EnglishTemplate() {
  std::string s =
      "// PST Forever: every text the player sees, in English. Written by `pstf_tests --write-lang` from the code\n"
      "// (core/text_en.h and the options catalog); do not edit it by hand. To translate, copy this folder to\n"
      "// data/lang/<code> (the game's language code: de_DE, fr_FR, ru_RU, ...) and change the texts between the\n"
      "// tildes; see docs/TRANSLATING.md. Keep {0}, {1}, .. (they become numbers and names) and the line structure of\n"
      "// option details (\"- \" bullets, \"# \" headings).\n";
  // what each group of keys is, for the translator (a group without a line here gets its bare name)
  static const std::map<std::string, std::string> kGroups = {
      {"badge", "both options windows: the badge on each feature"},
      {"req", "both options windows: what an option needs on first (\"Requires Dynamic lighting\")"},
      {"opt", "both options windows: the features (title, blurb, details, their numbers and parts)"},
      {"panel", "the in-game options panel (the PST Forever button)"},
      {"win", "the options window (pst_forever_config.exe)"},
      {"upd", "the options window: updates"},
      {"inst", "install warnings (both options windows)"},
      {"tbc", "turn-based combat: HUD, turn messages, floating texts"},
      {"st", "status icons (tooltip)"},
      {"move", "turn-based maneuvers: hotbar name and description"},
      {"ct", "combat text over creatures"},
      {"die", "the attack die"},
      {"save", "saving throw banners"},
      {"cond", "conditions the game has no word for"},
      {"cls", "hover card: the class or stance line"},
      {"key", "key names"},
      {"engine", "the game's own words that this mod reads (dialog.tlk): write them exactly as the game shows them "
                 "in this language, or the mod will not recognise its messages"},
      {"ab", "ability names"},
      {"roll", "the roll panel and dialogue rolls"},
      {"lock", "lock rolls"},
      {"foe", "both options windows: the table of items enemies carry (item names as the game writes them); the message when one is used"},
      {"narr", "the read-aloud panel (journal, bestiary)"},
      {"menu", "main menu, reveal button, containers"},
      {"cat", "both options windows: the pages"},
      {"unit", "both options windows: units after numbers"},
      {"row", "both options windows: settings without a card (Advanced)"},
      {"need", "both options windows: a feature whose files are missing"},
      {"section", "the options window: ini section names (Advanced page)"},
      {"ini", "the options window: each setting's technical note (the comment in pst_forever.ini)"},
  };
  std::string section;
  for (const TextDef& d : AllTexts()) {
    const std::string top = d.key.substr(0, d.key.find('.'));
    if (top != section) {
      section = top;
      const auto g = kGroups.find(top);
      s += "\n// ---- " + (g == kGroups.end() ? top : top + ": " + g->second) + "\n";
    }
    s += TraEntry(d.key, d.english);
  }
  return s;
}

}  // namespace pstf
