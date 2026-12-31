// SPDX-License-Identifier: GPL-2.0-or-later
// The in-game options panel: its rows come from the options window's catalog and the shipped ini, numbers step
// on their grid, and the two UI.MENU edits land inside the right blocks.
#include <algorithm>
#include <cmath>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

#include "mini_test.h"
#include "modules/options/options_logic.h"

using namespace pstf;
using namespace pstf::options;

namespace {
std::vector<IniEntry> Shipped() {
  std::ifstream f(PSTF_SOURCE_DIR "/data/pst_forever.ini", std::ios::binary);
  std::stringstream ss;
  ss << f.rdbuf();
  return ParseIniEntries(ss.str());
}
}  // namespace

TEST_CASE("options panel: rows are ini keys of the right kind, each once") {
  const auto entries = Shipped();
  std::map<std::string, IniKind> kind;
  for (const auto& e : entries) kind[e.Id()] = e.kind;
  for (const std::string& id : PanelLuaKeys()) kind[id] = IniKind::Bool;  // Baldur.lua switches the panel shows
  const auto pages = OptionPages(entries);
  CHECK(!pages.empty());
  std::set<std::string> seen;
  for (const OptPage& p : pages) {
    CHECK_MSG(!p.rows.empty(), p.id);
    for (const OptRow& r : p.rows) {
      CHECK_MSG(kind.count(r.id) == 1, r.id);
      CHECK_MSG(seen.insert(r.id).second, r.id);
      CHECK_MSG(r.num ? kind[r.id] == IniKind::Int : kind[r.id] == IniKind::Bool, r.id);
      CHECK_MSG(!r.label.empty() && !r.help.empty(), r.id);
      if (r.num) CHECK_MSG(r.lo < r.hi && r.step > 0, r.id);
    }
  }
  CHECK(seen.count("tbc.enabled") == 1);
  CHECK(seen.count("statusfx.fear") == 1);
  CHECK(seen.count("menu.ingame_options") == 1);
  CHECK(seen.count("tbc.end_turn_key") == 0);  // Advanced rows stay in the options window
  CHECK(seen.count("lua:Game Options/Allow Spacebar In Dialog") == 1);
  CHECK(seen.count("lua:Game Options/Disable Foot Steps During Combat") == 1);
  CHECK(seen.count("lua:Game Options/Always Run") == 0);  // on the game's own options screen
  CHECK(seen.count("locks.container_colors") == 1);
  CHECK(seen.count("menu.reveal_button") == 1);
  const OptRow* gain = FindRow(pages, "lighting.light_gain");
  CHECK(gain && gain->num && gain->lo == 0 && gain->hi == 300 && gain->step == 5 && gain->unit == "%" && gain->indent == 1);
  const OptRow* voices = FindRow(pages, "sound.max_voices");  // a number that is the feature itself
  CHECK(voices && voices->num && voices->label == "Sounds at once");
  const OptRow* fear = FindRow(pages, "statusfx.fear");
  CHECK(fear && !fear->num && fear->indent == 1);
}

TEST_CASE("options panel: numbers step on their grid and stay in range") {
  CHECK(StepValue(40, 0, 100, 5, 1) == 45);
  CHECK(StepValue(40, 0, 100, 5, -1) == 35);
  CHECK(StepValue(42, 0, 100, 5, 1) == 45);
  CHECK(StepValue(42, 0, 100, 5, -1) == 40);
  CHECK(StepValue(100, 0, 100, 5, 1) == 100);
  CHECK(StepValue(0, 0, 100, 5, -1) == 0);
  CHECK(StepValue(-7, 0, 100, 5, 1) == 0);
  CHECK(StepValue(450, 100, 2000, 25, 1) == 475);
  CHECK(StepValue(31, 5, 120, 1, -1) == 30);
  CHECK(StepValue(3000, 5, 300, 5, -1) == 300);
}

