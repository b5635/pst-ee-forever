// SPDX-License-Identifier: GPL-2.0-or-later
// The bottom of the screen with a party of six to nine, as the player sees it: the HUD's, the bar's, Reform Party's and the
// Reveal button's own Lua run in Lua 5.2 with the engine's functions stubbed, on seven screens, both layouts, with the
// formations bar, the Quickloot bar or neither open, with no, a few and all status icons. Nothing may lie over anything else, stick out
// of the screen or get too small to read and hit. Also the multiplayer lobby's nine rows and the save rows' nine faces.
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}
#include "mini_test.h"
#include "modules/menu/level_icon.h"
#include "modules/menu/reveal_menu.h"
#include "modules/mp/lobby_rows.h"
#include "modules/party/pick_party.h"
#include "modules/party/save_list.h"
#include "modules/tbc/hud.h"
#include "modules/tbc/ui_layout.h"

using namespace pstf;

namespace {

const char* kStubs = R"LUA(
SW, SH, PARTY, OPEN, LIMIT, AREA = 1024, 768, 6, {}, 9, {}
toolbarTop = 85
function Infinity_GetScreenSize() return SW, SH end
function Infinity_SetArea(n, x, y, w, h) AREA[n] = {x, y, w, h} end
PSTF_MoveItem = Infinity_SetArea
function PSTF_PartyLimit() return LIMIT end
function Infinity_IsMenuOnStack(n) return OPEN[n] == true or n == 'PSTF_REVEAL' end
function Infinity_GetNumCharacters() return PARTY end
function Infinity_GetContentHeight() return 20 end
function Infinity_FetchString() return 'x' end
function Infinity_GetINIValue(a, b, d) return d end
function pstfTx(k) return k end
function pstfT(k) return k end
worldScreen = {GetPickPartyCharacterId = function(_, k) return k < PICKS and 100 + k or -1 end}
e = {GetActiveEngine = function() return worldScreen end}
)LUA";

// Every `...` chunk of a menu text.
std::string Chunks(const std::string& ui) {
  std::string out;
  for (size_t a = ui.find('`'); a != std::string::npos; a = ui.find('`', a + 1)) {
    const size_t b = ui.find('`', a + 1);
    if (b == std::string::npos) break;
    out += ui.substr(a + 1, b - a - 1) + "\n";
    a = b;
  }
  return out;
}

// WORLD_ACTIONBAR_LEFT with the engine's own areas (UI.MENU of 3.2.2): the buttons left and right, six portrait groups.
std::string Bar() {
  std::string bar = "menu\n{\n\tname \"WORLD_ACTIONBAR_LEFT\"\n\tonOpen \"horribleTimeFrameOffset = 0\"\n";
  for (const char* a : {"84 57 25 24", "84 30 25 24", "84 2 25 24", "110 0 45 85", "156 0 45 85", "202 0 45 85", "248 0 45 85", "294 0 45 85",
                        "7 7 73 75", "849 2 25 24", "849 57 25 24", "880 13 31 29", "956 43 32 29", "994 30 25 24"})
    bar += std::string("\tbutton\n\t{\n\t\tarea ") + a + "\n\t\tbam \"CIRCBUTT\"\n\t}\n";
  for (int n = 5; n >= 0; --n) {
    const std::string k = std::to_string(n), x = std::to_string(338 + 85 * n), xp = std::to_string(344 + 85 * n), xh = std::to_string(342 + 85 * n),
                      xl = std::to_string(407 + 85 * n);
    bar += "\ttext\n\t{\n\t\tarea " + x + " 0 85 85\n\t\tmosaic lua \"getPortraitBg(" + k + ")\"\n\t}\n";
    bar += "\tbutton\n\t{\n\t\tarea " + xp + " 4 74 58\n\t\tportrait " + k + "\n\t\taction \"Infinity_OnPortraitLClick(" + k + ")\"\n\t}\n";
    bar += "\tbutton\n\t{\n\t\tarea " + xh + " 64 78 16\n\t\thealthbar " + k + "\n\t}\n";
    bar += "\tbutton \n\t{\n\t\tarea " + xl + " 67 10 10\n\t\tenabled \"Infinity_CanLevelUp(" + k + ")\"\n\t\tbam \"LVLBUTT\"\n\t}\n";
  }
  return bar + "}\n";
}

