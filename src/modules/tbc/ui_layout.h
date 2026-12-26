// SPDX-License-Identifier: GPL-2.0-or-later
// BG3-style layout of the engine's own bottom bar (pure text transform of UI.MENU, unit-tested).
//
// WORLD_ACTIONBAR_LEFT (the PC bottom bar, 1024 x 85, shown on the world screen and on the inventory,
// character, journal... screens alike) holds six portrait groups (background mosaic, portrait button,
// health bar, level-up button; slots 0..5 at x 338..848) and the four "select" buttons (TACTBUTT
// sequences 0..3: weapons, spells, items, special abilities). With the layout on:
//   - the portrait groups move, unchanged, into a menu of their own, PSTF_PORTRAITS, laid out as a
//     column on the left edge of the screen (named items, placed by Lua; 9 slots with the big
//     party: slots 6 to 8 are copies of slot 5's group, renumbered);
//   - the four select buttons are gone (the hotbar shows all of it at once), with what another mod put there (ExtraBarLists);
//   - the Talk button (TACTBUTT sequence 4) stays, but is hidden while a non-party creature has its
//     turn, like the hotbar (Lua pstfTalkShown, hud.cpp);
//   - the hotbar (menu PSTF_BAR) opens with the bar and sits where the portraits were.
// Anything unexpected (a mod changed the bar) leaves UI.MENU exactly as it was.
#pragma once
#include <cstdlib>
#include <string>
#include <vector>