TEST_CASE("options panel: values read the way the options window shows them") {
  CHECK(FormatValue(40, "%") == "40%");
  CHECK(FormatValue(450, "px") == "450 px");
  CHECK(FormatValue(0, "fps") == "your display");
  CHECK(FormatValue(144, "fps") == "144 fps");
  CHECK(FormatValue(64, "") == "64");
}

TEST_CASE("options panel: the Lua table escapes text") {
  OptPage p{"x", "A \"quoted\" title", "line\nnext", {{"a.b", "Back\\slash", "help", "%", true, 1, 0, 10, 1}}};
  const std::string lua = PagesLua({p});
  CHECK(lua.find("pstfOptPages = {") == 0);
  CHECK(lua.find("\"A \\\"quoted\\\" title\"") != std::string::npos);
  CHECK(lua.find("\"line\\nnext\"") != std::string::npos);
  CHECK(lua.find("\"Back\\\\slash\"") != std::string::npos);
  CHECK(lua.find("num = true, indent = 1, unit = \"%\"") != std::string::npos);
}

TEST_CASE("options panel: the button goes inside ESC_MENU, the row inside OptionsButtons") {
  const std::string ui =
      "menu\n{\n\tname \"ESC_MENU\"\n\tbutton\n\t{\n\t\tname \"BACK_BUTTON\"\n\t}\n}\n"
      "`\nOptionsButtons = \n{\n\t{text = \"CREDITS_BUTTON\", menu = \"CREDITS\", sequence = 0}, \n}\n`\n"
      "menu\n{\n\tname 'START_OPTIONS'\n\tlist\n\t{\n\t\tarea 120 250 246 320\n\t}\n\tbutton\n\t{\n\t\tarea 120 570 230 "
      "44\n\t}\n}\n";
  const std::string out = AddStartRow(AddEscButton(ui));
  const size_t esc = out.find("name \"ESC_MENU\"");
  const size_t ours = out.find("PSTF_OPTIONS_BUTTON");
  const size_t esc_end = out.find("\n}\n", esc);
  CHECK(ours > esc && ours < esc_end);
  CHECK(out.find("action \"Infinity_PushMenu('PSTF_OPTIONS')\"") < esc_end);
  CHECK(out.find("sound \"\"", ours) < esc_end);  // one click: the window's own, as it opens
  const size_t table = out.find("OptionsButtons =");
  const size_t row = out.find("menu = \"PSTF_OPTIONS\"");
  CHECK(row > table && row < out.find("\n}\n", table));
  CHECK(out.find("{text = \"CREDITS_BUTTON\"") < row);
  // seven rows fit: the list is 322 px high and Back starts below it
  CHECK(out.find("area 120 248 246 322") != std::string::npos && out.find("area 120 250 246 320") == std::string::npos);
  CHECK(out.find("area 120 574 230 44") != std::string::npos);
  // seven rows fit: the list is 322 px high and Back starts below it
  CHECK(out.find("area 120 248 246 322") != std::string::npos && out.find("area 120 250 246 320") == std::string::npos);
  CHECK(out.find("area 120 574 230 44") != std::string::npos);
  // nothing to edit: the text comes back as it was
  CHECK(AddEscButton("menu { name 'OTHER' }") == "menu { name 'OTHER' }");
  CHECK(AddStartRow("no table here") == "no table here");
}

// ---- the window (options_view.h) ----
#include <windows.h>

#include "core/foe_items.h"
#include "core/media_reader.h"
#include "modules/options/options_view.h"
#include "modules/options/ui_atlas.h"

