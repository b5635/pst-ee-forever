// SPDX-License-Identifier: GPL-2.0-or-later
// Search and sort on the Load and Save screens ([menu] save_search), pure text (no engine access).
//
// The game's LOAD and SAVE menus each have one list over the table gameSaves.files (one row per save, built by the
// engine) with a selection variable (currentSave in the game's menus). Every button of those screens and their
// confirm popups read gameSaves.files[currentSave] (and the save screen hands a row number to saveScreen:SaveGame), so
// that table and that variable are never touched here. Instead the list itself is pointed at a second table of ours,
// pstfSaves.<MENU>.shown = the row numbers of gameSaves.files to show, in the order to show them, and a variable of
// ours (pstfSaveRowLOAD / pstfSaveRowSAVE) holds the row clicked in that list. pstfSaveSync keeps the two variables in
// step (a click in the list sets currentSave to the game's row number; a change of currentSave by the game's own code
// moves our highlight), and every rowNumber inside the list's rows is read through pstfSaveOrig, so each row still
// shows its own save's name, picture and portraits. The list gives up 44 px at its top for a search box and a sort
// switch. Nothing else in the menus changes, so loading, saving, overwriting and deleting work on the game's own rows.
//
// The search is case-insensitive (pstfSaveFold: ASCII, Latin-1, Latin Extended-A, Greek and Cyrillic letters) and
// looks at the save's name (the folder name without its number) and at every text field of the row whose name says
// "name" or "area". Several words must all match. Rows with no name at all (the save screen's slot for a new save)
// always stay, where they were. Sort: the game's order, A to Z by name, or newest first (the save folder's time,
// PSTF_SaveTime). The text and the sort of each screen are kept across sessions (PSTF_SaveSearch, a small file).
//
// Place in the list ([menu] save_scroll): opening a menu sets every item's scroll position to 0 (lin uiPush 5893C0). The
// list gets the engine's own `scrollbar func`, a Lua function called after every draw of the list with its position
// (0 = top, negative = down), height and content height; a number it returns becomes the position, nil leaves it alone
// (lin scrollbarFunction 5873E0). The first call after the menu's onOpen puts the kept position back, the others note it.
#pragma once
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "core/menu_spans.h"