namespace pstf::tbc {

struct MenuItem {
  size_t begin = 0, end = 0;  // [begin, end): from the item keyword's line start to after its '}'
};

// Top-level items of the menu named `menu_name` (by `name "X"` or `name 'X'`); empty if not found.
// Braces inside double-quoted strings do not count.
inline std::vector<MenuItem> MenuItems(const std::string& t, const std::string& menu_name, size_t* menu_end = nullptr) {
  std::vector<MenuItem> out;
  size_t at = t.find("name \"" + menu_name + "\"");
  if (at == std::string::npos) at = t.find("name '" + menu_name + "'");
  if (at == std::string::npos) return out;
  int depth = 1;  // inside the menu's own braces
  bool quoted = false;
  size_t item_start = std::string::npos;
  for (size_t i = at; i < t.size(); ++i) {
    const char c = t[i];
    if (c == '"') quoted = !quoted;
    if (quoted) continue;
    if (c == '{') {
      if (depth == 1) {
        // the item keyword is on the line before its brace
        size_t line = t.rfind('\n', i);
        line = line == std::string::npos ? 0 : t.rfind('\n', line - 1);
        item_start = line == std::string::npos ? 0 : line + 1;
      }
      ++depth;
    } else if (c == '}') {
      --depth;
      if (depth == 1 && item_start != std::string::npos) {
        out.push_back({item_start, i + 1});
        item_start = std::string::npos;
      } else if (depth == 0) {
        if (menu_end) *menu_end = i + 1;
        return out;
      }
    }
  }
  return {};
}

inline bool Has(const std::string& s, const std::string& what) { return s.find(what) != std::string::npos; }

// The portrait part of an item: 0 background, 1 portrait, 2 health bar, 3 level-up; -1 none.
inline int PortraitPart(const std::string& item, int* slot) {
  for (int n = 0; n < 6; ++n) {
    const std::string k = std::to_string(n);
    if (Has(item, "getPortraitBg(" + k + ")")) return *slot = n, 0;
    if (Has(item, "\tportrait " + k + "\n") || Has(item, "\tportrait " + k + "\r")) return *slot = n, 1;
    if (Has(item, "\thealthbar " + k + "\n") || Has(item, "\thealthbar " + k + "\r")) return *slot = n, 2;
    if (Has(item, "Infinity_CanLevelUp(" + k + ")")) return *slot = n, 3;
  }
  return -1;
}

inline bool TalkButton(const std::string& item) {
  return Has(item, "\"TACTBUTT\"") && (Has(item, "sequence 4\n") || Has(item, "sequence 4\r"));
}

// One of the buttons that open a list: the engine's four, or another mod's in their place (Blizzard in Baator cuts the abilities
// button in two halves with art of its own; the second opens list 106).
inline bool SelectButton(const std::string& item) {
  if (Has(item, "showContextMenu(")) return true;
  if (!Has(item, "\"TACTBUTT\"")) return false;
  for (int q = 0; q < 4; ++q)
    if (Has(item, "sequence " + std::to_string(q) + "\n") || Has(item, "sequence " + std::to_string(q) + "\r")) return true;
  return false;
}

// The lists another mod's buttons on the bottom bar open by number, showContextMenu(106): the engine's own bar has no button for
// them (106 = innate spells), so the hotbar must show them too. As Lua, "" = none.
inline std::string ExtraBarLists(const std::string& ui) {
  std::string list;
  const std::string call = "showContextMenu(";
  for (const auto& it : MenuItems(ui, "WORLD_ACTIONBAR_LEFT")) {
    const std::string text = ui.substr(it.begin, it.end - it.begin);
    for (size_t at = text.find(call); at != std::string::npos; at = text.find(call, at + 1)) {
      const size_t from = at + call.size(), to = text.find_first_not_of("0123456789", from);
      if (to == std::string::npos || to == from || to - from > 4 || text[to] != ')') continue;
      const std::string n = text.substr(from, to - from);
      if (!Has("," + list, "," + n + ",")) list += n + ",";
    }
  }
  return list.empty() ? list : "\n`\npstfBarExtra = {" + list + "}\n`\n";
}

// The four numbers of an item's `area` line.
inline bool ItemArea(const std::string& item, int a[4]) {
  const size_t at = item.find("area ");
  if (at == std::string::npos) return false;
  const char* p = item.c_str() + at + 5;
  for (int i = 0; i < 4; ++i) {
    char* end = nullptr;
    a[i] = static_cast<int>(std::strtol(p, &end, 10));
    if (end == p) return false;
    p = end;
  }
  return true;
}

// Where the level-up icon goes inside a portrait group (85 x 85, portrait at 6,4 74 x 58, health bar at 4,64): the spot UI.MENU
// gives it (69, 67 in the game's; Argent77's Level-Up Icon Tweaks moves it to 69, 5), or the portrait's top right corner with
// [menu] level_up_corner (PSTF_LVLTOP, modules/menu/level_icon.h). As a Lua chunk, for every layout of the bar.
inline std::string LevelSpotLua(const std::string& ui) {
  int spot[4] = {69, 67, 10, 10}, bg[4], lvl[4];
  bool have_bg = false, have_lvl = false;
  for (const auto& it : MenuItems(ui, "WORLD_ACTIONBAR_LEFT")) {
    const std::string text = ui.substr(it.begin, it.end - it.begin);
    int slot = -1;
    const int part = PortraitPart(text, &slot);
    if (slot != 0) continue;
    if (part == 0) have_bg = ItemArea(text, bg);
    if (part == 3) have_lvl = ItemArea(text, lvl);
  }
  if (have_bg && have_lvl) {
    const int s[4] = {lvl[0] - bg[0], lvl[1] - bg[1], lvl[2], lvl[3]};
    // outside its own group: not a spot we could scale
    if (s[0] >= 0 && s[1] >= 0 && s[2] > 0 && s[3] > 0 && s[0] + s[2] <= 85 && s[1] + s[3] <= 85)
      for (int i = 0; i < 4; ++i) spot[i] = s[i];
  }
  std::string at;
  for (int v : spot) at += (at.empty() ? "" : ", ") + std::to_string(v);
  return "\npstfLvlAt = {" + at + "}\nfunction pstfLvlSpot()\n\tif PSTF_LVLTOP == 1 then return 69, 5, 10, 10 end\n"
         "\treturn pstfLvlAt[1], pstfLvlAt[2], pstfLvlAt[3], pstfLvlAt[4]\nend\n";
}

// Lua placing the portrait column: left edge, top to bottom, vertically centred above the bottom bar (85 px), shrunk to fit
// (same offsets inside a group as the bar had: background 85 x 85 at its corner). With the big party there are eight places
// (six while the party takes no more: multiplayer without it), nine once a ninth member is in. On a narrow screen the column and the status icons beside it (to x 209) end above what stands
// on the bar's left end: the engine's formations bar (66 px high, 752 wide, centred), or the combat mode plaque.
// pstfPortRect(p) -> x, y, size: where the status icons go.
inline const char* kPortraitLua = R"LUA(
pstfBg3Ok = true
pstfPortParts = {{'Bg', 0, 0, 85, 85}, {'Pic', 6, 4, 74, 58}, {'Hp', 4, 64, 78, 16}, {'Lvl', pstfLvlSpot()}}
pstfPortKey = ''
function pstfPortPlaces()
	local n = PSTF_PARTY_MAX or 6
	if n <= 6 then return n end
	return math.max(PSTF_PartyLimit and PSTF_PartyLimit() <= 6 and 6 or 8, math.min(n, Infinity_GetNumCharacters()))
end
function pstfPortFoot(sw)
	local x0 = math.floor((sw - 1024) / 2)
	if x0 + 136 < 212 then return 85 + 66 end
	return x0 + 2 < 212 and 85 + 28 or 85
end
function pstfPortRect(p)
	local sw, sh = Infinity_GetScreenSize()
	local n, foot = pstfPortPlaces(), pstfPortFoot(sw)
	local g = math.min(85, math.floor((sh - foot - 8) / n))
	local y0 = math.max(4, math.floor((sh - foot - n * g) / 2))
	return 4, y0 + p * g, g
end
function pstfPortLayout()
	local sw, sh = Infinity_GetScreenSize()
	local key = sw .. ' ' .. sh .. ' ' .. pstfPortPlaces() .. ' ' .. table.concat({pstfLvlSpot()}, ',')
	if key == pstfPortKey then return false end
	pstfPortKey = key
	pstfPortParts[4] = {'Lvl', pstfLvlSpot()}
	for n = 0, (PSTF_PARTY_MAX or 6) - 1 do
		local x, y, g = pstfPortRect(n)
		local s = g / 85
		for _, p in ipairs(pstfPortParts) do
			Infinity_SetArea('pstfPort' .. p[1] .. n, x + math.floor(p[2] * s), y + math.floor(p[3] * s),
				math.max(1, math.floor(p[4] * s)), math.max(1, math.floor(p[5] * s)))
		end
	end
	if pstfStatusLayout then pstfStatusLayout() end  -- the icons beside them move along
	return false
end
)LUA";

