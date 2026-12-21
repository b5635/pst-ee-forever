// SPDX-License-Identifier: GPL-2.0-or-later
// Voice-over of the texts on the menu screens: quests and journal (the Nameless One), biographies (each character's own
// voice), bestiary, item and spell descriptions (the narrator). Audio: VT<strref>.WAV in override;
// dialog.tlk is not involved, so nothing a script or dialogue can see changes.
//
// What is on screen is read from the menu's own Lua tables every frame, as strrefs: the entry a quest shows now, the
// bestiary text the script variable picks, the identified or unidentified item text. So a text that changes with the
// game always gets the voice of the text shown. The playing line stops when its text leaves the screen.
// Pure part (menu transform, Lua, names), unit-tested: tests/unit/test_text_voice.cpp.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "core/ini.h"
#include "core/menu_spans.h"

namespace pstf::voice {

struct TextVoiceOptions {
  bool quests = true, journal = true, bestiary = true, items = true, spells = true, biography = true;
  bool Any() const { return quests || journal || bestiary || items || spells || biography; }
};

// "VT<strref>", "" when it does not fit a resref (8 characters) or is no strref.
inline std::string TextVoiceName(int64_t strref) {
  if (strref < 0 || strref > 999999) return "";
  return "VT" + std::to_string(strref);
}

// The description the engine shows for an item (CItem::PushToLua, lin 278870 L183-189): the identified one
// (ITM +0x54) when it is identified and has one, else the unidentified one (+0x50).
inline int32_t ItemDescription(int32_t unidentified, int32_t identified, bool is_identified) {
  return is_identified && identified != -1 ? identified : unidentified;
}

// One menu's text (`ui` = that menu alone) with a speaker column in its journal list (a click on an entry or its
// speaker plays it) and "play it again" on its quest and bestiary lists, whichever of the three it has. *done counts
// what was changed.
inline std::string TextVoiceOneMenu(const std::string& ui, const TextVoiceOptions& o, int* done) {
  std::string s = ui;
  const bool crlf = ui.find("\r\n") != std::string::npos;
  auto nl = [&](std::string t) {
    if (crlf)
      for (size_t p = 0; (p = t.find('\n', p)) != std::string::npos; p += 2) t.replace(p, 1, "\r\n");
    return t;
  };
  auto line_start = [&](size_t at) {
    const size_t p = s.rfind('\n', at);
    return p == std::string::npos ? size_t{0} : p + 1;
  };
  const size_t menu = 0;
  if (o.journal) {
    // the list's one column (width 100) becomes speaker 9 + text 91
    const size_t text = s.find("getJournalEntryText(rowNumber)", menu);
    const size_t var = text == std::string::npos ? text : s.find("selectedJournal", text);
    const size_t col = text == std::string::npos ? text : s.rfind("column", text);
    const size_t width = col == std::string::npos ? col : s.find("width 100", col);
    if (col != std::string::npos && width < text && var != std::string::npos && var - text < 800) {
      s.insert(line_start(var), nl("\t\taction \"pstfTvJournal(selectedJournal)\"\n"));
      s.replace(width, 9, "width 91");
      s.insert(line_start(col), nl("\t\tcolumn\n\t\t{\n\t\t\twidth 9\n\t\t\tlabel\n\t\t\t{\n"
                                   "\t\t\t\tenabled \"pstfTvHas(rowNumber)\"\n\t\t\t\tarea 6 10 30 30\n"
                                   "\t\t\t\tbam \"PFVOICE\"\n\t\t\t\tframe lua \"pstfTvFrame(rowNumber)\"\n"
                                   "\t\t\t}\n\t\t}\n"));
      ++*done;
    }
  }
  if (o.quests) {
    const std::string from = "setQuestViewed(selectedQuest)";
    const size_t at = s.find(from, menu);
    if (at != std::string::npos) {
      s.insert(at + from.size(), " pstfTvAgain()");
      ++*done;
    }
  }
  if (o.bestiary) {
    const size_t at = s.find("selectedBestiaryCreature", s.find("\"bestiary\"", menu));
    const size_t table = s.find("table \"bestiary\"", menu);
    if (table != std::string::npos && at != std::string::npos && at - table < 200) {
      s.insert(line_start(at), nl("\t\taction \"pstfTvAgain()\"\n"));
      ++*done;
    }
  }
  return s;
}

// UI.MENU with the changes of TextVoiceOneMenu in every menu that has those lists, each searched inside its own braces:
// vanilla has them all in JOURNAL; Book of Torment makes JOURNAL a stub and spreads them over its journal skins
// (JOURNAL_NEW, JOURNAL_NEW_MODE, JOURNAL_NEW_BESTIARY, JOURNAL_NEW_ORIGINAL, JOURNAL_ORIGINAL) and the renamed vanilla
// copy dummy_03. A piece that is not as expected (a mod's menu) is left alone; *done counts what was changed (3 = all of
// vanilla), `menus` (optional) gets the names of the menus changed.
inline std::string TextVoiceMenu(const std::string& ui, const TextVoiceOptions& o, int* done,
                                 std::vector<std::string>* menus = nullptr) {
  *done = 0;
  if (menus) menus->clear();
  std::string s = ui;
  const std::vector<MenuSpan> spans = MenuSpans(ui);
  for (size_t k = spans.size(); k-- > 0;) {  // from the end: earlier offsets stay valid
    const MenuSpan& m = spans[k];
    const std::string part = s.substr(m.open, m.close - m.open + 1);
    if (part.find("getJournalEntryText(rowNumber)") == std::string::npos && part.find("setQuestViewed(selectedQuest)") == std::string::npos &&
        part.find("table \"bestiary\"") == std::string::npos)
      continue;
    int n = 0;
    const std::string out = TextVoiceOneMenu(part, o, &n);
    if (!n) continue;
    s.replace(m.open, part.size(), out);
    *done += n;
    if (menus) menus->insert(menus->begin(), m.name);
  }
  return s;
}

std::string TextVoiceLua(const TextVoiceOptions& o);  // the inline Lua chunk (`...`) for the menu text

// [voice] quests / journal / bestiary / items / spells / biography. Off when no VT*.WAV is installed (the screens stay the game's).
void InstallTextVoice(const IniMap& ini);
bool TextVoiceInstalled();  // its Lua needs the PSTF_* functions (Lua bridge)

}  // namespace pstf::voice
