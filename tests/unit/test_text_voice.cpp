// SPDX-License-Identifier: GPL-2.0-or-later
// Voice-over of the menu-screen texts (src/modules/voice/text_voice.h): names, item text, the journal menu transform.
#include <cstdio>
#include <string>

#include "core/gameres.h"
#include "mini_test.h"
#include "modules/voice/text_voice.h"

using namespace pstf;
using namespace pstf::voice;

namespace {

// The JOURNAL menu's three lists as the game's UI.MENU has them.
const char* kUi =
    "menu\n{\n\tname 'JOURNAL'\n\tlist\n\t{\n\t\tcolumn { \n\t\t\twidth 100\n\t\t\tlabel\n\t\t\t{\t\n"
    "\t\t\t\ttext lua \"getQuestText(rowNumber)\"\n\t\t\t}\n\t\t}\n\t\ttable\t\t\"quests\"\n\t\tvar\t\t\tselectedQuest\n"
    "\t\taction\n\t\t\"\n\t\t\tsetQuestViewed(selectedQuest)\n\t\t\"\n\t}\n"
    "\tlist --journal\n\t{\n\t\tcolumn\n\t\t{\n\t\t\twidth 100\n\t\t\tlabel\n\t\t\t{\n"
    "\t\t\t\ttext lua \"getJournalEntryText(rowNumber)\"\n\t\t\t}\n\t\t}\n\t\ttable\t\t\"journalDisplay\"\n"
    "\t\tvar\t\t\tselectedJournal\n\t}\n"
    "\tlist\n\t{\n\t\tcolumn\n\t\t{\n\t\t\twidth 100\n\t\t}\n\t\ttable \"bestiary\"\n\t\tvar\tselectedBestiaryCreature\n\t}\n}\n";

int Count(const std::string& s, const std::string& what) {
  int n = 0;
  for (size_t p = 0; (p = s.find(what, p)) != std::string::npos; p += what.size()) ++n;
  return n;
}

}  // namespace

TEST_CASE("text voice: file names are VT<strref>, 8 characters at most") {
  CHECK(TextVoiceName(39516) == "VT39516");
  CHECK(TextVoiceName(106825) == "VT106825");
  CHECK(TextVoiceName(-1).empty());
  CHECK(TextVoiceName(1000000).empty());
}

TEST_CASE("text voice: an item speaks the description the engine shows") {
  CHECK(ItemDescription(67, 68, false) == 67);
  CHECK(ItemDescription(67, 68, true) == 68);
  CHECK(ItemDescription(67, -1, true) == 67);
  std::vector<uint8_t> itm(0x72);
  const char sig[] = "ITM V1  ";
  for (int i = 0; i < 8; ++i) itm[i] = static_cast<uint8_t>(sig[i]);
  itm[0x50] = 67, itm[0x54] = 68;
  ItemFacts f;
  CHECK(ParseItem(itm, &f));
  CHECK(f.desc == 67 && f.desc_identified == 68);
}

TEST_CASE("text voice: the journal list gets a speaker column, the other lists play again") {
  int done = 0;
  const std::string s = TextVoiceMenu(kUi, {}, &done);
  CHECK(done == 3);
  CHECK(Count(s, "bam \"PFVOICE\"") == 1);
  CHECK(Count(s, "width 9\n") == 1 && Count(s, "width 91\n") == 1 && Count(s, "width 100\n") == 2);
  CHECK(s.find("PFVOICE") > s.find("--journal") && s.find("PFVOICE") < s.find("width 91"));
  CHECK(s.find("action \"pstfTvJournal(selectedJournal)\"\n\t\tvar\t\t\tselectedJournal") != std::string::npos);
  CHECK(s.find("setQuestViewed(selectedQuest) pstfTvAgain()") != std::string::npos);
  CHECK(s.find("action \"pstfTvAgain()\"\n\t\tvar\tselectedBestiaryCreature") != std::string::npos);
  CHECK(Count(s, "{") == Count(s, "}"));
}

TEST_CASE("text voice: CRLF menus stay CRLF, an unknown menu and switched-off parts stay as they were") {
  std::string crlf(kUi);
  for (size_t p = 0; (p = crlf.find('\n', p)) != std::string::npos; p += 2) crlf.replace(p, 1, "\r\n");
  int done = 0;
  const std::string s = TextVoiceMenu(crlf, {}, &done);
  CHECK(done == 3);
  CHECK(Count(s, "\n") == Count(s, "\r\n"));
  CHECK(TextVoiceMenu("menu { name 'X' }", {}, &done) == "menu { name 'X' }" && done == 0);
  TextVoiceOptions off;
  off.quests = off.journal = off.bestiary = false;
  CHECK(TextVoiceMenu(kUi, off, &done) == kUi && done == 0);
}

