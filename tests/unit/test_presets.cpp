// SPDX-License-Identifier: GPL-2.0-or-later
// The presets of the Start page (core/presets.h): every shipped key is sorted into a group, Recommended is the shipped
// defaults, Vanilla turns every feature off, Vanilla with enhanced graphics keeps only the graphics and the sounds, and
// the in-game window's preset cards set them (options_view.h).
#include <fstream>
#include <map>
#include <set>
#include <sstream>

#include "core/options_catalog.h"
#include "core/presets.h"
#include "mini_test.h"
#include "modules/options/options_view.h"

using namespace pstf;

namespace {
std::vector<IniEntry> Ini() {
  std::ifstream f(PSTF_SOURCE_DIR "/data/pst_forever.ini", std::ios::binary);
  std::stringstream ss;
  ss << f.rdbuf();
  return ParseIniEntries(ss.str());
}
std::map<std::string, std::string> Values(Preset p, const std::vector<IniEntry>& ini) {
  std::map<std::string, std::string> m;
  for (const auto& [id, v] : PresetValues(p, ini)) m[id] = v;
  return m;
}
std::map<std::string, std::string> Defaults(const std::vector<IniEntry>& ini) {
  std::map<std::string, std::string> m;
  for (const IniEntry& e : ini) m[e.Id()] = e.value;
  return m;
}
}  // namespace

TEST_CASE("presets: every shipped key has a group, testing keys and the crash fix are kept") {
  const auto ini = Ini();
  for (const IniEntry& e : ini) CHECK_MSG(GroupOf(e.Id()) != PresetGroup::Unknown, e.Id());
  for (const char* id : {"dev.lua", "dev.autoload", "tbc.auto_party", "lighting.debug", "sound.listen_guard",
                         "menu.ingame_options", "text.language", "hires.cache_mb", "tbc.end_turn_key"})
    CHECK_MSG(GroupOf(id) == PresetGroup::Kept, id);
  for (Preset p : Presets())
    for (const auto& [id, v] : PresetValues(p, ini)) {
      CHECK_MSG(GroupOf(id) != PresetGroup::Kept, id);
      CHECK_MSG(!v.empty(), id);
    }
  CHECK(GroupOf("hires.areas") == PresetGroup::Graphics && GroupOf("smooth.interpolation") == PresetGroup::Graphics);
  CHECK(GroupOf("voice.examine") == PresetGroup::Sound && GroupOf("statusfx.resist_sound") == PresetGroup::Sound);
  CHECK(GroupOf("spellarea.preview") == PresetGroup::Interface && GroupOf("smooth.key_scroll") == PresetGroup::Interface);
  CHECK(GroupOf("text.world_size") == PresetGroup::Text);
  CHECK(GroupOf("tbc.hud") == PresetGroup::Gameplay && GroupOf("locks.rolls") == PresetGroup::Gameplay);
  CHECK(GroupOf("nosuch.key") == PresetGroup::Unknown);
}

TEST_CASE("presets: Recommended is the shipped defaults, and in use on a fresh install") {
  const auto ini = Ini();
  const auto def = Defaults(ini);
  const auto rec = Values(Preset::Recommended, ini);
  CHECK(rec.size() > 150);
  for (const auto& [id, v] : rec) CHECK_MSG(v == def.at(id), id);
  auto get = [&](const std::string& id) { return def.at(id); };
  CHECK(PresetActive(Preset::Recommended, ini, get));
  CHECK(!PresetActive(Preset::Vanilla, ini, get));
  CHECK(!PresetActive(Preset::VanillaGraphics, ini, get));
  // a key the player's file does not have runs with its default
  CHECK(PresetActive(Preset::Recommended, ini, [](const std::string&) { return std::string(); }));
}

TEST_CASE("presets: Vanilla turns every switch off and puts back the numbers that act alone") {
  const auto ini = Ini();
  const auto van = Values(Preset::Vanilla, ini);
  for (const IniEntry& e : ini)
    if (e.kind == IniKind::Bool && van.count(e.Id())) CHECK_MSG(van.at(e.Id()) == "0", e.Id());
  for (const char* id : {"tbc.enabled", "lighting.enabled", "hires.areas", "hires.sprites", "voice.examine", "gore.enabled",
                         "statusfx.enabled", "party.enabled", "dialogue.rolls", "dialogue.show_locked", "dialogue.show_text", "dialogue.one_per_stat", "locks.rolls", "menu.title", "text.world_size",
                         "smooth.interpolation", "sound.cast_chants", "sound.container_sounds", "cinematic.tint_end"})
    CHECK_MSG(van.at(id) == "0", id);
  CHECK(van.at("sound.max_voices") == "0");       // the game's own sound limit
  CHECK(van.at("cinematic.floor_light") == "0");  // the gray spot
  CHECK(van.at("party.size") == "6");
  CHECK(van.at("tbc.move_feet") == "31");  // a number that needs its switch keeps the default
  CHECK(!van.count("sound.listen_guard") && !van.count("menu.ingame_options") && !van.count("dev.lua"));
}