// A portrait group of slot 5 made into slot `to` (party slots past the engine bar's six).
inline std::string PortraitForSlot(std::string item, int to) {
  const std::string k = std::to_string(to);
  for (const char* pat : {"getPortraitBg(5)", "getPortraitBgTooltip(5)", "Infinity_CanLevelUp(5)", "Infinity_OnPortraitLClick(5)",
                          "Infinity_OnPortraitRClick(5)", "Infinity_OnPortraitDblClick(5)", "IsPickPartySpriteDead(5)"}) {
    std::string from(pat), repl(pat);
    repl.replace(repl.find("(5)"), 3, "(" + k + ")");
    for (size_t at = item.find(from); at != std::string::npos; at = item.find(from, at + repl.size())) item.replace(at, from.size(), repl);
  }
  for (const std::string kw : {"portrait", "healthbar"}) {
    for (const char* eol : {"\n", "\r"}) {
      const std::string from = "\t" + kw + " 5" + eol, repl = "\t" + kw + " " + k + eol;
      for (size_t at = item.find(from); at != std::string::npos; at = item.find(from, at + repl.size())) item.replace(at, from.size(), repl);
    }
  }
  // conditions on the slot number ("Infinity_GetNumCharacters() > 5", "draggedPortrait ~= 5",
  // "mouseOverPortrait = 5")
  for (const char* pat : {"> 5", "~= 5", "Portrait = 5"}) {
    std::string from(pat), repl(pat);
    repl.replace(repl.size() - 1, 1, k);
    for (size_t at = item.find(from); at != std::string::npos; at = item.find(from, at + repl.size())) item.replace(at, from.size(), repl);
  }
  // any other "(5)" argument in its Lua (e.g. a party helper) follows the slot too
  for (size_t at = item.find("(5)"); at != std::string::npos; at = item.find("(5)", at + 3)) item.replace(at, 3, "(" + k + ")");
  return item;
}

// In the column an empty slot shows nothing (the bar showed an empty socket ornament there): the
// background part (0) gets an `enabled` of its own.
inline std::string OnlyIfFilled(int part, int slot) {
  return part == 0 ? "\n\t\tenabled \"Infinity_GetNumCharacters() > " + std::to_string(slot) + "\"" : std::string();
}

// Hotbar slot background: black under every entry, as the spell icons' own black squares, so item and
// weapon icons (transparent, drawn at their own aspect) sit on the same black square.
inline constexpr const char* kBarSlotFill = "\t\tfill 0 0 0 255\n";