TEST_CASE("text voice: the Lua chunk carries the switches") {
  TextVoiceOptions o;
  o.items = false;
  const std::string lua = TextVoiceLua(o);
  CHECK(lua.find("pstfTvOn = {quest = true, journal = true, beast = true, item = false, spell = true, bio = true}") != std::string::npos);
  CHECK(lua.front() == '`' && lua[lua.size() - 2] == '`');
}

TEST_CASE("text voice: menu spans skip braces in strings, comments and Lua chunks") {
  const std::string ui = "menu\n{\n\tname 'A' -- it's {\n\tlabel { text \"}\" }\n}\n`\nlocal t = { '}' }\n`\nmenu\n{\n\tbutton { name 'x' }\n\tname \"B\"\n}\n";
  const auto m = MenuSpans(ui);
  CHECK(m.size() == 2);
  if (m.size() != 2) return;
  CHECK(m[0].name == "A" && ui.substr(m[0].open, 4) == "menu" && ui[m[0].close] == '}' && ui[m[0].close + 1] == '\n');
  CHECK(m[1].name == "B" && m[1].close == ui.rfind('}'));
}

TEST_CASE("text voice: Book of Torment's journal skins each get their own changes, the stub none") {
  // Book of Torment v2.2 (lib/g-bt_ui.tpa sections 05/06): JOURNAL becomes a stub that pushes a skin; the quest,
  // journal and bestiary lists live in its skin menus; the vanilla menu is renamed dummy_03
  std::string vanilla = kUi;
  vanilla.replace(vanilla.find("name 'JOURNAL'"), 14, "name 'dummy_03'");
  const std::string quests = std::string(kUi).substr(0, std::string(kUi).find("\tlist --journal"));
  const std::string ui = "menu\n{\n\tname 'JOURNAL'\n\tonOpen \"Infinity_PushMenu('JOURNAL_NEW')\"\n}\n" +
                         std::string("`\nfunction f() return { selectedJournal = 1 } end\n`\n") +
                         std::string(quests).replace(quests.find("'JOURNAL'"), 9, "'JOURNAL_NEW'") + "}\n" +
                         "menu\n{\n\tname 'JOURNAL_NEW_MODE'\n\tlist\n\t{\n\t\tcolumn\n\t\t{\n\t\t\twidth 100\n\t\t\tlabel\n\t\t\t{\n"
                         "\t\t\t\ttext lua \"getJournalEntryText(rowNumber)\"\n\t\t\t}\n\t\t}\n\t\ttable\t\t\"journalDisplay\"\n"
                         "\t\tvar\t\t\tselectedJournal\n\t}\n}\n" + vanilla;
  int done = 0;
  std::vector<std::string> menus;
  const std::string s = TextVoiceMenu(ui, {}, &done, &menus);
  CHECK(done == 5);  // JOURNAL_NEW: quests; JOURNAL_NEW_MODE: journal; dummy_03: all three
  CHECK(menus.size() == 3);
  if (menus.size() == 3) CHECK(menus[0] == "JOURNAL_NEW" && menus[1] == "JOURNAL_NEW_MODE" && menus[2] == "dummy_03");
  CHECK(Count(s, "bam \"PFVOICE\"") == 2);
  CHECK(Count(s, "pstfTvAgain()") == 3);
  CHECK(Count(s, "{") == Count(s, "}"));
  // the stub and the Lua chunk are untouched
  const std::string head = "menu\n{\n\tname 'JOURNAL_NEW'";
  CHECK(s.find(head) != std::string::npos && s.substr(0, s.find(head)) == ui.substr(0, ui.find(head)));
}

TEST_CASE("text voice: a search stops at its menu's end (no journal var taken from the next menu)") {
  const std::string ui = "menu\n{\n\tname 'JOURNAL'\n\tlist\n\t{\n\t\tcolumn\n\t\t{\n\t\t\twidth 100\n\t\t\tlabel\n\t\t\t{\n"
                         "\t\t\t\ttext lua \"getJournalEntryText(rowNumber)\"\n\t\t\t}\n\t\t}\n\t}\n}\n"
                         "menu\n{\n\tname 'OTHER'\n\tlist\n\t{\n\t\tvar selectedJournal\n\t}\n}\n";
  int done = 0;
  CHECK(TextVoiceMenu(ui, {}, &done) == ui && done == 0);
}