struct State {
  lua_State* L = luaL_newstate();
  State() { luaL_openlibs(L), Do(kStubs); }
  ~State() { lua_close(L); }
  std::string Do(const std::string& code) {
    std::string r;
    if (luaL_loadbuffer(L, code.data(), code.size(), "t") != LUA_OK || lua_pcall(L, 0, 1, 0) != LUA_OK) {
      r = lua_tostring(L, -1);
      CHECK_MSG(false, r.c_str());
    } else if (lua_isstring(L, -1)) {
      r = lua_tostring(L, -1);
    }
    lua_pop(L, 1);
    return r;
  }
};

// Rects in screen px by group; two rects of one group may touch each other only where `alone` is false.
const char* kCheck = R"LUA(
local function over(a, b) return a[2] < b[2] + b[4] and b[2] < a[2] + a[4] and a[3] < b[3] + b[5] and b[3] < a[3] + a[5] end
function shot(classic, icons)
	local R, bad = {}, {}
	local x0 = math.floor((SW - 1024) / 2)
	local function add(group, name, dx, dy)
		local a = AREA[name]
		if a and a[1] > -90 and a[3] > 1 then R[#R + 1] = {name, a[1] + (dx or 0), a[2] + (dy or 0), a[3], a[4], group} end
	end
	local function box(group, r) if r then R[#R + 1] = {group, r[1], r[2], r[3], r[4], group} end end
	box('formations', pstfFormationRect(SW, SH))
	box('quickloot', pstfQuickLootRect(SW, SH))
	add('mode', 'pstfMode') add('reveal', 'pstfReveal')
	for _, n in ipairs({'pstfPanel', 'pstfEndTurn'}) do add(n, n) end
	for k = 1, #pstfBar do add('hot' .. k, 'pstfBarHit' .. k) end
	local pre = classic and 'pstfClassic' or 'pstfPort'
	local dx, dy = classic and x0 or 0, classic and SH - 85 or 0
	for p = 0, PARTY - 1 do
		add('face' .. p, pre .. 'Pic' .. p, dx, dy)
		add('hp' .. p, pre .. 'Hp' .. p, dx, dy)
		for i = 1, icons do add('st' .. p .. '_' .. i, 'pstfSt' .. p .. '_' .. i .. 'O') end
	end
	if classic then for n in pairs(pstfBarOrig) do if n:sub(1, 3) == 'Btn' then add(n, 'pstfClassic' .. n, dx, dy) end end end
	local function say(...) bad[#bad + 1] = string.format(...) end
	local seen = {}
	for i, a in ipairs(R) do
		seen[a[6]] = a
		if a[2] < 0 or a[3] < 0 or a[2] + a[4] > SW or a[3] + a[5] > SH then say('%s off the screen (%d,%d %dx%d)', a[1], a[2], a[3], a[4], a[5]) end
		for j = 1, i - 1 do
			local b = R[j]
			if over(a, b) and not (a[1]:sub(1, 14) == 'pstfClassicBtn' and b[1]:sub(1, 14) == 'pstfClassicBtn') then
				say('%s (%d,%d %dx%d) over %s (%d,%d %dx%d)', a[1], a[2], a[3], a[4], a[5], b[1], b[2], b[3], b[4], b[5])
			end
		end
	end
	for p = 0, PARTY - 1 do
		local f, h = seen['face' .. p], seen['hp' .. p]
		if not f or not h then say('member %d has no portrait or health bar', p + 1)
		else
			if f[4] < 48 or f[5] < 37 then say('portrait %d is only %dx%d', p + 1, f[4], f[5]) end
			if math.abs(f[4] / f[5] - 74 / 58) > 0.06 then say('portrait %d is out of shape: %dx%d', p + 1, f[4], f[5]) end
			if h[4] < 50 or h[5] < 11 then say('health bar %d is only %dx%d', p + 1, h[4], h[5]) end
		end
		for i = 1, icons do if not seen['st' .. p .. '_' .. i] then say('status %d of member %d is missing', i, p + 1) end end
	end
	for _, n in ipairs({'mode', 'reveal', 'pstfPanel', 'pstfEndTurn'}) do if not seen[n] then say('%s is missing', n) end end
	if seen.mode and seen.mode[4] < 120 then say('the mode label has only %d px', seen.mode[4]) end
	return table.concat(bad, '; ')
end
)LUA";

struct Screen {
  int w, h;
};
constexpr Screen kScreens[] = {{1024, 768}, {1152, 864}, {1280, 720}, {1366, 768}, {1920, 1080}, {2560, 1440}, {3440, 1440}};

void Walk(bool classic) {
  std::string why;
  const std::string menu = classic ? tbc::ClassicBarBig(Bar(), &why) : tbc::Bg3Layout(
      [] {  // the BG3 transform wants the engine's four select buttons
        std::string b = Bar();
        for (int q = 0; q < 5; ++q)
          b.insert(b.rfind("}\n"), "\tbutton\n\t{\n\t\tarea 110 0 45 85\n\t\tbam \"TACTBUTT\"\n\t\tsequence " + std::to_string(q) + "\n\t}\n");
        return b;
      }(), &why, 9);
  CHECK_MSG(why.empty(), why.c_str());
  State s;
  s.Do(Chunks(menu));
  s.Do(Chunks(tbc::BuildHudMenu(!classic, 9, "Home")));
  s.Do(Chunks(menu::RevealMenu(true)));
  s.Do(kCheck);
  int looked = 0;
  for (const Screen sc : kScreens)
    for (int party = 1; party <= 9; ++party)
      for (const char* open : {"", "WORLD_QUICKLOOT", "WORLD_FORMATION"})
        for (int icons : {0, 3, 8}) {
          char c[1024];
          std::snprintf(c, sizeof c,
                        "SW, SH, PARTY, OPEN = %d, %d, %d, {['%s'] = true}\n"
                        "pstfTbc.on = true pstfStat = {}\n"
                        "for p = 0, PARTY - 1 do pstfStat[p] = {} for i = 1, %d do pstfStat[p][i] = {b = 'x', n = -1, r = 1} end end\n"
                        "pstfBar = {} for k = 1, 18 do pstfBar[k] = {row = k < 9 and 1 or 2, w = 32, h = 32, on = true} end\n"
                        "%s\n"
                        "pstfBarLayout(SW, SH) pstfStatusLayout() pstfRevealLayout()\n"
                        "return shot(%s, %d)",
                        sc.w, sc.h, party, open, icons, classic ? "pstfBarFit()" : "pstfPortLayout()", classic ? "true" : "false", icons);
          const std::string bad = s.Do(c);
          char at[1200];
          std::snprintf(at, sizeof at, "%s %dx%d party %d open '%s' icons %d: %.900s", classic ? "classic" : "bg3", sc.w, sc.h, party, open, icons,
                        bad.c_str());
          CHECK_MSG(bad.empty(), at);
          ++looked;
        }
  CHECK(looked == 7 * 9 * 3 * 3);
}

}  // namespace

TEST_CASE("big layout: BG3 bar, portrait column, status icons, plaque, magnifier, formations and Quickloot bars keep clear") { Walk(false); }
TEST_CASE("big layout: classic bar, portraits, status icons, plaque, magnifier, formations and Quickloot bars keep clear") { Walk(true); }

TEST_CASE("big layout: the level-up icon in the health bar, in the portrait's corner, or where another mod puts it") {
  auto swap = [](std::string t, const std::string& a, const std::string& b) {
    for (size_t at = t.find(a); at != std::string::npos; at = t.find(a, at + b.size())) t.replace(at, a.size(), b);
    return t;
  };
  std::string bar = Bar();
  for (int q = 0; q < 5; ++q)
    bar.insert(bar.rfind("}\n"), "\tbutton\n\t{\n\t\tarea 110 0 45 85\n\t\tbam \"TACTBUTT\"\n\t\tsequence " + std::to_string(q) + "\n\t}\n");
  // Argent77's Level-Up Icon Tweaks: both of its components
  const std::string a7 = swap(swap(bar, " 67 10 10\n", " 5 10 10\n"), "enabled \"Infinity_CanLevelUp", "enabled \"isLevelUpIconEnabled() and Infinity_CanLevelUp");
  // which part of member p the icon lies in, and its distance from the portrait's right and top edge
  const char* kWhere = R"LUA(
function where(pre, p, face)
	local l = AREA[pre .. 'Lvl' .. p]
	local function inside(b) return l[1] >= b[1] and l[2] >= b[2] and l[1] + l[3] <= b[1] + b[3] and l[2] + l[4] <= b[2] + b[4] end
	local f, h = face or AREA[pre .. 'Pic' .. p], face and {342 + p * 85, 64, 78, 16} or AREA[pre .. 'Hp' .. p]
	if inside(f) then
		local right, top = f[1] + f[3] - l[1] - l[3], l[2] - f[2]
		return right <= 2 and top <= 2 and 'corner' or 'face ' .. right .. ' ' .. top
	end
	return inside(h) and 'bar' or 'outside'
end)LUA";
  for (const bool mod : {false, true}) {
    const std::string& ui = mod ? a7 : bar;
    const std::string off = mod ? "corner" : "bar";
    for (int kind = 0; kind < 3; ++kind) {  // the left column, the classic bar with the big party, the game's own bar
      std::string why;
      bool ok = false;
      const std::string laid = kind == 0 ? tbc::Bg3Layout(ui, &why, 9) : kind == 1 ? tbc::ClassicBarBig(ui, &why) : ui;
      const std::string out = menu::AddLevelIcon(laid, &ok, &why);
      CHECK_MSG(ok, why.c_str());
      if (kind < 2) CHECK(out == laid);
      if (mod) CHECK(out.find("isLevelUpIconEnabled() and Infinity_CanLevelUp(5)") != std::string::npos);
      State s;
      s.Do(Chunks(out));
      s.Do("PSTF_PARTY_MAX = 9");
      s.Do(kWhere);
      const std::string fit = kind == 0 ? "pstfPortLayout() " : kind == 1 ? "pstfBarFit() " : "pstfLvlFit() ";
      for (const Screen sc : kScreens)
        for (const int party : {6, 8, 9}) {
          if (kind == 2 && party > 6) continue;
          for (int p = 0; p < party; ++p) {
            const std::string n = std::to_string(p), set = "SW, SH, PARTY = " + std::to_string(sc.w) + ", " + std::to_string(sc.h) + ", " + std::to_string(party) + " ";
            const std::string look = fit + (kind == 2 ? "return where('pstf', " + n + ", {344 + 85 * " + n + ", 4, 74, 58})"
                                                      : "return where('" + std::string(kind == 0 ? "pstfPort" : "pstfClassic") + "', " + n + ")");
            // off, on, off again: the switch works while the game runs
            const std::string was = s.Do(set + "PSTF_LVLTOP = nil " + look), on = s.Do("PSTF_LVLTOP = 1 " + look), back = s.Do("PSTF_LVLTOP = 0 " + look);
            const std::string at = std::to_string(kind) + (mod ? " A7 " : " ") + set + "member " + n + ": " + was + ", " + on + ", " + back;
            CHECK_MSG(was == off && on == "corner" && back == off, at.c_str());
          }
        }
      if (kind == 1) {  // six places: the engine's own areas
        const std::string get = "pstfBarFit() return table.concat(AREA.pstfClassicLvl5, ' ')";
        CHECK(s.Do("LIMIT, PARTY, PSTF_LVLTOP = 6, 6, 0 " + get) == (mod ? "832 5 10 10" : "832 67 10 10"));
        CHECK(s.Do("PSTF_LVLTOP = 1 " + get) == "832 5 10 10");
      }
    }
  }
  // not the bar we know: untouched
  bool ok = true;
  std::string why;
  const std::string odd = "menu\n{\n\tname \"WORLD_ACTIONBAR_LEFT\"\n\tbutton\n\t{\n\t\tarea 1 1 1 1\n\t\tenabled \"Infinity_CanLevelUp(0)\"\n\t}\n}\n";
  CHECK(menu::AddLevelIcon(odd, &ok, &why) == odd && !ok);
}

