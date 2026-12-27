// SPDX-License-Identifier: GPL-2.0-or-later
// The options tool's ini document: schema from the shipped ini, merge, Baldur.lua lines.
#include <fstream>
#include <sstream>

#include "core/ini_doc.h"
#include "mini_test.h"

using namespace pstf;

namespace {
const char* kTmpl =
    "\xEF\xBB\xBF; header\n"
    "\n"
    "[Voice]\n"
    "; Play examine lines.\n"
    "examine=1\n"
    "[tbc]\n"
    "; Radii in engine units:\n"
    "; start and join.\n"
    "start_radius=450\n"
    "join_radius=650 ; inline\n"
    "end_turn_key=0x23\n"
    "[lighting]\n"
    "; Debug view.\n"
    "debug=0\n"
    "[dev]\n"
    "; Lua file.\n"
    "autorun=\n";
}  // namespace

TEST_CASE("ini doc: keys in order, help from the comment above or the section's last, kinds") {
  auto e = ParseIniEntries(kTmpl);
  CHECK(e.size() == 6);
  CHECK(e[0].Id() == "voice.examine" && e[0].value == "1" && e[0].help == "Play examine lines.");
  CHECK(e[0].kind == IniKind::Bool);
  CHECK(e[1].help == "Radii in engine units: start and join." && e[1].kind == IniKind::Int);
  CHECK(e[2].value == "650" && e[2].help == e[1].help);  // inherits; inline comment cut
  CHECK(e[3].kind == IniKind::Int);                      // 0x23
  CHECK(e[4].Id() == "lighting.debug" && e[4].kind == IniKind::Int);  // 0 but not a switch
  CHECK(e[5].kind == IniKind::Text && e[5].value.empty());
}

TEST_CASE("ini doc: value checks per kind") {
  CHECK(IniValueValid(IniKind::Bool, "0") && IniValueValid(IniKind::Bool, "1"));
  CHECK(!IniValueValid(IniKind::Bool, "2"));
  CHECK(IniValueValid(IniKind::Int, "0x23") && IniValueValid(IniKind::Int, "-5"));
  CHECK(!IniValueValid(IniKind::Int, "12a") && !IniValueValid(IniKind::Int, ""));
  CHECK(IniValueValid(IniKind::Text, "a.lua") && !IniValueValid(IniKind::Text, "a;b"));
}

TEST_CASE("ini doc: merge keeps the template layout, takes values, keeps unknown keys") {
  IniMap user = {{"voice.examine", "0"}, {"tbc.join_radius", "700"}, {"old.thing", "5"}};
  std::string m = MergeIni(kTmpl, user);
  CHECK(m.rfind("\xEF\xBB\xBF; header\n", 0) == 0);
  CHECK(m.find("examine=0\n") != std::string::npos);
  CHECK(m.find("join_radius=700 ; inline\n") != std::string::npos);
  CHECK(m.find("start_radius=450\n") != std::string::npos);  // not in the user's ini: default
  CHECK(m.find("[old]\n; kept from the previous pst_forever.ini (not in this build)\nthing=5\n") !=
        std::string::npos);
  auto back = ParseIni(m);
  CHECK(back["voice.examine"] == "0" && back["tbc.end_turn_key"] == "0x23" && back["old.thing"] == "5");
  // Merging the template with its own values changes nothing.
  CHECK(MergeIni(kTmpl, ParseIni(kTmpl)) == kTmpl);
}

TEST_CASE("ini doc: the ini on disk for this build (no file = defaults, old file = values kept)") {
  CHECK(IniForBuild(kTmpl, "") == kTmpl);
  CHECK(IniForBuild(kTmpl, kTmpl) == kTmpl);  // up to date: nothing to write
  // An older ini: no [dev] section, a changed value, a key this build dropped.
  const std::string old = "[voice]\nexamine=0\n[tbc]\nstart_radius=300\n[gone]\nx=1\n";
  const std::string up = IniForBuild(kTmpl, old);
  auto v = ParseIni(up);
  CHECK(v["voice.examine"] == "0" && v["tbc.start_radius"] == "300");  // kept
  CHECK(v["tbc.join_radius"] == "650" && v.count("dev.autorun") == 1);  // new keys, defaults
  CHECK(v["gone.x"] == "1");
  CHECK(IniForBuild(kTmpl, up) == up);  // stable: written once
}