namespace pstf::menu {

constexpr int kSaveBandH = 44;  // what the list gives up at its top: a 36 px band and an 8 px gap

namespace save_search_detail {

inline bool IdChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

// The closing brace of the block opened at `open` (quoted strings and `--` comments outside them skipped).
inline size_t BlockEnd(const std::string& t, size_t open) {
  int depth = 0;
  char quote = 0;
  for (size_t i = open; i < t.size(); ++i) {
    const char c = t[i];
    if (quote) {
      if (c == quote) quote = 0;
      continue;
    }
    if (c == '"' || c == '\'') {
      quote = c;
    } else if (c == '-' && i + 1 < t.size() && t[i + 1] == '-') {
      const size_t eol = t.find('\n', i);
      if (eol == std::string::npos) return std::string::npos;
      i = eol;
    } else if (c == '{') {
      ++depth;
    } else if (c == '}' && --depth == 0) {
      return i;
    }
  }
  return std::string::npos;
}

struct Word {
  std::string word;
  size_t at = 0;
};

// The words that stand directly in the block (open, close): depth 1, outside quotes and comments.
inline std::vector<Word> BlockWords(const std::string& t, size_t open, size_t close) {
  std::vector<Word> out;
  int depth = 0;
  char quote = 0;
  for (size_t i = open + 1; i < close; ++i) {
    const char c = t[i];
    if (quote) {
      if (c == quote) quote = 0;
      continue;
    }
    if (c == '"' || c == '\'') {
      quote = c;
    } else if (c == '-' && i + 1 < close && t[i + 1] == '-') {
      const size_t eol = t.find('\n', i);
      if (eol == std::string::npos || eol >= close) break;
      i = eol;
    } else if (c == '{') {
      ++depth;
    } else if (c == '}') {
      --depth;
    } else if (depth == 0 && IdChar(c) && !IdChar(t[i - 1])) {
      size_t e = i;
      while (e < close && IdChar(t[e])) ++e;
      out.push_back({t.substr(i, e - i), i});
      i = e - 1;
    }
  }
  return out;
}

inline size_t SkipBlanks(const std::string& t, size_t at) {
  while (at < t.size() && (t[at] == ' ' || t[at] == '\t')) ++at;
  return at;
}

// The quoted value after a keyword: [*b, *e) without the quotes. False: no quote on that line.
inline bool QuotedAfter(const std::string& t, size_t at, size_t* b, size_t* e) {
  at = SkipBlanks(t, at);
  if (at >= t.size() || (t[at] != '"' && t[at] != '\'')) return false;
  const size_t end = t.find(t[at], at + 1);
  if (end == std::string::npos) return false;
  *b = at + 1;
  *e = end;
  return true;
}

struct Edit {
  size_t at = 0, len = 0;
  std::string text;
};

inline std::string ApplyEdits(std::string t, std::vector<Edit> edits) {
  for (size_t i = 0; i < edits.size(); ++i)  // last first, so the earlier offsets stay right
    for (size_t j = i + 1; j < edits.size(); ++j)
      if (edits[j].at > edits[i].at) std::swap(edits[i], edits[j]);
  for (const Edit& e : edits) t.replace(e.at, e.len, e.text);
  return t;
}

// Our band over the list's old top: search box (framed like the game's edit boxes) and the sort switch beside it.
inline std::string BandItems(const std::string& menu, const std::string& var, int x, int y, int w, const std::string& indent,
                             const std::string& nl) {
  const int sort_w = w >= 560 ? 200 : 150;
  const int bx = x + 16;
  const int edit_w = std::min(420, w - 16 - sort_w - 12 - 16);
  const int sx = bx + edit_w + 12;
  const std::string m = "'" + menu + "'", mv = m + ", '" + var + "'";
  std::string s;
  auto line = [&](int depth, const std::string& text) {
    s += indent;
    for (int i = 0; i < depth; ++i) s += '\t';
    s += text + nl;
  };
  auto item = [&](const char* kind, const std::vector<std::string>& lines) {
    line(0, kind);
    line(0, "{");
    for (const auto& l : lines) line(1, l);
    line(0, "}");
  };
  auto area = [](int ax, int ay, int aw, int ah) {
    return "area " + std::to_string(ax) + " " + std::to_string(ay) + " " + std::to_string(aw) + " " + std::to_string(ah);
  };
  auto frame = [&](int fx, int fw) {  // dark fill and a bronze rim, as the game's edit boxes have
    const std::string on = "enabled \"pstfSaveOn(" + mv + ")\"";
    item("label", {area(fx, y, fw, 36), on, "fill 0 0 0 190"});
    item("label", {area(fx, y, fw, 2), on, "fill 122 82 52 255"});
    item("label", {area(fx, y + 34, fw, 2), on, "fill 122 82 52 255"});
    item("label", {area(fx, y, 2, 36), on, "fill 122 82 52 255"});
    item("label", {area(fx + fw - 2, y, 2, 36), on, "fill 122 82 52 255"});
  };
  // Runs first in the menu every frame (no size, nothing drawn): the shown rows and the selection, before the list draws.
  item("label", {"area 0 0 0 0", "enabled \"pstfSaveSync(" + m + ", '" + var + "') and false\"", "ignoreEvents"});
  frame(bx, edit_w);
  item("label", {area(bx + 8, y + 4, edit_w - 16, 28), "enabled \"pstfSaveHint(" + mv + ")\"", "ignoreEvents",
                 "text lua \"pstfTx('menu.save_search_hint')\"", "text style \"edit\"", "text color lua \"0x807060\"",
                 "text align left center"});
  item("edit", {"name \"pstfSaveFind" + menu + "\"", area(bx + 8, y + 4, edit_w - 16, 28), "enabled \"pstfSaveOn(" + mv + ")\"",
                "var pstfSaveFind" + menu, "text style \"edit\"", "text align left center", "maxlines 1", "maxchars 40"});
  frame(sx, sort_w);
  item("label", {area(sx + 6, y + 4, sort_w - 12, 28), "enabled \"pstfSaveOn(" + mv + ")\"", "ignoreEvents",
                 "text lua \"pstfSaveSortText(" + m + ")\"", "text style \"label\"", "text align center center"});
  item("button", {area(sx, y, sort_w, 36), "enabled \"pstfSaveOn(" + mv + ")\"", "tooltip lua \"pstfTx('menu.save_sort_tip')\"",
                  "action \"pstfSaveSortNext(" + m + ")\""});
  return s;
}

}  // namespace save_search_detail

// The LOAD and SAVE menus with the search band and the list pointed at our rows; `ui` itself and *why set when neither
// menu has the game's list (another UI mod), or when it ran before. *done = the menus that got it ("LOAD SAVE").
inline std::string AddSaveSearch(const std::string& ui, std::string* why = nullptr, std::string* done = nullptr) {
  using namespace save_search_detail;
  if (done) done->clear();
  std::string out = ui, reasons;
  if (ui.find("pstfSaveOrig(") != std::string::npos) {
    if (why) *why = "the save lists already have the search";
    return ui;
  }
  const std::string nl = ui.find("\r\n") != std::string::npos ? "\r\n" : "\n";
  for (const char* name : {"SAVE", "LOAD"}) {  // SAVE first: when it comes after LOAD, LOAD's offsets stay right
    auto fail = [&](const std::string& w) { reasons += (reasons.empty() ? "" : "; ") + std::string(name) + ": " + w; };
    MenuSpan span;
    bool found = false;
    for (const auto& m : MenuSpans(out))
      if (m.name == name) span = m, found = true;
    if (!found) {
      fail("no such menu");
      continue;
    }
    const size_t mopen = out.find('{', span.open);
    size_t lopen = std::string::npos, lclose = 0, lword = 0;
    size_t tb = 0, te = 0;
    int lists = 0;
    for (const auto& w : BlockWords(out, mopen, span.close)) {
      if (w.word != "list") continue;
      const size_t o = out.find('{', w.at);
      const size_t c = o == std::string::npos ? o : BlockEnd(out, o);
      if (c == std::string::npos || c > span.close) continue;
      for (const auto& lw : BlockWords(out, o, c)) {
        size_t b = 0, e = 0;
        if (lw.word == "table" && QuotedAfter(out, lw.at + 5, &b, &e) && out.compare(b, e - b, "gameSaves.files") == 0) {
          lopen = o, lclose = c, lword = w.at, tb = b, te = e;
          ++lists;
        }
      }
    }
    if (lists != 1) {
      fail(lists ? "more than one list of gameSaves.files" : "no list of gameSaves.files");
      continue;
    }
    std::string var;
    size_t var_at = 0;
    int ax = 0, ay = 0, aw = 0, ah = 0;
    size_t area_b = 0, area_e = 0;
    bool have_area = false;
    std::vector<size_t> actions;
    for (const auto& w : BlockWords(out, lopen, lclose)) {
      if (w.word == "var") {
        size_t b = SkipBlanks(out, w.at + 3), e = b;
        while (e < lclose && IdChar(out[e])) ++e;
        if (e > b && !std::isdigit(static_cast<unsigned char>(out[b])) && (e >= out.size() || out[e] != '.')) var = out.substr(b, e - b), var_at = b;
      } else if (w.word == "area") {
        size_t p = SkipBlanks(out, w.at + 4);
        area_b = p;
        int v[4] = {};
        bool ok = true;
        for (int k = 0; k < 4 && ok; ++k) {
          p = SkipBlanks(out, p);
          size_t q = p;
          const bool minus = q < lclose && out[q] == '-';
          if (minus) ++q;
          const size_t digits = q;
          int n = 0;
          while (q < lclose && std::isdigit(static_cast<unsigned char>(out[q]))) n = std::min(100000, n * 10 + (out[q++] - '0'));
          ok = q > digits;
          v[k] = minus ? -n : n;
          p = q;
        }
        if (ok) ax = v[0], ay = v[1], aw = v[2], ah = v[3], area_e = p, have_area = true;
      } else if (w.word.compare(0, 6, "action") == 0) {
        const size_t q = out.find_first_of("\"'", w.at);
        if (q != std::string::npos && q < lclose) actions.push_back(q + 1);
      }
    }
    if (var.empty()) {
      fail("the list has no plain selection variable");
      continue;
    }
    if (!have_area || aw < 360 || ah < 3 * kSaveBandH) {
      fail("the list has no area big enough for the search box");
      continue;
    }
    const std::string row = "pstfSaveOrig('" + std::string(name) + "', rowNumber)";
    std::vector<Edit> edits;
    // The place in the list: only with the engine's scroll bar, no scroll function of another mod, and an onOpen to hook.
    bool bar = false, bar_func = false;
    for (const auto& w : BlockWords(out, lopen, lclose)) {
      if (w.word != "scrollbar") continue;
      bar = true;
      if (out.compare(SkipBlanks(out, w.at + 9), 4, "func") == 0) bar_func = true;
    }
    size_t open_at = std::string::npos, close_at = std::string::npos;
    for (const auto& w : BlockWords(out, mopen, span.close)) {
      std::string lw = w.word;
      for (char& c : lw) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
      if (lw != "onopen" && lw != "onclose") continue;
      const size_t q = out.find_first_not_of(" \t\r\n", w.at + w.word.size());
      if (q != std::string::npos && out[q] == '"') (lw == "onopen" ? open_at : close_at) = q + 1;
    }
    if (bar && !bar_func && open_at != std::string::npos) {
      edits.push_back({open_at, 0, "pstfSaveOpen('" + std::string(name) + "') "});
      if (close_at != std::string::npos) edits.push_back({close_at, 0, "pstfSaveClose('" + std::string(name) + "') "});
      edits.push_back({lclose, 0, "\tscrollbar func \"pstfSaveScroll" + std::string(name) + "\"" + nl + "\t"});
    } else {
      fail(std::string("the place in the list is not kept (") +
           (!bar ? "no scroll bar" : bar_func ? "another mod's scroll function" : "no onOpen") + ")");
    }
    edits.push_back({tb, te - tb, "pstfSaves." + std::string(name) + ".shown"});
    edits.push_back({var_at, var.size(), "pstfSaveRow" + std::string(name)});
    edits.push_back({area_b, area_e - area_b,
                     std::to_string(ax) + " " + std::to_string(ay + kSaveBandH) + " " + std::to_string(aw) + " " + std::to_string(ah - kSaveBandH)});
    for (size_t a : actions) edits.push_back({a, 0, "pstfSaveSync('" + std::string(name) + "', '" + var + "') "});
    for (size_t p = out.find("rowNumber", lopen); p != std::string::npos && p < lclose; p = out.find("rowNumber", p + 9))
      if (!IdChar(out[p - 1]) && (p + 9 >= out.size() || !IdChar(out[p + 9]))) edits.push_back({p, 9, row});
    const size_t line_start = out.rfind('\n', lword) + 1;
    const std::string indent = out.substr(line_start, lword - line_start);
    edits.push_back({line_start, 0, BandItems(name, var, ax, ay, aw, indent, nl)});
    out = ApplyEdits(out, edits);
    if (done) *done = std::string(name) + (done->empty() ? "" : " ") + *done;
  }
  if (why) *why = reasons;
  return out;
}

// Lower case for the search: ASCII, Latin-1 (not ß), Latin Extended-A, Greek and Cyrillic capitals in UTF-8.
// Anything else is kept as it is.
inline std::string FoldCase(const std::string& s) {
  std::string out;
  out.reserve(s.size());
  auto put = [&](uint32_t c) {
    if (c < 0x80) {
      out += static_cast<char>(c);
    } else if (c < 0x800) {
      out += static_cast<char>(0xC0 | (c >> 6));
      out += static_cast<char>(0x80 | (c & 0x3F));
    } else {
      out += static_cast<char>(0xE0 | (c >> 12));
      out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (c & 0x3F));
    }
  };
  for (size_t i = 0; i < s.size();) {
    const auto b = static_cast<unsigned char>(s[i]);
    size_t n = b < 0x80 ? 1 : (b & 0xE0) == 0xC0 ? 2 : (b & 0xF0) == 0xE0 ? 3 : 0;
    if (n == 0 || n == 3 || i + n > s.size()) {  // 4-byte and broken sequences, and 3-byte ones (no capitals we fold)
      size_t k = n == 3 && i + 3 <= s.size() ? 3 : 1;
      out.append(s, i, k);
      i += k;
      continue;
    }
    uint32_t c = n == 1 ? b : ((b & 0x1Fu) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3Fu);
    if (n == 2 && (static_cast<unsigned char>(s[i + 1]) & 0xC0) != 0x80) {
      out += s[i++];
      continue;
    }
    if (c >= 'A' && c <= 'Z') c += 32;
    else if ((c >= 0xC0 && c <= 0xDE && c != 0xD7)) c += 32;                      // Latin-1
    else if (c >= 0x100 && c <= 0x137 && (c & 1) == 0) c += 1;                    // Latin Extended-A, pairs
    else if (c >= 0x139 && c <= 0x148 && (c & 1) == 1) c += 1;
    else if (c >= 0x14A && c <= 0x177 && (c & 1) == 0) c += 1;
    else if (c == 0x178) c = 0xFF;
    else if (c == 0x179 || c == 0x17B || c == 0x17D) c += 1;
    else if (c >= 0x391 && c <= 0x3AB && c != 0x3A2) c += 32;                      // Greek
    else if (c >= 0x400 && c <= 0x40F) c += 80;                                    // Cyrillic Ѐ..Џ
    else if (c >= 0x410 && c <= 0x42F) c += 32;                                    // А..Я
    else if (c >= 0x490 && c <= 0x4BF && (c & 1) == 0) c += 1;                    // Ґ and the other pairs
    put(c);
    i += n;
  }
  return out;
}

