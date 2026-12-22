// SPDX-License-Identifier: GPL-2.0-or-later
// Player texts in other languages (core/text.h): the .tra reader, the language pick, the fallback to English, the
// options catalog and the ini comments through the active language, and data/lang/en_US/strings.tra being the
// complete, current list (`pstf_tests --write-lang` writes it).
#include <algorithm>
#include <cctype>
#include <fstream>
#include <set>
#include <sstream>

#include "core/ini_doc.h"
#include "core/options_catalog.h"
#include "core/text.h"
#include "core/text_en.h"
#include "mini_test.h"
#include "modules/options/options_logic.h"
#include "modules/tbc/combat_text.h"
#include "modules/tbc/save_banner.h"

using namespace pstf;

namespace {

std::string ReadSource(const std::string& rel) {
  std::ifstream f(std::string(PSTF_SOURCE_DIR) + "/" + rel, std::ios::binary);
  std::stringstream ss;
  ss << f.rdbuf();
  return ss.str();
}

// Back to the built-in English (other tests compare English texts).
void English() { SetActiveText("en_US", {}); }

}  // namespace

TEST_CASE("text: .tra entries, comments, multi-line text, the five-tilde and quote forms") {
  std::vector<TraError> err;
  const TextMap m = ParseTra(
      "\xEF\xBB\xBF// header\r\n"
      "@tbc.too_far = ~Zu weit!~\r\n"
      "/* a block\r\n comment */\r\n"
      "@opt.x.details = ~Line one\r\n- a bullet\r\n\r\n# Heading~\r\n"
      "@a.tilde = ~~~~~a ~ in it~~~~~\n"
      "@a.quote=\"Say hi~\"\n",
      &err);
  CHECK(err.empty());
  CHECK(m.size() == 4);
  CHECK(m.at("tbc.too_far") == "Zu weit!");
  CHECK(m.at("opt.x.details") == "Line one\n- a bullet\n\n# Heading");  // CRLF -> LF, kept as written
  CHECK(m.at("a.tilde") == "a ~ in it");
  CHECK(m.at("a.quote") == "Say hi~");  // a double-quoted text may hold a tilde
}

TEST_CASE("text: .tra mistakes are reported with their line and do not stop the rest") {
  std::vector<TraError> err;
  const TextMap m = ParseTra("@ok.one = ~1~\nnot an entry\n@bad.eq ~x~\n@ok.two = ~2~\n@ok.one = ~again~\n@open = ~never closed\n",
                             &err);
  CHECK(m.count("ok.two") == 1);
  CHECK(m.at("ok.one") == "again");  // the later one counts
  CHECK(m.count("open") == 0);
  CHECK(err.size() == 4);
  if (err.size() == 4) {
    CHECK(err[0].line == 2);  // not an entry
    CHECK(err[1].line == 3);  // no '='
    CHECK(err[2].line == 5);  // twice
    CHECK(err[3].line == 6);  // unterminated
  }
}

TEST_CASE("text: TraEntry writes what ParseTra reads back") {
  for (const std::string t : {std::string("plain"), std::string("two\nlines"), std::string("with ~ tilde"),
                              std::string("quote \" and back\\slash"), std::string("{0} of {1}")}) {
    const TextMap m = ParseTra(TraEntry("k.x", t));
    CHECK_MSG(m.count("k.x") && m.at("k.x") == t, t.c_str());
  }
}

TEST_CASE("text: placeholders and formatting") {
  CHECK(Placeholders("Round {1}: {0}'s turn {1}") == "01");
  CHECK(Placeholders("no {x} {10} here") == "");  // "{10}" is not a placeholder
  CHECK(Placeholders("") == "");
  CHECK(FormatText("Round {0}: {1}'s turn", {"3", "Morte"}) == "Round 3: Morte's turn");
  CHECK(FormatText("{1} vor {0}", {"a", "b"}) == "b vor a");  // a translation may reorder them
  CHECK(FormatText("{0} and {2}", {"x"}) == "x and {2}");
}