TEST_CASE("ini doc: the start choice is asked on a fresh install only (an older ini comes in answered)") {
  const std::string tmpl = "[menu]\n; help\ntitle=1\n; help\nstart_choice=1\n";
  CHECK(ParseIni(IniForBuild(tmpl, ""))["menu.start_choice"] == "1");               // no ini: a new player, asked
  CHECK(ParseIni(IniForBuild(tmpl, "[menu]\ntitle=0\n"))["menu.start_choice"] == "0");  // an ini from before: answered
  CHECK(ParseIni(IniForBuild(tmpl, "[menu]\nstart_choice=1\n"))["menu.start_choice"] == "1");  // asked again by hand: stays
  const std::string up = IniForBuild(tmpl, "[menu]\ntitle=0\n");
  CHECK(IniForBuild(tmpl, up) == up);  // written once
  // A template without the key adds nothing to an older file (an older build, the unit templates).
  CHECK(ParseIni(IniForBuild("[menu]\n; help\ntitle=1\n", "[menu]\ntitle=0\n")).count("menu.start_choice") == 0);
  CHECK(UpgradeValues(ParseIni("[menu]\ntitle=0\n"), tmpl).at("menu.start_choice") == "0");
  CHECK(UpgradeValues(ParseIni(""), tmpl).count("menu.start_choice") == 0);  // empty: the template's default
}

TEST_CASE("ini doc: an upgrade drops retired keys and moves values still at an old default") {
  const std::string tmpl = "[cinematic]\n; help\nflash_strength=40\n[dialogue]\n; help\nrolls=1\n";
  auto v = ParseIni(IniForBuild(tmpl, "[cinematic]\nflash_strength=70\n[dialogue]\nrolls=1\nroll_sounds=0\n"));
  CHECK(v["cinematic.flash_strength"] == "40");  // 70 was the old default
  CHECK(v.count("dialogue.roll_sounds") == 0);   // retired, not kept at the end
  for (const char* pick : {"0", "1"})  // a switch stays where the player put it, whatever an older build shipped
    CHECK(ParseIni(IniForBuild("[tbc]\n; help\nswarm=1\n", std::string("[tbc]\nswarm=") + pick + "\n"))["tbc.swarm"] == pick);
  v = ParseIni(IniForBuild(tmpl, "[cinematic]\nflash_strength=55\n"));
  CHECK(v["cinematic.flash_strength"] == "55");  // the player's own pick stays
  // 0.2.7: the HD cache's old 6144 default becomes 0 (auto); a number the player typed stays; 0 is a number, not a switch.
  const std::string hd = "[hires]\n; help\ncache_mb=0\n";
  CHECK(ParseIni(IniForBuild(hd, "[hires]\ncache_mb=6144\n"))["hires.cache_mb"] == "0");
  CHECK(ParseIni(IniForBuild(hd, "[hires]\ncache_mb=2048\n"))["hires.cache_mb"] == "2048");
  CHECK(ClassifyEntry("hires.cache_mb", "0") == IniKind::Int);
  // Keep highlights went from 60 to 0: an old value stays (rec_changes.h offers the new one), and it stays a number.
  const std::string hl = "[lighting]\n; help\nhighlight_keep=0\n";
  CHECK(ParseIni(IniForBuild(hl, "[lighting]\nhighlight_keep=60\n"))["lighting.highlight_keep"] == "60");
  CHECK(ClassifyEntry("lighting.highlight_keep", "0") == IniKind::Int);
}

TEST_CASE("ini doc: the shipped ini is a valid schema (every default valid, every key has help)") {
  std::ifstream f(PSTF_SOURCE_DIR "/data/pst_forever.ini", std::ios::binary);
  CHECK(static_cast<bool>(f));
  std::stringstream ss;
  ss << f.rdbuf();
  const std::string text = ss.str();
  auto entries = ParseIniEntries(text);
  CHECK(entries.size() > 100);
  for (const auto& e : entries) {
    if (e.help.empty() || !IniValueValid(e.kind, e.value)) std::printf("  bad entry %s\n", e.Id().c_str());
    CHECK(!e.help.empty());
    CHECK(IniValueValid(e.kind, e.value));
  }
  CHECK(MergeIni(text, ParseIni(text)) == text);
  CHECK(SectionTitle("tbc") == "Turn-based combat" && SectionTitle("newmod") == "Newmod");
}