// The kept searches: one line per screen, "LOAD<TAB>sort<TAB>text<TAB>place in the list" (px, 0 or less; older
// files have no place). Unknown lines are dropped.
struct SavedSearch {
  int sort = 0;
  std::string text;
  int top = 0;
};
constexpr int kMaxSaveTop = 10000000;
inline std::map<std::string, SavedSearch> ParseSaveSearches(const std::string& file) {
  std::map<std::string, SavedSearch> out;
  size_t from = 0;
  while (from < file.size()) {
    size_t eol = file.find('\n', from);
    if (eol == std::string::npos) eol = file.size();
    std::string line = file.substr(from, eol - from);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    from = eol + 1;
    const size_t t1 = line.find('\t'), t2 = t1 == std::string::npos ? t1 : line.find('\t', t1 + 1);
    if (t2 == std::string::npos) continue;
    const std::string menu = line.substr(0, t1), sort = line.substr(t1 + 1, t2 - t1 - 1);
    if ((menu != "LOAD" && menu != "SAVE") || sort.size() != 1 || sort[0] < '0' || sort[0] > '2') continue;
    const size_t t3 = line.find('\t', t2 + 1);
    int top = 0;
    if (t3 != std::string::npos && t3 + 1 < line.size() && line[t3 + 1] == '-')
      for (size_t i = t3 + 2; i < line.size() && line[i] >= '0' && line[i] <= '9'; ++i) top = std::max(-kMaxSaveTop, top * 10 - (line[i] - '0'));
    out[menu] = {sort[0] - '0', line.substr(t2 + 1, std::min<size_t>(120, t3 == std::string::npos ? t3 : t3 - t2 - 1)), top};
  }
  return out;
}
inline std::string FormatSaveSearches(const std::map<std::string, SavedSearch>& all) {
  std::string out;
  for (const auto& [menu, s] : all) {
    std::string text;
    for (char c : s.text)
      if (c != '\n' && c != '\r' && c != '\t') text += c;
    out += menu + "\t" + std::to_string(s.sort < 0 || s.sort > 2 ? 0 : s.sort) + "\t" + text.substr(0, 120) + "\t" +
           std::to_string(std::clamp(s.top, -kMaxSaveTop, 0)) + "\n";
  }
  return out;
}