TEST_CASE("big layout: six places while the party takes only six") {
  std::string why;
  State s;
  s.Do(Chunks(tbc::ClassicBarBig(Bar(), &why)));
  s.Do("LIMIT, PARTY, SW, SH = 6, 4, 1920, 1080 pstfBarFit()");
  CHECK(s.Do("return AREA.pstfClassicPic5[1] .. ' ' .. AREA.pstfClassicBg5[1] .. ' ' .. pstfBarPlaces()") == "769 763 6");
  s.Do("PARTY = 7 pstfBarFit()");  // a host's bigger party
  CHECK(s.Do("return pstfBarPlaces()") == "8");
}

TEST_CASE("big layout: the mode plaque stays put whatever opens, however many members") {
  for (const bool classic : {false, true}) {
    std::string why;
    State s;
    if (classic) s.Do(Chunks(tbc::ClassicBarBig(Bar(), &why)));
    s.Do(Chunks(tbc::BuildHudMenu(!classic, 9, "Home")));
    s.Do("pstfBg3 = " + std::string(classic ? "false" : "true") + " pstfPortRect = function() return 4, 4, 60 end");
    for (const Screen sc : kScreens) {
      const std::string set = "SW, SH = " + std::to_string(sc.w) + ", " + std::to_string(sc.h) + " ";
      const std::string put = " pstfBarLayout(SW, SH) return table.concat(pstfModeAt, ',')";
      const std::string was = s.Do(set + "PARTY, OPEN = 7, {}" + put);
      CHECK(!was.empty());
      CHECK(s.Do(set + "PARTY, OPEN = 9, {WORLD_FORMATION = true}" + put) == was);
      CHECK(s.Do(set + "PARTY, OPEN = 8, {WORLD_QUICKLOOT = true}" + put) == was);
    }
  }
}