TEST_CASE("presets: Vanilla with enhanced graphics keeps graphics, sounds and voices, nothing else") {
  const auto ini = Ini();
  const auto def = Defaults(ini);
  const auto gfx = Values(Preset::VanillaGraphics, ini);
  for (const char* id : {"hires.areas", "hires.portraits", "hires.sprites", "hires.effects", "hires.animations",
                         "lighting.enabled", "lighting.key_shadows", "smooth.interpolation", "smooth.lock_camera", "gore.enabled",
                         "statusfx.enabled", "statusfx.resist_sound", "cinematic.soft_flash", "voice.examine", "voice.narration",
                         "sound.same_sound_once", "sound.cast_chants", "sound.container_sounds"})
    CHECK_MSG(gfx.at(id) == "1", id);
  CHECK(gfx.at("sound.max_voices") == def.at("sound.max_voices"));
  CHECK(gfx.at("cinematic.floor_light") == def.at("cinematic.floor_light"));
  for (const char* id : {"tbc.enabled", "tbc.hud", "tbc.bg3_layout", "party.enabled", "dialogue.rolls", "dialogue.show_locked", "locks.rolls",
                         "locks.container_colors", "spellarea.preview", "menu.title", "menu.reveal_button", "rolls.die_3d",
                         "cinematic.keep_ui", "smooth.key_scroll", "smooth.edge_scroll", "text.world_size", "mp.enabled",
                         "sound.wear_off", "sound.paralyze"})
    CHECK_MSG(gfx.at(id) == "0", id);
  // nothing it keeps on is left doing nothing because of a switch it turns off
  auto get = [&](const std::string& id) {
    const auto it = gfx.find(id);
    return std::atoi((it != gfx.end() ? it->second : def.at(id)).c_str());
  };
  for (const auto& [id, v] : gfx)
    if (v != "0" && PresetKeeps(Preset::VanillaGraphics, GroupOf(id))) CHECK_MSG(BlockedBy(id, get).id.empty(), id);
}

TEST_CASE("presets: picking one changes what differs, after that it is in use; one change makes it a mix") {
  const auto ini = Ini();
  std::map<std::string, std::string> now = Defaults(ini);
  auto get = [&](const std::string& id) { return now.count(id) ? now[id] : std::string(); };
  for (Preset p : {Preset::Vanilla, Preset::VanillaGraphics, Preset::Recommended}) {
    const auto ch = PresetChanges(p, ini, get);
    CHECK_MSG(!ch.empty(), PresetName(p));
    for (const auto& [id, v] : ch) now[id] = v;
    CHECK_MSG(PresetActive(p, ini, get), PresetName(p));
    int on = 0;
    for (Preset q : Presets()) on += PresetActive(q, ini, get);
    CHECK_MSG(on == 1, PresetName(p));
  }
  now["lighting.bloom"] = "0";  // a single option changed by hand afterwards
  for (Preset q : Presets()) CHECK(!PresetActive(q, ini, get));
  CHECK(PresetChanges(Preset::Recommended, ini, get).size() == 1);
  now["lighting.bloom"] = "1";
  now["tbc.end_turn_key"] = "0x22";  // kept keys never count
  now["dev.lua"] = "0";
  CHECK(PresetActive(Preset::Recommended, ini, get));
  now["tbc.move_feet"] = "031";  // a number is compared as a number
  CHECK(PresetActive(Preset::Recommended, ini, get));
}

TEST_CASE("presets: ids, names and the details text") {
  for (Preset p : Presets()) {
    Preset back = Preset::Vanilla;
    CHECK(PresetFromId(PresetId(p), &back) && back == p);
    CHECK(*PresetTitle(p) && *PresetBlurb(p));
    CHECK(PresetDetails(p).find("# ") == 0);
  }
  CHECK(!PresetFromId("preset:nosuch", nullptr));
  CHECK(PresetId(Preset::VanillaGraphics) == "preset:graphics");
  CHECK(PresetDetails(Preset::Recommended).find("Turns off") == std::string::npos);
  CHECK(PresetDetails(Preset::Vanilla).find("Turns on") == std::string::npos);
}