// The Lua functions the band and the list call. on = PSTF_SAVEFIND's start value (0: the game's rows and order, no band),
// scroll = PSTF_SAVESCROLL's (0: the lists open at the top).
inline std::string SaveSearchLua(bool on, bool scroll = true) {
  std::string m = "`\nPSTF_SAVEFIND = ";
  m += on ? "1" : "0";
  m += "\nPSTF_SAVESCROLL = ";
  m += scroll ? "1" : "0";
  m += R"LUA(
pstfSaves = pstfSaves or {LOAD = {shown = {}, sort = 0}, SAVE = {shown = {}, sort = 0}}
pstfSaveRowLOAD, pstfSaveRowSAVE = pstfSaveRowLOAD or 0, pstfSaveRowSAVE or 0
pstfSaveFindLOAD, pstfSaveFindSAVE = pstfSaveFindLOAD or '', pstfSaveFindSAVE or ''
function pstfSaveFold(s)
	s = tostring(s or '')
	if PSTF_SaveFold then return PSTF_SaveFold(s) end
	return string.lower(s)
end
-- The band's items: shown while the search is on. Each one syncs too (cheap when nothing changed), so the list is right
-- even if the engine skipped the empty first label.
function pstfSaveOn(menu, var)
	if var then pstfSaveSync(menu, var) end
	return PSTF_SAVEFIND == 1
end
function pstfSaveHint(menu, var) return pstfSaveOn(menu, var) and (_G['pstfSaveFind' .. menu] or '') == '' end
-- The game's row number of a row of our list (the list's rows ask for it through rowNumber).
function pstfSaveOrig(menu, r)
	local s = pstfSaves[menu]
	return s and s.shown[r] or r