namespace {
struct Fake {
  std::map<std::string, int> val;
  Values Make() {
    Values v;
    v.get = [this](const std::string& id) { return val.count(id) ? val[id] : 0; };
    v.live = [](const std::string& id) { return id != "tbc.enabled"; };
    v.pending = [](const std::string&) { return false; };
    v.need_met = [](Need) { return true; };
    v.def = [](const std::string&) { return 1; };
    return v;
  }
};
Input At(float sw, float sh, float mx, float my, bool held, double ms = 1000) {
  Input in;
  in.sw = sw, in.sh = sh, in.mx = mx, in.my = my, in.held = held, in.ms = ms, in.media_ready = true;
  return in;
}
Frame Click(View& v, Fake& fk, const std::string& id, float sw = 1366, float sh = 768, double ms = 1000) {
  const Rect r = v.HitRect(id);
  const float x = r.x + r.w / 2, y = r.y + r.h / 2;
  v.Build(At(sw, sh, x, y, true, ms), fk.Make());
  return v.Build(At(sw, sh, x, y, false, ms), fk.Make());
}
}  // namespace

TEST_CASE("options window: pages are catalog features with their parts") {
  const auto pages = BuildPages(Shipped());
  CHECK(pages.size() >= 8);
  bool tbc = false, voices = false;
  for (const PageView& p : pages)
    for (const FeatureView& f : p.features) {
      CHECK_MSG(!f.title.empty() && !f.blurb.empty(), f.id);
      for (const OptRow& r : f.rows) CHECK_MSG(r.indent == 1, r.id);
      if (f.id == "tbc.enabled")  // the combat mode switch first, then the sliders
        tbc = f.has_switch && f.rows.size() >= 2 && f.rows[0].id == "tbc.turn_based" && f.rows[1].id == "tbc.start_radius";
      if (f.id == "sound.max_voices") voices = !f.has_switch && f.rows.size() == 1;
    }
  CHECK(tbc);
  CHECK(voices);
}

TEST_CASE("options window: every piece of art it names is in the atlas") {
  for (const char* n : {"stone", "plaque", "bezel", "appicon", "button0", "button1", "button2", "gem0", "gem1", "gem2", "gem3",
                        "knob0", "knob1", "track", "scroll_bar", "scroll_thumb", "scroll_up0", "scroll_up1",
                        "scroll_down0", "scroll_down1"})
    CHECK_MSG(SpriteIndex(n) >= 0, n);
  for (const AtlasSprite& s : kAtlas) {
    CHECK_MSG(s.x >= 0 && s.y >= 0 && s.x + s.w <= kAtlasW && s.y + s.h <= kAtlasH, s.name);
    CHECK_MSG(s.l + s.r < s.w && s.t + s.b < s.h, s.name);
  }
  View v(BuildPages(Shipped()));
  Fake fk;
  for (int p = 0; p < int(v.Pages().size()); ++p) {
    v.Open(p);
    for (const Shape& s : v.Build(At(1366, 768, -1, -1, false), fk.Make()).shapes)
      CHECK_MSG(s.sprite >= -1 && s.sprite < int(sizeof kAtlas / sizeof kAtlas[0]), v.Pages()[p].id);
  }
}

TEST_CASE("options window: every page and card fits the screen, small and large") {
  View v(BuildPages(Shipped()));
  Fake fk;
  struct Size { float w, h; };
  for (Size z : {Size{1024, 768}, Size{1365, 768}, Size{1820, 768}, Size{1920, 1080}, Size{2560, 1440}}) {
    for (int p = 0; p < int(v.Pages().size()); ++p) {
      v.Open(p);
      for (int c = 0; c < int(v.Pages()[p].features.size()); ++c) {
        Frame f = v.Build(At(z.w, z.h, -1, -1, false), fk.Make());
        for (int k = 0; c > 0 && v.HitRect("card:" + std::to_string(c)).w <= 0 && k < 30; ++k)
          f = Click(v, fk, "down", z.w, z.h);  // the scroll arrow brings it into view
        if (c > 0) f = Click(v, fk, "card:" + std::to_string(c), z.w, z.h);
        CHECK_MSG(f.dropped == 0, v.Pages()[p].id);
        CHECK_MSG(v.Selected() == c, v.Pages()[p].id);
        for (const Text& t : f.texts) {
          CHECK_MSG(t.r.x >= 0 && t.r.y >= 0 && t.r.x + t.r.w <= z.w && t.r.y + t.r.h <= z.h, t.text);
          CHECK_MSG(t.r.w > 0 && t.r.h > 0, t.text);
        }
        for (const Shape& s : f.shapes)
          if (s.sprite >= 0) CHECK_MSG(s.r.x >= 0 && s.r.y >= 0 && s.r.Right() <= z.w && s.r.Bottom() <= z.h, v.Pages()[p].id);
      }
    }
  }
}