TEST_CASE("baldur.lua: get the last line's value, set replaces or appends") {
  const std::string lua =
      "SetPrivateProfileString('Window','Maximized','0')\r\n"
      "SetPrivateProfileString('Program Options','Disable Cosmetic Attacks','0')\r\n";
  CHECK(LuaProfileGet(lua, "Program Options", "Disable Cosmetic Attacks", "x") == "0");
  CHECK(LuaProfileGet(lua, "program options", "disable cosmetic attacks", "x") == "0");
  CHECK(LuaProfileGet(lua, "Program Options", "Missing", "x") == "x");
  std::string s = LuaProfileSet(lua, "Program Options", "Disable Cosmetic Attacks", "1");
  CHECK(s ==
        "SetPrivateProfileString('Window','Maximized','0')\r\n"
        "SetPrivateProfileString('Program Options','Disable Cosmetic Attacks','1')\r\n");
  std::string a = LuaProfileSet("SetPrivateProfileString('Window','Maximized','0')", "Program Options",
                                "Disable Cosmetic Attacks", "1");
  CHECK(a ==
        "SetPrivateProfileString('Window','Maximized','0')\n"
        "SetPrivateProfileString('Program Options','Disable Cosmetic Attacks','1')\n");
  CHECK(LuaProfileGet(a, "Program Options", "Disable Cosmetic Attacks", "0") == "1");
}

TEST_CASE("keymap: WASD camera, displaced defaults move, other users of the letters unbound") {
  const auto& keys = RecommendedKeymap();
  // Every letter the PST:EE 3.2.2 defaults use (BGEE.LUA keybindings, column 7): ours may only take
  // one whose default owner we move too, else two actions would share it.
  const struct { const char* section; const char* key; int code; } kDefaults[] = {
      {"Keymap Page", "Inventory", 'i'}, {"Keymap Page", "Journal", 'j'}, {"Keymap Page", "Map", 'm'},
      {"Keymap Page", "Mage Spells", 'w'}, {"Keymap Page", "Priest Spells", 'p'},
      {"Keymap Page", "Options", 'o'}, {"Keymap Page", "Character Stats", 's'},
      {"Keymap Page", "Return To Game", 'g'}, {"Keymap Action", "Attack", 'a'},
      {"Keymap Action", "Equipment", 'e'}, {"Keymap Action", "Toggle Quick Loot", 't'},
      {"Keymap Action", "Toggle Combat Log", 'h'}, {"Keymap Miscellaneous", "Quick Load", 'l'},
      {"Keymap Miscellaneous", "Location", 'x'}, {"Keymap Miscellaneous", "Quick Save", 'q'},
      {"Keymap Miscellaneous", "Center Character", 'c'}, {"Keymap Miscellaneous", "Toggle Always Run", 'r'},
  };
  for (const auto& b : keys)
    for (const auto& d : kDefaults)
      if (d.code == b.code) {
        bool moved = false;
        for (const auto& o : keys) moved |= std::string(o.section) == d.section && std::string(o.key) == d.key;
        CHECK(moved);
      }
  CHECK(keys[0].code == 'w' && keys[1].code == 'a' && keys[2].code == 's' && keys[3].code == 'd');

  const std::string lua =
      "SetPrivateProfileString('Window','Maximized','0')\r\n"
      "SetPrivateProfileString('Keymap Action','Dialog','100')\r\n"        // user put Dialog on D
      "SetPrivateProfileString('Keymap Mage Spells','Blur','119')\r\n"     // and Blur on W
      "SetPrivateProfileString('Keymap Action','Stealth','107')\r\n";      // K: not ours, kept
  CHECK(!KeymapApplied(lua, keys));
  std::vector<std::string> cleared;
  const std::string out = ApplyKeymap(lua, keys, &cleared);
  CHECK(cleared.size() == 2 && cleared[0] == "Keymap Action/Dialog" && cleared[1] == "Keymap Mage Spells/Blur");
  CHECK(LuaProfileGet(out, "Keymap Action", "Dialog", "x") == "0");
  CHECK(LuaProfileGet(out, "Keymap Mage Spells", "Blur", "x") == "0");
  CHECK(LuaProfileGet(out, "Keymap Action", "Stealth", "x") == "107");
  CHECK(LuaProfileGet(out, "Keymap Miscellaneous", "Scroll Up", "x") == "119");
  CHECK(LuaProfileGet(out, "Keymap Miscellaneous", "Scroll Right", "x") == "100");
  CHECK(LuaProfileGet(out, "Keymap Page", "Mage Spells", "x") == "98");
  CHECK(LuaProfileGet(out, "Keymap Page", "Character Stats", "x") == "114");
  CHECK(LuaProfileGet(out, "Keymap Action", "Attack", "x") == "102");
  CHECK(LuaProfileGet(out, "Keymap Miscellaneous", "Toggle Always Run", "x") == "122");
  CHECK(out.find("\r\nSetPrivateProfileString('Keymap Miscellaneous','Scroll Up','119')\r\n") != std::string::npos);
  CHECK(KeymapApplied(out, keys));
  CHECK(ApplyKeymap(out, keys) == out);  // twice = once
}