namespace {
struct PFake {
  std::map<std::string, int> val;
  options::Values Make() {
    options::Values v;
    v.get = [this](const std::string& id) { return val.count(id) ? val[id] : 0; };
    v.live = [](const std::string&) { return true; };
    v.pending = [](const std::string&) { return false; };
    v.need_met = [](Need) { return true; };
    v.def = [this](const std::string& id) { return val.count(id) ? val[id] : 0; };
    return v;
  }
};
options::Input PAt(float mx, float my, bool held) {
  options::Input in;
  in.sw = 1366, in.sh = 768, in.mx = mx, in.my = my, in.held = held, in.ms = 1000, in.media_ready = true;
  return in;
}
options::Frame PClick(options::View& v, PFake& fk, const std::string& id) {
  const options::Rect r = v.HitRect(id);
  v.Build(PAt(r.x + r.w / 2, r.y + r.h / 2, true), fk.Make());
  return v.Build(PAt(r.x + r.w / 2, r.y + r.h / 2, false), fk.Make());
}
}  // namespace

TEST_CASE("in-game options: the Start page comes first with the three presets; a gem sets one") {
  const auto ini = Ini();
  const auto pages = options::BuildPages(ini);
  CHECK(!pages.empty() && pages[0].id == "start");
  CHECK(pages[0].features.size() == 3);
  for (size_t i = 0; i < pages[0].features.size(); ++i) {
    const options::FeatureView& f = pages[0].features[i];
    CHECK(f.is_preset && f.has_switch && f.id == PresetId(Presets()[i]) && f.preset.size() > 150);
  }
  CHECK(pages[0].features[2].badge == Badge::Recommended && pages[0].features[0].badge == Badge::Optional);

  options::View v(pages);
  PFake fk;
  for (const IniEntry& e : ini) fk.val[e.Id()] = std::atoi(e.value.c_str());
  v.Open(0);
  v.Build(PAt(-1, -1, false), fk.Make());
  options::Frame f = v.Build(PAt(-1, -1, false), fk.Make());
  CHECK(f.dropped == 0);
  bool in_use = false;
  for (const options::Text& t : f.texts) in_use |= t.text == "In use";
  CHECK(in_use);  // Recommended, on a fresh install

  f = PClick(v, fk, "tog:0");  // Vanilla
  int sets = 0, preset = 0;
  bool tbc_off = false, kept_alone = true;
  for (const options::Action& a : f.actions) {
    if (a.kind == options::Action::Preset) {
      ++preset;
      CHECK(a.id == "preset:vanilla");
    }
    if (a.kind != options::Action::Set) continue;
    ++sets;
    fk.val[a.id] = a.value;
    tbc_off |= a.id == "tbc.enabled" && a.value == 0;
    kept_alone &= a.id != "sound.listen_guard" && a.id != "menu.ingame_options" && a.id != "dev.lua";
  }
  CHECK(preset == 1 && sets > 100 && tbc_off && kept_alone);
  for (const options::Action& a : f.actions)
    if (a.kind == options::Action::Preset) CHECK(a.value == sets);
  // now in use: a second click changes nothing
  f = PClick(v, fk, "tog:0");
  sets = 0;
  for (const options::Action& a : f.actions) sets += a.kind == options::Action::Set;
  CHECK(sets == 0);
  // reset on the Start page leaves the presets alone
  f = PClick(v, fk, "reset");
  f = v.Build(PAt(-1, -1, false), fk.Make());
  const options::Rect rr = v.HitRect("reset");
  v.Build(PAt(rr.x + 5, rr.y + 5, true), fk.Make());
  options::Input in = PAt(rr.x + 5, rr.y + 5, false);
  in.ms = 2000;
  f = v.Build(in, fk.Make());
  sets = 0;
  for (const options::Action& a : f.actions) sets += a.kind == options::Action::Set;
  CHECK(sets == 0);
  // one option changed by hand: no preset is in use, and the window says so
  fk.val["lighting.bloom"] = 1;
  f = v.Build(PAt(-1, -1, false), fk.Make());
  bool mix = false;
  in_use = false;
  for (const options::Text& t : f.texts) {
    mix |= t.text == Tx(T::preset_custom);
    in_use |= t.text == "In use";
  }
  CHECK(mix && !in_use);
}