TEST_CASE("options window: a gem click saves the switch, a slider drag the number, reset asks twice") {
  View v(BuildPages(Shipped()));
  Fake fk;
  v.Open(v.PageOf("combat"));
  v.Build(At(1366, 768, -1, -1, false), fk.Make());
  v.Build(At(1366, 768, -1, -1, false), fk.Make());
  Frame f = Click(v, fk, "tog:0");
  bool set = false;
  for (const Action& a : f.actions) set |= a.kind == Action::Set && a.id == "tbc.enabled" && a.value == 1;
  CHECK(set);
  int clicks = 0;  // the gem going on: the engine's "on" sound, one that Torment ships
  for (const Action& a : f.actions) clicks += a.kind == Action::Sound && a.id == "int_01";
  CHECK(clicks == 1);
  fk.val["tbc.enabled"] = 1;  // saved: the card's parts come alive
  v.Build(At(1366, 768, -1, -1, false), fk.Make());
  CHECK(v.HitRect("sub:0").w > 0);  // tbc.turn_based
  const Rect s = v.HitRect("sld:1");
  CHECK(s.w > 0);
  v.Build(At(1366, 768, s.x + s.w / 2, s.y + s.h / 2, true), fk.Make());
  v.Build(At(1366, 768, s.x - 50, s.y + s.h / 2, true), fk.Make());
  f = v.Build(At(1366, 768, s.x - 50, s.y + s.h / 2, false), fk.Make());
  set = false;
  for (const Action& a : f.actions) set |= a.kind == Action::Set && a.id == "tbc.start_radius" && a.value == 100;
  CHECK(set);
  f = Click(v, fk, "nav:" + std::to_string(v.PageOf("light")));
  CHECK(v.Page() == v.PageOf("light"));
  clicks = 0;
  for (const Action& a : f.actions) clicks += a.kind == Action::Sound && a.id == "int_10";
  CHECK(clicks == 1);
  CHECK(f.preview.still == "lighting_before.jpg" && f.preview.after == "lighting_after.jpg");
  f = Click(v, fk, "reset", 1366, 768, 2000);
  int sets = 0;
  for (const Action& a : f.actions) sets += a.kind == Action::Set;
  CHECK(sets == 0);
  f = Click(v, fk, "reset", 1366, 768, 3000);
  for (const Action& a : f.actions) sets += a.kind == Action::Set;
  CHECK(sets > 0);
  f = Click(v, fk, "done");
  bool closed = false;
  for (const Action& a : f.actions) closed |= a.kind == Action::Close;
  CHECK(closed);
}

TEST_CASE("options window: every page has a row in the list, inside the panel, on a low screen with the strip too") {
  const auto pages = BuildPages(Shipped());
  CHECK(static_cast<int>(pages.size()) <= SlotCount('N'));
  View v(pages);
  CHECK(v.PageOf("gameplay") == v.PageOf("combat") + 1);
  Fake fk;
  Values val = fk.Make();
  val.offers = {{"lighting.highlight_keep", "Keep highlights", "0", "New recommended setting", "Why", "lighting.highlight_keep=0"}};
  v.Build(At(1024, 768, -1, -1, false), val);
  v.Build(At(1024, 768, -1, -1, false), val);
  const float foot = v.HitRect("done").y;
  float below = 0;
  for (size_t i = 0; i < pages.size(); ++i) {
    const Rect r = v.HitRect("nav:" + std::to_string(i));
    CHECK_MSG(r.h >= 24 && r.y >= below && r.Bottom() <= foot, pages[i].id);
    below = r.Bottom();
  }
}