end
local function pstfSaveStrip(f) return (tostring(f or ''):gsub('^%d+%-', '')) end
-- What the search looks at: the folder name without its number, and every text field named like a name or an area.
function pstfSaveHay(row)
	local parts = {}
	for k, v in pairs(row) do
		if type(k) == 'string' and type(v) == 'string' and v ~= '' then
			local lk = string.lower(k)
			if lk == 'filename' then parts[#parts + 1] = pstfSaveStrip(v)
			elseif lk:find('name', 1, true) or lk:find('area', 1, true) then parts[#parts + 1] = v end
		end
	end
	return pstfSaveFold(table.concat(parts, '\n'))
end
function pstfSaveTitle(row)
	for _, k in ipairs({'slotName', 'saveName', 'name'}) do
		local v = row[k]
		if type(v) == 'string' and v ~= '' then return pstfSaveFold(v) end
	end
	return pstfSaveFold(pstfSaveStrip(row.fileName))
end
local pstfSortNames = {[0] = 'menu.save_sort_game', 'menu.save_sort_name', 'menu.save_sort_new'}
function pstfSaveSortText(menu) return pstfTx(pstfSortNames[pstfSaves[menu].sort or 0] or pstfSortNames[0]) end
function pstfSaveSortNext(menu)
	local s = pstfSaves[menu]
	s.sort = ((s.sort or 0) + 1) % 3
end
-- Builds pstfSaves[menu].shown from gameSaves.files: the rows that match, in the order asked for.
function pstfSaveBuild(menu)
	local s = pstfSaves[menu]
	local files = gameSaves and gameSaves.files or {}
	local on = PSTF_SAVEFIND == 1
	local words = {}
	if on then for w in pstfSaveFold(_G['pstfSaveFind' .. menu]):gmatch('%S+') do words[#words + 1] = w end end
	local sort = on and (s.sort or 0) or 0
	local first, keep, last = {}, {}, {}
	for i = 1, #files do
		local row = files[i]
		local hay = type(row) == 'table' and pstfSaveHay(row) or ''
		if hay == '' then  -- no name: the slot for a new save, it stays where it is
			if i == 1 then first[#first + 1] = i else last[#last + 1] = i end
		else
			local ok = true
			for _, w in ipairs(words) do
				if not hay:find(w, 1, true) then ok = false break end
			end
			if ok then keep[#keep + 1] = i end
		end
	end
	if sort == 1 then
		local key = {}
		for _, i in ipairs(keep) do key[i] = pstfSaveTitle(files[i]) end
		table.sort(keep, function(a, b) if key[a] ~= key[b] then return key[a] < key[b] end return a < b end)
	elseif sort == 2 then
		s.times = s.times or {}
		local t = {}
		for _, i in ipairs(keep) do
			local f = tostring(files[i].fileName or '')
			if s.times[f] == nil then s.times[f] = PSTF_SaveTime and tonumber(PSTF_SaveTime(f)) or 0 end
			t[i] = s.times[f]
		end
		table.sort(keep, function(a, b) if t[a] ~= t[b] then return t[a] > t[b] end return a < b end)
	end
	local shown = {}
	for _, list in ipairs({first, keep, last}) do
		for _, i in ipairs(list) do shown[#shown + 1] = i end
	end
	s.shown = shown
	if PSTF_Note and (s.noted ~= files or s.notedKey ~= s.key) then
		s.noted, s.notedKey = files, s.key
		local fields = {}
		if s.noted ~= s.fieldsOf and files[1] then
			s.fieldsOf = files
			for _, row in ipairs(files) do
				if type(row) == 'table' and pstfSaveHay(row) ~= '' then
					for k, v in pairs(row) do if type(v) == 'string' then fields[#fields + 1] = tostring(k) end end
					table.sort(fields)
					break
				end
			end
		end
		PSTF_Note(string.format('menu: save search %s: %d of %d rows shown, sort %d, %d words%s', menu, #shown, #files, sort, #words,
			#fields > 0 and ('; text fields: ' .. table.concat(fields, ' ')) or ''))
	end
end
local function pstfSavePos(s, sel)
	if type(sel) ~= 'number' then return 0 end
	for i, o in ipairs(s.shown) do if o == sel then return i end end
	return 0
end
-- The kept search, sort and place of a screen, read once.
local function pstfSaveLoad(menu)
	local s = pstfSaves[menu]
	if s.loaded then return s end
	s.loaded = true
	if PSTF_SaveSearch then
		local text, sort, top = PSTF_SaveSearch(menu)
		_G['pstfSaveFind' .. menu] = tostring(text or '')
		s.sort = math.floor(tonumber(sort) or 0) % 3
		s.top = math.min(0, math.floor(tonumber(top) or 0))
		s.topKept = s.top
	end
	return s
end
local function pstfSaveScrolls() return PSTF_SAVEFIND == 1 and PSTF_SAVESCROLL == 1 end
local function pstfSaveKeepTop(menu, s)
	if s.top == s.topKept or not PSTF_SaveSearch then return end
	s.topKept = s.top
	PSTF_SaveSearch(menu, tostring(_G['pstfSaveFind' .. menu] or ''), s.sort or 0, s.top)
end
-- The menu's onOpen (the engine has just put the list at its top) and onClose.
function pstfSaveOpen(menu)
	local s = pstfSaveLoad(menu)
	s.want = pstfSaveScrolls() and (s.top or 0) < 0 and s.top or nil
end
function pstfSaveClose(menu)
	local s = pstfSaves[menu]
	if pstfSaveScrolls() and not s.want then pstfSaveKeepTop(menu, s) end
	s.want = nil
end
-- The list's scroll function: a number = the new position, nil = the engine's. The place goes into the file once the list
-- has stood still for 30 frames, or as the screen closes.
function pstfSaveScroll(menu, top, height, content)
	local s = pstfSaves[menu]
	if not pstfSaveScrolls() then s.want = nil return nil end
	local low = math.min(0, height - content)
	if s.want then
		if #s.shown == 0 then return nil end  -- no rows yet
		local to = math.max(s.want, low)
		s.want, s.top, s.still = nil, to, 0
		if PSTF_Note then PSTF_Note(string.format('menu: save list %s opens where it was left: %d of %d px', menu, -to, -low)) end
		return to
	end
	top = math.min(0, math.max(top, low))
	if top ~= s.top then s.top, s.still = top, 0 return nil end
	s.still = (s.still or 0) + 1
	if s.still == 30 then pstfSaveKeepTop(menu, s) end
	return nil
end
function pstfSaveScrollLOAD(top, height, content) return pstfSaveScroll('LOAD', top, height, content) end
function pstfSaveScrollSAVE(top, height, content) return pstfSaveScroll('SAVE', top, height, content) end
-- Every frame while the screen is up (the band's first label) and before the list's own click actions: the shown rows
-- follow gameSaves.files, the search and the sort; the game's selection variable follows a click in our list, and our
-- highlight follows the game's variable. Returns true.
function pstfSaveSync(menu, var)
	local s = pstfSaveLoad(menu)
	local rowVar = 'pstfSaveRow' .. menu
	local files = gameSaves and gameSaves.files
	local text = tostring(_G['pstfSaveFind' .. menu] or '')
	local key = tostring(PSTF_SAVEFIND) .. '|' .. tostring(s.sort or 0) .. '|' .. text
	if files ~= s.src or key ~= s.key or (files and #files or 0) ~= s.n then
		if s.key and key ~= s.key and PSTF_SAVEFIND == 1 and PSTF_SaveSearch then PSTF_SaveSearch(menu, text, s.sort or 0) end
		if files ~= s.src then s.times = nil end
		s.src, s.key, s.n = files, key, files and #files or 0
		pstfSaveBuild(menu)
		_G[rowVar] = pstfSavePos(s, _G[var])
	else
		local row, sel = _G[rowVar], _G[var]
		if row ~= s.lastRow then
			local o = s.shown[row]
			if o then _G[var] = o end
		elseif sel ~= s.lastSel then
			_G[rowVar] = pstfSavePos(s, sel)
		end
	end
	s.lastRow, s.lastSel = _G[rowVar], _G[var]
	return true
end
`
)LUA";
  return m;
}

}  // namespace pstf::menu