// Talk is hidden on a non-party creature's turn (the hotbar is too); without our HUD Lua it always shows.
inline constexpr const char* kTalkEnabled = "\n\t\tenabled \"pstfTalkShown == nil or pstfTalkShown()\"";

// UI.MENU with the BG3 layout, or `ui` itself (and *why set) when the bar is not as expected.
// party_max > 6: slots 6.. get portrait groups of their own (copies of slot 5's, renumbered).
inline std::string Bg3Layout(const std::string& ui, std::string* why = nullptr, int party_max = 6) {
  size_t menu_end = 0;
  const auto items = MenuItems(ui, "WORLD_ACTIONBAR_LEFT", &menu_end);
  if (items.empty()) {
    if (why) *why = "no WORLD_ACTIONBAR_LEFT menu";
    return ui;
  }
  static const char* kPart[] = {"Bg", "Pic", "Hp", "Lvl"};
  std::string moved;
  std::string slot5[4];
  std::vector<MenuItem> cut;
  MenuItem talk;  // end == 0: none
  int parts = 0, selects = 0;
  for (const auto& it : items) {
    const std::string text = ui.substr(it.begin, it.end - it.begin);
    int slot = -1;
    const int part = PortraitPart(text, &slot);
    if (part >= 0) {
      const size_t brace = text.find('{');
      moved += text.substr(0, brace + 1) + "\n\t\tname \"pstfPort" + kPart[part] + std::to_string(slot) + "\"" +
               OnlyIfFilled(part, slot) + text.substr(brace + 1) + "\n";
      if (slot == 5) slot5[part] = text;
      cut.push_back(it);
      ++parts;
    } else if (SelectButton(text)) {
      cut.push_back(it);
      ++selects;
    } else if (TalkButton(text) && !Has(text, "enabled")) {
      talk = it;
    }
  }
  if (parts != 24 || selects < 4) {
    if (why) *why = "bottom bar not as expected (" + std::to_string(parts) + " portrait items, " + std::to_string(selects) + " select buttons)";
    return ui;
  }
  for (int s = 6; s < party_max; ++s)
    for (int part = 0; part < 4; ++part) {
      const std::string text = PortraitForSlot(slot5[part], s);
      const size_t brace = text.find('{');
      moved += text.substr(0, brace + 1) + "\n\t\tname \"pstfPort" + kPart[part] + std::to_string(s) + "\"" +
               OnlyIfFilled(part, s) + text.substr(brace + 1) + "\n";
    }
  const std::string open_old = "onOpen \"horribleTimeFrameOffset = 0\"";
  const size_t open_at = ui.find(open_old);
  if (open_at == std::string::npos || open_at > items.front().begin) {
    if (why) *why = "bottom bar open/close hooks not found";
    return ui;
  }
  std::string out;
  size_t from = 0;
  for (const auto& c : cut) {
    if (talk.end && talk.begin >= from && talk.end <= c.begin) {
      // the Talk button keeps its place; only an `enabled` is added after its brace
      const size_t brace = ui.find('{', talk.begin) + 1;
      out += ui.substr(from, brace - from) + kTalkEnabled;
      from = brace;
    }
    out += ui.substr(from, c.begin - from);
    from = c.end;
  }
  if (talk.end && talk.begin >= from) {
    const size_t brace = ui.find('{', talk.begin) + 1;
    out += ui.substr(from, brace - from) + kTalkEnabled;
    from = brace;
  }
  out += ui.substr(from);
  // the portrait column and the hotbar go (back) on top of the bar whenever it opens (pstfHudGuard)
  const std::string open_new = "onOpen \"horribleTimeFrameOffset = 0 if pstfHudRaise then pstfHudRaise() end\"";
  out.replace(out.find(open_old), open_old.size(), open_new);
  out += "\n`" + LevelSpotLua(ui) + kPortraitLua + "`\nmenu\n{\n\tname 'PSTF_PORTRAITS'\n\talign left top\n\tignoreEsc\n\tignoreFocus 1\n"
         "\tlabel\n\t{\n\t\tarea 0 0 1 1\n\t\tenabled \"pstfPortLayout()\"\n\t}\n" + moved + "}\n";
  if (why) why->clear();
  return out;
}