TEST_CASE("options window: the enemy items card on the Gameplay page draws its table inside the panel, above the details, and it follows the slider") {
  const auto pages = BuildPages(Shipped());
  const std::vector<std::pair<float, float>> sizes = {{1366.0f, 768.0f}, {1024.0f, 768.0f}, {1920.0f, 1080.0f}};
  for (const auto& size : sizes) {
    const float w = size.first, h = size.second;
    View v(pages);
    v.Open(v.PageOf("gameplay"));
    const auto& cards = pages[v.PageOf("gameplay")].features;
    int card = -1;
    for (int c = 0; c < int(cards.size()); ++c)
      if (cards[c].id == pstf::foe::kKeyOn) card = c;
    CHECK(card > 0);
    Fake fk;
    v.Build(At(w, h, -1, -1, false), fk.Make());
    v.Build(At(w, h, -1, -1, false), fk.Make());
    Click(v, fk, "card:" + std::to_string(card), w, h);
    CHECK(v.Selected() == card);
    Values val = fk.Make();
    const auto get = val.get;
    int chance = 100;
    val.get = [&](const std::string& id) { return id == pstf::foe::kKeyChance ? chance : get(id); };
    auto cells = [&](Frame* out) {
      v.Build(At(w, h, -1, -1, false), val);
      *out = v.Build(At(w, h, -1, -1, false), val);
      std::vector<std::string> t;
      for (const Text& x : out->texts)
        if (x.group == 'M' && (x.text == "-" || (x.text.size() > 1 && x.text.back() == '%'))) t.push_back(x.text);
      return t;
    };
    Frame f;
    const std::vector<std::string> full = cells(&f);
    CHECK(f.dropped == 0);
    CHECK(full.size() == size_t(pstf::foe::kItemCount * pstf::foe::kBands));
    CHECK(!full.empty() && full[0] == "10%");  // Bandages, the first row
    CHECK(std::find(full.begin(), full.end(), "25%") != full.end());  // the Heart Charm
    const Text* details = nullptr;
    for (const Text& x : f.texts)
      if (x.group == 'B') details = &x;
    CHECK(details != nullptr);
    if (!details) continue;
    CHECK(details->r.h >= 60);
    for (const Text& x : f.texts)
      if (x.group == 'M' && x.text.back() == '%') CHECK(x.r.Bottom() <= details->r.y && x.r.Right() <= details->r.Right() + 16);
    chance = 200;
    const std::vector<std::string> more = cells(&f);
    CHECK(!more.empty() && more[0] == "20%");  // Bandages at 200 %
    CHECK(std::find(more.begin(), more.end(), "50%") != more.end());  // the Heart Charm
  }
}

TEST_CASE("options window: a changed recommendation has its strip, both buttons answer it, and it fits") {
  View v(BuildPages(Shipped()));
  Fake fk;
  auto build = [&](float w, float h, float mx, float my, bool held, bool offer) {
    Values val = fk.Make();
    if (offer)
      val.offers = {{"lighting.highlight_keep", "Keep highlights", "0", "New recommended setting", "Why", "lighting.highlight_keep=0"}};
    return v.Build(At(w, h, mx, my, held), val);
  };
  for (float w : {1024.0f, 1366.0f, 2560.0f}) {
    build(w, 768, -1, -1, false, false);
    build(w, 768, -1, -1, false, false);
    CHECK(v.HitRect("rec_use").w == 0);
    const float card = v.HitRect("card:0").y;
    const Frame f = build(w, 768, -1, -1, false, true);
    CHECK(f.dropped == 0 && v.HitRect("card:0").y >= v.HitRect("rec_use").Bottom() && v.HitRect("card:0").y > card);
    for (const Text& t : f.texts) CHECK_MSG(t.r.Right() <= w && t.r.Bottom() <= 768, t.text);
    for (const char* id : {"rec_use", "rec_keep"}) {
      const Rect r = v.HitRect(id);
      build(w, 768, r.x + 5, r.y + 5, true, true);
      bool got = false;
      for (const Action& a : build(w, 768, r.x + 5, r.y + 5, false, true).actions)
        got |= a.kind == (std::string(id) == "rec_use" ? Action::UseRec : Action::KeepRec) && a.id == "lighting.highlight_keep";
      CHECK_MSG(got, id);
    }
  }
}