TEST_CASE("text: language codes, the game's Baldur.lua, the pick with fallbacks") {
  CHECK(NormalizeLang("de-de") == "de_DE");
  CHECK(NormalizeLang("PT_br") == "pt_BR");
  CHECK(NormalizeLang("fr") == "fr");
  CHECK(NormalizeLang("de_DE_x") == "");
  CHECK(NormalizeLang("..\\x") == "");
  CHECK(NormalizeLang("") == "");
  const std::string lua =
      "SetPrivateProfileString('Program Options','Language','x')\n"
      "SetPrivateProfileString('Language','Voice','en_US')\n"
      "SetPrivateProfileString('Language', 'Text', 'de_DE')\n";
  CHECK(BaldurLanguage(lua) == "de_DE");
  CHECK(BaldurLanguage("SetPrivateProfileString(\"Language\",\"Text\",\"ru_RU\")") == "ru_RU");
  CHECK(BaldurLanguage("SetPrivateProfileString('Language','Text','de_DE')\nSetPrivateProfileString('Language','Text','fr_FR')") == "fr_FR");
  CHECK(BaldurLanguage("-- nothing") == "");
  const std::vector<std::string> have = {"de_DE", "pt_BR", "ru_RU"};
  CHECK(PickLanguage("auto", "de_DE", have) == "de_DE");
  CHECK(PickLanguage("", "de_DE", have) == "de_DE");
  CHECK(PickLanguage("auto", "fr_FR", have) == "en_US");  // no French: English
  CHECK(PickLanguage("auto", "", have) == "en_US");
  CHECK(PickLanguage("ru_ru", "de_DE", have) == "ru_RU");  // the setting wins over the game
  CHECK(PickLanguage("pt_PT", "", have) == "pt_BR");       // the same language, another region
  CHECK(PickLanguage("pt", "", have) == "pt_BR");
  CHECK(PickLanguage("en_US", "de_DE", have) == "en_US");
  CHECK(PickLanguage("nonsense!", "de_DE", have) == "de_DE");  // an unreadable setting counts as auto
}

TEST_CASE("text: the active language replaces texts by key, English stays where it has none") {
  const char* en_far = Tx(T::tbc_too_far);
  CHECK(std::string(en_far) == "Too far!");
  const auto refused = SetActiveText("de_DE", {{"tbc.too_far", "Zu weit!"},
                                               {"tbc.turn_of", "Runde {0}: {1} ist dran"},
                                               {"tbc.round", "Runde"},          // {0} missing: refused
                                               {"no.such.key", "x"}});          // not a text of this build
  CHECK(ActiveLanguage() == "de_DE");
  CHECK(refused.size() == 2);
  CHECK(std::string(Tx(T::tbc_too_far)) == "Zu weit!");
  CHECK(Txf(T::tbc_turn_of, {"2", "Morte"}) == "Runde 2: Morte ist dran");
  CHECK(Txf(T::tbc_round, {"4"}) == "Round 4");                 // refused: English
  CHECK(std::string(Tx(T::tbc_over)) == "Combat over: back to real time");  // not in the file: English
  CHECK(ActiveTextSize() == 2);
  CHECK(std::string(en_far) == "Too far!");  // an English pointer handed out earlier stays valid
  English();
  CHECK(std::string(Tx(T::tbc_too_far)) == "Too far!");
}

TEST_CASE("text: helpers that build combat lines follow the language") {
  SetActiveText("de_DE", {{"ct.miss", "Daneben!"}, {"ct.crit_miss", "Kritischer Fehlschlag!"},
                          {"ct.crit_hit", "Kritischer Treffer!"}, {"save.success", "Rettungswurf gelungen: {0} ({1})"},
                          {"save.death", "Tod"}, {"engine.heal", "Heilung"}, {"engine.casts", "Wirkt "}});
  CHECK(std::string(tbc::AttackText(false, false, 7, 0)) == "Daneben!");
  CHECK(tbc::AttackKind(tbc::AttackText(false, false, 1, 0)) == tbc::CtKind::Crit);  // compares the shown text
  CHECK(tbc::AttackKind(tbc::AttackText(true, false, 20, 0)) == tbc::CtKind::Crit);
  CHECK(tbc::AttackKind(tbc::AttackText(false, false, 7, 0)) == tbc::CtKind::Miss);
  CHECK(tbc::SaveBannerText(true, 18, 2) == "Rettungswurf gelungen: 18 (Tod)");
  CHECK(tbc::ParseFloater("Heilung: 5", false).kind == tbc::CtKind::Heal);  // the engine's word in this language
  CHECK(tbc::CleanFloaterText(" Wirkt Magisches Geschoss : Morte") == "Magisches Geschoss");
  English();
  CHECK(tbc::ParseFloater("Heal: 5", false).kind == tbc::CtKind::Heal);
}