// --- the engine's own bar with the big party (no BG3 layout) ---
// The engine's six 85 px groups fill the bar from x 338 to 848, with buttons on both sides. With the big party on the
// bar has eight places, however few members there are (one look for every party; an empty place shows the game's
// empty socket, PRTRTNO0/1, sized to the place), and nine once a ninth member is in:
// the buttons move apart into the empty grille beside the 1024 px bar, up to 85 px each way, so eight groups are as large as six were (nine: 75 px).
// A narrower screen moves them as far as it can (4:3 not at all) and the portraits shrink to what is left, in their own
// shape, with the gaps between them closed up. The bar's background has the sockets painted in, so it is laid over again in
// three pieces (PFBARL/M/R.MOS, tools/make_bar_mos.py). The original areas are kept in pstfBarOrig.
inline const char* kClassicLua = R"LUA(
pstfBarKey = nil
-- the big party's places whatever its size; the engine's own six where the party takes no more (multiplayer without it)
function pstfBarPlaces()
	local n = Infinity_GetNumCharacters()
	if n <= 6 and PSTF_PartyLimit and PSTF_PartyLimit() <= 6 then return 6 end
	return n > 8 and 9 or 8
end
function pstfBarIsSmall() return pstfBarPlaces() > 6 end
-- how far the buttons on each side move out
function pstfBarShift()
	if not pstfBarIsSmall() or not PSTF_MoveItem then return 0 end
	local sw, sh = Infinity_GetScreenSize()
	return math.max(0, math.min(85, math.floor((sw - 1024) / 2)))
end
function pstfBarWide() return pstfBarShift() > 0 end
-- the empty socket art of place p (the engine alternates two pictures); a member's place shows none
function pstfBarEmpty(p) return p < pstfBarPlaces() and Infinity_GetNumCharacters() <= p end
function pstfBarSocket(p) return p % 2 == 1 and 'prtrtno0' or 'prtrtno1' end
-- portrait group of slot p in the bar's own px (the bar is 1024 x 85, x may lie outside): x, y, width
function pstfBarSlot(p)
	if not pstfBarIsSmall() then return 338 + p * 85, 0, 85 end
	local d = pstfBarShift()
	local w = (510 + 2 * d) / pstfBarPlaces()
	return 338 - d + math.floor(p * w), 4, w
end
function pstfBarFit()
	local small, d = pstfBarIsSmall(), pstfBarShift()
	local lx, ly, lw, lh = pstfLvlSpot()
	local key = (small and d * 16 + pstfBarPlaces() or -1) .. ' ' .. lx .. ' ' .. ly
	if key == pstfBarKey then return false end
	pstfBarKey = key
	for n, o in pairs(pstfBarOrig) do
		local x = o[1]
		if n:sub(1, 3) == 'Btn' then x = x < 338 and x - d or x + d end
		-- not Infinity_SetArea: the wheel buttons' click shapes (boundingPoints) must move along
		(PSTF_MoveItem or Infinity_SetArea)('pstfClassic' .. n, x, o[2], o[3], o[4])
	end
	if not small then
		for p = 0, 5 do
			Infinity_SetArea('pstfClassicBg' .. p, 338 + p * 85, 0, 85, 85)
			Infinity_SetArea('pstfClassicLvl' .. p, 338 + p * 85 + lx, ly, lw, lh)
		end
		return false
	end
	Infinity_SetArea('pstfClassicBackL', -d, 0, 111, 85)
	Infinity_SetArea('pstfClassicBackM', 111 - d, 0, 736 + 2 * d, 85)
	Infinity_SetArea('pstfClassicBackR', 847 + d, 0, 177, 85)
	for p = 0, pstfBarPlaces() - 1 do
		local x, _, g = pstfBarSlot(p)
		-- 60 x 47 in a 63.75 px group (52 x 41 with nine), the engine's 74 x 58 in an 85 px one
		local w = math.min(74, math.floor(g - 3.75))
		local h = math.floor(w * 58 / 74 + 0.5)
		local t = (h - 47) / 11
		local y, hy = math.floor(9 - 5 * t + 0.5), math.floor(60 + 4 * t + 0.5)
		local hw = math.min(78, math.floor(g - 1.75))
		local hx = x + math.floor((g - hw) / 2 + 0.5)
		-- empty socket: square, its hole where the portrait would be (the engine's 85 px one sits 4 px above the portrait)
		local s = math.min(85, math.floor(g))
		Infinity_SetArea('pstfClassicBg' .. p, x + math.floor((g - s) / 2 + 0.5), math.max(0, y - math.floor(4 * s / 85 + 0.5)), s, s)
		Infinity_SetArea('pstfClassicPic' .. p, x + math.floor((g - w) / 2 + 0.5), y, w, h)
		Infinity_SetArea('pstfClassicHp' .. p, hx, hy, hw, 16)
		if ly + lh <= 62 then  -- on the portrait: the same distance from its right and top edge
			Infinity_SetArea('pstfClassicLvl' .. p, x + math.floor((g - w) / 2 + 0.5) + w - (80 - lx), y + ly - 4, lw, lh)
		else
			Infinity_SetArea('pstfClassicLvl' .. p, hx + hw - (82 - lx), hy + ly - 64, lw, lh)
		end
	end
	return false
end
)LUA";