TEST_CASE("big layout: Reform Party's slots, buttons and texts keep clear with up to nine") {
  State s;
  s.Do(party::kPickLua);
  s.Do(R"LUA(
function look()
	pstfPickLayout()
	local n, x0, bad = pstfPickPlaces(), math.floor((SW - 1024) / 2), {}
	local stop = 0
	for k = 0, n - 1 do
		local b, p = AREA['pstfPickBg' .. k], AREA['pstfPickPic' .. k]
		if b[1] < stop then bad[#bad + 1] = 'slot ' .. k .. ' over the one before' end
		if p[3] < 56 or p[4] < 42 then bad[#bad + 1] = 'slot ' .. k .. ' is only ' .. p[3] .. 'x' .. p[4] end
		if b[2] < 0 or b[2] + b[4] > 72 then bad[#bad + 1] = 'slot ' .. k .. ' over the help text' end
		if b[1] + x0 < 0 then bad[#bad + 1] = 'slot ' .. k .. ' off the screen' end
		stop = b[1] + b[3]
	end
	for i = 1, 4 do
		local b = AREA['pstfPickBtn' .. i]
		if b[1] < stop + 8 then bad[#bad + 1] = 'button ' .. i .. ' over the slots' end
		if b[1] + b[3] + x0 > SW then bad[#bad + 1] = 'button ' .. i .. ' off the screen' end
	end
	local panel = AREA.pstfPickPanel
	if panel[1] + panel[3] > AREA.pstfPickBtn1[1] or panel[1] + panel[3] < stop then bad[#bad + 1] = 'the confirm panel does not cover the row' end
	return table.concat(bad, '; ')
end)LUA");
  for (const Screen sc : kScreens)
    for (int picks = 0; picks <= 10; ++picks) {
      const std::string set = "SW, SH, PICKS = " + std::to_string(sc.w) + ", " + std::to_string(sc.h) + ", " + std::to_string(picks) + " ";
      const std::string bad = s.Do(set + "return look()");
      CHECK_MSG(bad.empty(), (std::to_string(sc.w) + " wide, " + std::to_string(picks) + " in the list: " + bad).c_str());
      CHECK(s.Do("return pstfPickPlaces()") == std::to_string(picks <= 7 ? 7 : picks >= 9 ? 9 : 8));
    }
  // wide: the engine's own slot size and gaps
  CHECK(s.Do("SW, PICKS = 1920, 9 pstfPickLayout() local a, b = AREA.pstfPickBg0, AREA.pstfPickBg8 return a[3] .. ' ' .. AREA.pstfPickBtn1[1] - b[1] - b[3]") ==
        "80 96");
}

TEST_CASE("big layout: the multiplayer lobby holds nine characters") {
  std::ifstream f(std::string(PSTF_SOURCE_DIR) + "/data/mp/mp_ui.menu", std::ios::binary);
  const std::string ui((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  CHECK(ui.size() > 10000);
  std::string why = "x";
  const std::string out = mp::LobbyLayout(ui, &why);
  CHECK_MSG(why.empty(), why.c_str());
  struct Box {
    int x, y, w, h;
  };
  auto over = [](const Box& a, const Box& b) { return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h; };
  const size_t menu = out.find("name 'MP_LOBBY'"), open = out.rfind('{', menu), close = party::pick_detail::MatchBrace(out, open);
  std::vector<Box> ground(10, Box{0, 0, 0, 0});
  std::vector<std::vector<Box>> parts(10);
  for (const auto& it : party::pick_detail::Items(out, open, close)) {
    const std::string t = out.substr(it.begin, it.end - it.begin);
    const size_t s = t.find("mpSlotUsed(");
    if (s == std::string::npos) continue;
    const int row = std::atoi(t.c_str() + s + 11);
    Box b{};
    CHECK(std::sscanf(t.c_str() + t.find("area "), "area %d %d %d %d", &b.x, &b.y, &b.w, &b.h) == 4);
    CHECK(row >= 1 && row <= 9);
    if (b.w == 614) ground[row] = b;
    else if (t.find("fill") == std::string::npos && t.find("mpReadyClick") == std::string::npos) parts[row].push_back(b);  // edges and the click over its own box aside
  }
  for (int r = 1; r <= 9; ++r) {
    const Box g = ground[r];
    CHECK(g.y >= 116 && g.y + g.h <= 654 && g.x >= 44);  // inside the panel, under its title
    if (r > 1) CHECK(g.y >= ground[r - 1].y + ground[r - 1].h + 2);
    CHECK(parts[r].size() == 6);  // face, name, player, Change Player, Ready box, Ready text
    for (size_t i = 0; i < parts[r].size(); ++i) {
      const Box& p = parts[r][i];
      CHECK(p.x >= g.x && p.y >= g.y && p.x + p.w <= g.x + g.w && p.y + p.h <= g.y + g.h);
      CHECK(p.h >= 22);
      for (size_t j = 0; j < i; ++j) CHECK(!over(p, parts[r][j]));
    }
    const std::string n = std::to_string(r);
    CHECK(out.find("mpReadyClick(" + n + ")") != std::string::npos && out.find("mpChangePlayerClick(" + n + ")") != std::string::npos);
    CHECK(out.find("mpaCharacters[" + n + "][\"portrait\"]") != std::string::npos && out.find("multiplayerLocalPlayerID == 1 and " + n + " ~= 1") != std::string::npos);
  }
  // the added rows' data and the host's "slot 7 given to" line
  State s;
  s.Do("mpaCharacters = {} uiStrings = {MULTIPLAYER_SLOT_6_ASSIGNED_TO = 'A has assigned Slot 6 to B'} function getUiString(k) return uiStrings[k] end " +
       mp::LobbyRowsLua());
  CHECK(s.Do("return mpaCharacters[9].portrait .. uiStrings.MULTIPLAYER_SLOT_8_ASSIGNED_TO") == "NOPORTLSA has assigned Slot 8 to B");
  CHECK(mp::LobbyLayout(out, &why) == out && !why.empty());  // never twice
  CHECK(mp::LobbyLayout("x", &why) == "x" && why == "no MP_LOBBY menu");
}

TEST_CASE("big layout: nine faces fit in a save row") {
  // the screenshot ends at x 340 and the row's round buttons start at 826 (UI.MENU 'LOAD')
  for (int k = 1; k < 9; ++k) CHECK(party::SaveFaceX(k) >= party::SaveFaceX(k - 1) + 27 + 1);
  CHECK(party::SaveFaceX(0) >= 340 && party::SaveFaceX(8) == 569 && party::SaveFaceX(8) + 27 <= 826);
}

TEST_CASE("big layout: the hotbar's keys and the time on the mode plaque") {
  State s;
  s.Do(R"LUA(
function pstfTx(k, a) return k == 'key.ctrl' and 'Ctrl+' .. a or k == 'key.ctrl_short' and 'C-' .. a or k end
BOUND, MODS, NOTE = {}, {0, 0, 0}, ''
function PSTF_BarKeyFree(f, c) return BOUND[(c == 1 and 'C' or '') .. f] and 0 or 1 end
function PSTF_KeyMods() return MODS[1], MODS[2], MODS[3] end
function PSTF_Note(t) NOTE = t end
function Infinity_GetClockTicks() return 0 end
function e:GetEngineWorld() return worldScreen end
game = {GetState = function() return 0 end}
timer = {GetCurrentClockTime = function() return '4:51 PM' end}
)LUA");
  s.Do(Chunks(tbc::BuildHudMenu(true, 6, "Home")));
  s.Do(R"LUA(
pstfBg3, pstfBarOpen = true, true
pstfTbc = {on = false}
pstfBar = {{row = 0, move = true, id = 'run', on = true, tip = 'Run'}}
for i = 1, 4 do pstfBar[#pstfBar + 1] = {row = 1, on = true, slot = i - 1, tip = 'F' .. i .. ' : Weapon ' .. i} end
for i = 1, 9 do pstfBar[#pstfBar + 1] = {row = 3, on = true, slot = i - 1, tip = 'F' .. i .. ' : Item ' .. i} end
function pstfBarClick(k) CLICK = 'L' .. k end
function pstfBarRClick(k) CLICK = 'R' .. k end
)LUA");
  // each button names its own key, once
  CHECK(s.Do("return pstfBarTip(1)") == "F1 : Run");
  CHECK(s.Do("return pstfBarTip(2)") == "F2 : Weapon 1");
  CHECK(s.Do("return pstfBarTip(6)") == "F6 : Item 1");
  CHECK(s.Do("return pstfBarTip(13)") == "Ctrl+F1 : Item 8");
  // a key bound in the keymap is not ours: no name, no press; the engine's own name for a bound key stays
  s.Do("BOUND['6'] = true");
  CHECK(s.Do("return pstfBarTip(6)") == "Item 1");
  CHECK(s.Do("return tostring(pstfBarKeyOn(6))") == "false");
  CHECK(s.Do("pstfBar[7].tip = 'Q : Item 2' return pstfBarTip(7)") == "F7 : Q : Item 2");
  // [tbc] bar_keys: the same key in the button's corner; none for a bound key, an empty place, or while the engine's popup has the keys
  CHECK(s.Do("return pstfBarKeyTag(1) .. ' ' .. pstfBarKeyTag(12) .. ' ' .. pstfBarKeyTag(13)") == "F1 F12 C-F1");
  CHECK(s.Do("return tostring(pstfBarKeyTagOn(5)) .. tostring(pstfBarKeyTagOn(6)) .. tostring(pstfBarKeyTagOn(13)) .. tostring(pstfBarKeyTagOn(15))") ==
        "truefalsetruefalse");
  CHECK(s.Do("OPEN = {WORLD_CONTEXT_BAR = true} local r = tostring(pstfBarKeyTagOn(5)) OPEN = {} return r") == "false");
  CHECK(s.Do("pstfBarKeyTags = false local r = tostring(pstfBarKeyTagOn(5)) pstfBarKeyTags = true return r") == "false");
  CHECK(tbc::BuildHudMenu(true, 6, "Home", false).find("pstfBarKeyTags = false") != std::string::npos);
  // Hotkeys On Tooltips off: names only
  CHECK(s.Do("pstfBarHot = false local t = pstfBarTip(2) pstfBarHot = true return t") == "Weapon 1");
  // presses: plain, Ctrl = the 13th on, Shift = the description, Alt (Alt+F4) never
  CHECK(s.Do("pstfBarKey(3) return CLICK") == "L3");
  CHECK(s.Do("MODS = {0, 1, 0} pstfBarKey(2) return CLICK .. tostring(pstfBarKeyOn(2)) .. tostring(pstfBarKeyOn(3))") == "L14truefalse");
  CHECK(s.Do("MODS = {0, 0, 1} pstfBarKey(3) return CLICK") == "R3");
  CHECK(s.Do("MODS = {1, 0, 0} return tostring(pstfBarKeyOn(4))") == "false");
  // the engine's popup and formations bar take the keys themselves
  for (const char* menu : {"WORLD_CONTEXT_BAR", "WORLD_FORMATION"})
    CHECK(s.Do(std::string("MODS = {0, 0, 0} OPEN = {") + menu + " = true} local r = tostring(pstfBarKeyOn(4)) OPEN = {} return r .. tostring(pstfBarKeyOn(4))") ==
          "falsetrue");
  // the mouse on the gear: the plaque that covers the engine's clock says the time (BG3 layout only)
  CHECK(s.Do("pstfTurnBased = true return pstfModeText()") == "tbc.mode_turn");
  CHECK(s.Do("forceClockTooltip = true return pstfModeText()") == "4:51 PM");
  CHECK(s.Do("pstfBg3 = false return pstfModeText()") == "tbc.mode_turn");
}