TEST_CASE("text: the options catalog shows the active language (both windows and the in-game panel)") {
  const Feature* f = FindFeature("tbc.enabled");
  CHECK(f != nullptr);
  if (!f) return;
  const std::string en_title = f->title;
  SetActiveText("de_DE", {{"opt.tbc.enabled.title", "Rundenkampf"},
                          {"cat.combat.title", "Kampf"},
                          {"opt.tbc.enabled.tune.tbc.move_feet", "Bewegung pro Zug"},
                          {"unit.ft", "Fuß"},
                          {"badge.recommended", "Empfohlen"},
                          {"req.requires", "Braucht {0}"}});
  const Feature* g = FindFeature("tbc.enabled");
  CHECK(g == f);  // the same element: pointers the windows keep stay valid
  CHECK(std::string(g->title) == "Rundenkampf");
  bool tuned = false;
  for (const TuneKey& t : g->tune)
    if (std::string(t.id) == "tbc.move_feet") tuned = std::string(t.label) == "Bewegung pro Zug" && std::string(t.unit) == "Fuß";
  CHECK(tuned);
  CHECK(std::string(Categories()[1].title) == "Kampf");
  CHECK(std::string(BadgeText(Badge::Recommended)) == "Empfohlen");
  CHECK(OptionName("tbc.enabled") == "Rundenkampf");
  // the in-game panel reads the same catalog
  std::ifstream ini(PSTF_SOURCE_DIR "/data/pst_forever.ini", std::ios::binary);
  std::stringstream ss;
  ss << ini.rdbuf();
  const auto pages = options::OptionPages(ParseIniEntries(ss.str()));
  const options::OptRow* row = options::FindRow(pages, "tbc.enabled");
  CHECK(row && row->label == "Rundenkampf");
  const Blocker b = BlockedBy("tbc.turn_based", [](const std::string&) { return 0; });
  CHECK(b.text == "Braucht Rundenkampf");
  English();
  CHECK(std::string(FindFeature("tbc.enabled")->title) == en_title);
}

TEST_CASE("text: ini comments are texts; a key without its own comment shares the one above it") {
  const std::string schema = ReadSource("data/pst_forever.ini");
  SetIniSchema(schema);
  const std::vector<IniEntry> e = ParseIniEntries(schema);
  size_t shared = e.size();
  for (size_t i = 1; i < e.size() && shared == e.size(); ++i)
    if (e[i].section == e[i - 1].section && !e[i].help.empty() && e[i].help == e[i - 1].help) shared = i;
  CHECK(shared < e.size());  // the shipped ini has such keys
  if (shared >= e.size()) return;
  size_t owner = shared;
  while (owner > 0 && e[owner - 1].section == e[shared].section && e[owner - 1].help == e[shared].help) --owner;
  CHECK(LocalizedIniHelp(e, shared) == e[shared].help);
  SetActiveText("de_DE", {{"ini." + e[owner].Id(), "Übersetzt"}});
  CHECK(LocalizedIniHelp(e, shared) == "Übersetzt");
  CHECK(LocalizedIniHelp(e, owner) == "Übersetzt");
  English();
}

TEST_CASE("text: every text has one key, a readable one, and English to show") {
  SetIniSchema(ReadSource("data/pst_forever.ini"));
  std::set<std::string> keys;
  const auto all = AllTexts();
  CHECK(all.size() > 900);
  for (const TextDef& d : all) {
    CHECK_MSG(keys.insert(d.key).second, ("twice: " + d.key).c_str());
    CHECK_MSG(!d.english.empty(), d.key.c_str());
    bool ok = !d.key.empty();
    for (char c : d.key) ok &= std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '.' || c == '-';
    CHECK_MSG(ok, d.key.c_str());
  }
  for (size_t i = 0; i < kTextCount; ++i) {  // a code-site key reads section.name, as its PSTF_TEXT row
    const std::string k = kTexts[i].key;
    CHECK_MSG(k.find('.') != std::string::npos && k.find('.') == k.rfind('.'), k.c_str());
  }
}

TEST_CASE("text: data/lang/en_US/strings.tra is the complete current list (pstf_tests --write-lang)") {
  SetIniSchema(ReadSource("data/pst_forever.ini"));
  const std::string want = EnglishTemplate();
  std::string have = ReadSource("data/lang/en_US/strings.tra");
  // core.autocrlf=true checks this file out with CRLF; the template is written with \n.
  // Compare content, not line endings: a fresh checkout must pass like the author's tree.
  have.erase(std::remove(have.begin(), have.end(), '\r'), have.end());
  CHECK_MSG(have == want, "out of date: run pstf_tests --write-lang (build\\Release\\pstf_tests.exe --write-lang)");
  std::vector<TraError> err;
  const TextMap back = ParseTra(want, &err);
  CHECK(err.empty());
  const auto all = AllTexts();
  CHECK(back.size() == all.size());
  for (const TextDef& d : all) CHECK_MSG(back.count(d.key) && back.at(d.key) == d.english, d.key.c_str());
  // the English file as a language changes nothing and is refused nowhere
  CHECK(SetActiveText("en_US", back).empty());
  English();
}

TEST_CASE("text: Lua strings survive any translation inside a UI.MENU chunk") {
  CHECK(LuaText("a`b\"c\\d\ne") == "\"a\\96b\\\"c\\\\d\\ne\"");
  CHECK(options::LuaString("x`y") == "\"x\\96y\"");
  SetActiveText("xx", {{"tbc.too_far", "`]] \" \\ ' ~\nline"}, {"opt.tbc.enabled.title", "` back\"tick"}});
  const std::string lua = TextLua();
  CHECK(lua.find('`') == std::string::npos);  // a backtick would end the menu's chunk
  CHECK(lua.find("pstfT = {") == 0);
  CHECK(lua.find("function pstfTx(k, ...)") != std::string::npos);
  English();
}