// UI.MENU whose bottom bar has 9 portrait groups, or `ui` itself (and *why set) when the bar is not the engine's: the BG3
// layout has taken its portraits out already (and has 9 of them), or a mod changed it.
constexpr int kBarSlots = 9;
inline std::string ClassicBarBig(const std::string& ui, std::string* why = nullptr) {
  auto fail = [&](const char* w) {
    if (why) *why = w;
    return ui;
  };
  static const char* kPart[] = {"Bg", "Pic", "Hp", "Lvl"};
  const auto items = MenuItems(ui, "WORLD_ACTIONBAR_LEFT");
  std::string out, lua, slot5[4], orig;
  size_t from = 0, last = 0;
  int parts = 0, buttons = 0;
  auto named = [](const std::string& text, const std::string& name, const std::string& more) {
    const size_t brace = text.find('{');
    return text.substr(0, brace + 1) + "\n\t\tname \"pstfClassic" + name + "\"" + more + text.substr(brace + 1);
  };
  // a place's background shows only while it is empty: the empty socket, our pick for places 6 to 8 too
  auto socket = [&](std::string text, int slot) {
    const std::string k = std::to_string(slot), old = "mosaic lua \"getPortraitBg(" + k + ")\"";
    const size_t at = text.find(old);
    if (at != std::string::npos) text.replace(at, old.size(), "mosaic lua \"pstfBarSocket(" + k + ")\"");
    return named(text, "Bg" + k, "\n\t\tenabled \"pstfBarEmpty(" + k + ")\"");
  };
  auto back = [](const char* piece) {
    return std::string("\tlabel\n\t{\n\t\tname \"pstfClassicBack") + piece + "\"\n\t\tarea 0 0 1 1\n\t\tenabled \"pstfBarWide()\"\n\t\tmosaic \"PFBAR" + piece +
           "\"\n\t}\n";
  };
  for (const auto& it : items) {
    const std::string text = ui.substr(it.begin, it.end - it.begin);
    int slot = -1, a[4];
    const int part = PortraitPart(text, &slot);
    if (!ItemArea(text, a)) {
      if (part < 0) continue;  // the frame times label
      return fail("a portrait item has no area");
    }
    if (Has(text, "\tname ")) return fail("the bar's items already have names");
    const std::string name = part < 0 ? "Btn" + std::to_string(buttons++) : std::string(kPart[part]) + std::to_string(slot);
    out += ui.substr(from, it.begin - from);
    if (!from) out += "\tlabel\n\t{\n\t\tarea 0 0 1 1\n\t\tenabled \"pstfBarFit()\"\n\t}\n" + back("M") + back("L") + back("R");
    out += part == 0 ? socket(text, slot) : named(text, name, "");
    orig += name + " = {" + std::to_string(a[0]) + ", " + std::to_string(a[1]) + ", " +
            std::to_string(a[2]) + ", " + std::to_string(a[3]) + "}, ";
    from = it.end;
    if (part < 0) continue;
    last = out.size();
    if (slot == 5) slot5[part] = text;
    ++parts;
  }
  if (parts != 24) return fail("the bottom bar does not hold six portrait groups");
  out += ui.substr(from);
  std::string more;
  for (int s = 6; s < kBarSlots; ++s)
    for (int part = 0; part < 4; ++part)
      more += "\n" + (part == 0 ? socket(PortraitForSlot(slot5[part], s), s)
                                : named(PortraitForSlot(slot5[part], s), std::string(kPart[part]) + std::to_string(s), OnlyIfFilled(part, s)));
  out.insert(last, more);
  out += "\n`\npstfBarOrig = {" + orig + "}" + LevelSpotLua(ui) + kClassicLua + "`\n";
  if (why) why->clear();
  return out;
}

}  // namespace pstf::tbc
