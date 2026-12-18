// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/options/options_logic.h"

#include <cstring>
#include <set>

#include "core/options_catalog.h"

namespace pstf::options {
namespace {

bool IsIniId(std::string_view id) { return id.find(':') == std::string_view::npos; }

// The first "\n}" that closes a top-level block at or after `from` (a line that is only "}").
size_t BlockEnd(const std::string& ui, size_t from) {
  for (size_t p = ui.find("\n}", from); p != std::string::npos; p = ui.find("\n}", p + 1)) {
    const size_t after = p + 2;
    if (after >= ui.size() || ui[after] == '\n' || ui[after] == '\r') return p;
  }
  return std::string::npos;
}

}  // namespace

const std::vector<std::string>& PanelLuaKeys() {
  static const std::vector<std::string> k = {"lua:Game Options/Allow Spacebar In Dialog"};
  return k;
}

bool IsPanelLuaKey(std::string_view id) {
  for (const std::string& k : PanelLuaKeys())
    if (k == id) return true;
  return false;
}

std::vector<OptPage> OptionPages(const std::vector<IniEntry>& entries) {
  std::set<std::string, std::less<>> ini;
  std::set<std::string, std::less<>> bools;
  for (const IniEntry& e : entries) {
    ini.insert(e.Id());
    if (e.kind == IniKind::Bool) bools.insert(e.Id());
  }
  for (const std::string& k : PanelLuaKeys()) bools.insert(k);
  std::vector<OptPage> pages;
  std::set<std::string, std::less<>> used;
  for (const Category& c : Categories()) {
    OptPage page{c.id, c.title, c.blurb, {}};
    for (const Feature* f : FeaturesOf(c.id)) {
      if (!IsIniId(f->id) && !IsPanelLuaKey(f->id)) continue;
      bool head = false;  // the feature's own switch is a row (its parts indent under it)
      if (bools.count(f->id) && used.insert(f->id).second) {
        page.rows.push_back({f->id, f->title, f->blurb, "", false, 0, 0, 1, 1});
        head = true;
      }
      for (const SubKey& s : f->subs) {
        if (!bools.count(s.id) || !used.insert(s.id).second) continue;
        page.rows.push_back({s.id, s.label, f->blurb, "", false, head ? 1 : 0, 0, 1, 1});
      }
      for (const TuneKey& t : f->tune) {
        if (!ini.count(t.id) || bools.count(t.id) || !used.insert(t.id).second) continue;
        // A number key that is the feature itself (sound.max_voices) takes the feature's title.
        const std::string label = std::string_view(t.id) == f->id ? f->title : t.label;
        page.rows.push_back({t.id, label, f->blurb, t.unit, true, head ? 1 : 0, t.lo, t.hi, t.step});
      }
    }
    if (!page.rows.empty()) pages.push_back(std::move(page));
  }
  return pages;
}

const OptRow* FindRow(const std::vector<OptPage>& pages, std::string_view id) {
  for (const OptPage& p : pages)
    for (const OptRow& r : p.rows)
      if (r.id == id) return &r;
  return nullptr;
}

int StepValue(int cur, int lo, int hi, int step, int dir) {
  if (step <= 0) step = 1;
  if (hi < lo) hi = lo;
  int v = cur;
  if (v < lo) return lo;
  if (v > hi) return hi;
  const int off = (v - lo) % step;
  if (dir > 0) v = v - off + step;
  else if (dir < 0) v = off ? v - off : v - step;
  return v < lo ? lo : (v > hi ? hi : v);
}

std::string FormatValue(int v, std::string_view unit) {
  if (unit == "fps" && v == 0) return "your display";
  std::string s = std::to_string(v);
  if (unit.empty()) return s;
  return s + (unit == "%" ? "" : " ") + std::string(unit);
}

std::string LuaString(std::string_view s) {
  std::string q = "\"";
  for (char c : s) {
    if (c == '\\' || c == '"') q += '\\';
    if (c == '\n') {
      q += "\\n";
      continue;
    }
    if (c == '\r') continue;
    q += c;
  }
  return q + "\"";
}

std::string PagesLua(const std::vector<OptPage>& pages) {
  std::string s = "pstfOptPages = {\n";
  for (const OptPage& p : pages) {
    s += "\t{id = " + LuaString(p.id) + ", title = " + LuaString(p.title) + ", blurb = " + LuaString(p.blurb) +
         ", rows = {\n";
    for (const OptRow& r : p.rows) {
      s += "\t\t{id = " + LuaString(r.id) + ", label = " + LuaString(r.label) + ", help = " + LuaString(r.help) +
           ", num = " + (r.num ? "true" : "false") + ", indent = " + std::to_string(r.indent) +
           ", unit = " + LuaString(r.unit) + "},\n";
    }
    s += "\t}},\n";
  }
  return s + "}\n";
}

std::string AddEscButton(const std::string& ui) {
  const size_t at = ui.find("name \"ESC_MENU\"");
  if (at == std::string::npos) return ui;
  const size_t end = BlockEnd(ui, at);
  if (end == std::string::npos) return ui;
  static const char kButton[] =
      "\n\tbutton -- pst_forever: the in-game options panel\n"
      "\t{\n"
      "\t\tname \"PSTF_OPTIONS_BUTTON\"\n"
      "\t\tenabled \"not e:IsAndroid()\"\n"
      "\t\tarea 890 598 104 102\n"
      "\t\tbam OPTBUTT\n"
      "\t\tsequence 0\n"
      "\t\ttext lua \"pstfOptButtonText\"\n"
      "\t\ttext style \"button\"\n"
      "\t\ttext point 16\n"
      "\t\tpad 16 16 16 16\n"
      "\t\tsound \"\"\n"  // the window clicks as it opens: the button's own click would double it
      "\t\taction \"Infinity_PushMenu('PSTF_OPTIONS')\"\n"
      "\t}";
  return ui.substr(0, end) + kButton + ui.substr(end);
}

std::string AddStartRow(const std::string& ui) {
  const size_t at = ui.find("OptionsButtons =");
  if (at == std::string::npos) return ui;
  const size_t end = BlockEnd(ui, at);
  if (end == std::string::npos) return ui;
  static const char kRow[] = "\n\t{text = \"PSTF_OPTIONS_BUTTON\", menu = \"PSTF_OPTIONS\", sequence = 0}, ";
  std::string out = ui.substr(0, end) + kRow + ui.substr(end);
  // Seven rows of 46 need 322 px: the list grows 2 px up, Back moves 4 px down (still on its panel), so the
  // list shows every row with no scroll bar and no row over Back.
  const size_t menu = out.find("name 'START_OPTIONS'");
  const size_t menu_end = menu == std::string::npos ? menu : BlockEnd(out, menu);
  auto swap = [&](const char* from, const char* to) {
    const size_t p = out.find(from, menu);
    if (p != std::string::npos && p < menu_end) out.replace(p, std::strlen(from), to);
  };
  if (menu_end != std::string::npos) {
    swap("area 120 250 246 320", "area 120 248 246 322");
    swap("area 120 570 230 44", "area 120 574 230 44");
  }
  return out;
}

}  // namespace pstf::options