TEST_CASE("options: a switch that needs another one says which, and takes no clicks") {
  const std::vector<IniEntry> ini = Shipped();
  std::set<std::string> ids;
  for (const IniEntry& e : ini) ids.insert(e.Id());
  for (const std::string& id : PanelLuaKeys()) ids.insert(id);
  for (const Dependency& d : Dependencies()) {  // no stale or mistyped key
    CHECK_MSG(ids.count(d.id), d.id);
    for (const char* p : d.any) CHECK_MSG(ids.count(p), p);
  }
  std::map<std::string, int> val;
  auto get = [&](const std::string& k) { return val.count(k) ? val[k] : 1; };
  val["party.size"] = 8;
  CHECK(BlockedBy("lighting.shadow_fall", get).id.empty());
  val["lighting.enabled"] = 0;  // the top one is named, not the parent in between
  CHECK(BlockedBy("lighting.shadow_fall", get).text == "Requires Dynamic lighting");
  val["lighting.enabled"] = 1, val["dialogue.rolls"] = 0;
  CHECK(BlockedBy("rolls.die_3d", get).id.empty());  // lock rolls still use it
  CHECK(BlockedBy("dialogue.show_text", get).id.empty());  // replies shown without rolls still use it
  val["dialogue.show_locked"] = 0;
  CHECK(BlockedBy("dialogue.show_text", get).text == "Requires Dialogue ability rolls or Show locked replies without rolls");
  val["locks.rolls"] = 0;
  CHECK(BlockedBy("rolls.die_3d", get).text == "Requires Dialogue ability rolls or Lock rolls");
  val["party.size"] = 7;
  CHECK(BlockedBy("party.formation8", get).text == "Requires Party size 8");

  View v(BuildPages(ini));
  Fake fk;
  fk.val["tbc.enabled"] = 0;
  v.Open(v.PageOf("combat"));
  v.Build(At(1366, 768, -1, -1, false), fk.Make());
  v.Build(At(1366, 768, -1, -1, false), fk.Make());
  CHECK(v.HitRect("tog:0").w > 0);  // the switch itself
  CHECK(v.HitRect("sub:0").w == 0 && v.HitRect("sld:1").w == 0);
  CHECK(v.HitRect("tog:1").w == 0 && v.HitRect("card:1").w > 0);  // still readable
}

TEST_CASE("options window: preview media decode (WIC still, Media Foundation video)") {
  media::Image img;
  CHECK(media::LoadImageFile(L"" PSTF_SOURCE_DIR "/data/config_media/bloom_before.jpg", &img));
  CHECK(img.w == 1280 && img.h == 720 && img.rgba.size() == size_t(1280) * 720 * 4);
  CHECK(media::LoadImageFile(L"" PSTF_SOURCE_DIR "/data/ui/options_ui.png", &img));
  CHECK(img.w == kAtlasW && img.h == kAtlasH);  // the atlas matches its generated header
  CHECK(!media::LoadImageFile(L"" PSTF_SOURCE_DIR "/data/config_media/no_such.jpg", &img));
  media::VideoStream vs;
  CHECK(vs.Open(L"" PSTF_SOURCE_DIR "/data/config_media/blood_card.mp4"));
  media::Image fr;
  uint64_t serial = 0;
  bool got = false;
  for (int i = 0; i < 300 && !got && !vs.Failed(); ++i) {
    Sleep(10);
    got = vs.Latest(&fr, &serial);
  }
  CHECK(got && fr.w == 480 && fr.h == 270);
}
