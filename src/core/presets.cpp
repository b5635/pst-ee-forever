// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/presets.h"

#include <map>
#include <set>

#include "core/ini.h"
#include "core/text_en.h"

namespace pstf {
namespace {

// Keys the presets never touch: testing, key bindings, memory and loading, the language, a fix for a crash in the game
// itself, and the button that opens the in-game panel (the way back to these presets).
const std::set<std::string, std::less<>> kKept = {
    "tbc.auto_party",          // a choice of its own: the party plays itself
    "tbc.end_turn_key",        // key bindings
    "tbc.mode_key",
    "lighting.debug",          // debug views
    "sound.listen_guard",      // fixes a crash in the game itself, not a feature
    "menu.ingame_options",     // the PST Forever button: where the presets are picked again in a game
    "menu.start_choice",       // the start choice window: it picks a preset itself, once
    "hires.cache_mb",          // memory and loading: do nothing without the HD art, and change nothing you see
    "hires.preload_area",
    "hires.preload_effects",
    "hires.preload_pages",
    "text.language",
};

// Keys whose group is not their section's.
const std::map<std::string, PresetGroup, std::less<>> kKeyGroup = {
    {"statusfx.resist_sound", PresetGroup::Sound},     // the sound of the spell mantle
    {"cinematic.keep_ui", PresetGroup::Interface},     // the action bar and portraits stay on screen in big spells
    {"smooth.key_scroll", PresetGroup::Interface},     // camera scrolling with the keys (controls)
    {"smooth.edge_scroll", PresetGroup::Interface},    // ... and at the screen edge
    {"locks.container_colors", PresetGroup::Interface},  // grey outline on empty containers
    {"menu.wait_instead", PresetGroup::Gameplay},       // hours can pass where the game allows no rest
    {"sound.wear_off", PresetGroup::Gameplay},          // the combat part hears them: silent with tbc.enabled=0
    {"sound.paralyze", PresetGroup::Gameplay},
    {"text.world_size", PresetGroup::Text},
};

const std::map<std::string, PresetGroup, std::less<>> kSectionGroup = {
    {"hires", PresetGroup::Graphics},     {"lighting", PresetGroup::Graphics}, {"atmosphere", PresetGroup::Graphics}, {"gore", PresetGroup::Graphics},
    {"deaths", PresetGroup::Graphics},
    {"statusfx", PresetGroup::Graphics},  {"cinematic", PresetGroup::Graphics}, {"smooth", PresetGroup::Graphics},
    {"voice", PresetGroup::Sound},        {"sound", PresetGroup::Sound},
    {"menu", PresetGroup::Interface},     {"spellarea", PresetGroup::Interface}, {"rolls", PresetGroup::Interface},
    {"tbc", PresetGroup::Gameplay},       {"party", PresetGroup::Gameplay},    {"dialogue", PresetGroup::Gameplay},
    {"locks", PresetGroup::Gameplay},     {"mp", PresetGroup::Gameplay},       {"gameplay", PresetGroup::Gameplay},
    {"dev", PresetGroup::Kept},
};

// Numbers that do something while every switch is off: their vanilla value. Other numbers keep the shipped default.
const std::map<std::string, std::string, std::less<>> kVanillaNumbers = {
    {"sound.max_voices", "0"},       // 0 = the game's own limit (12, then 8)
    {"sound.duck", "0"},             // 0 = music and background sounds keep their volume under voice lines
    {"cinematic.floor_light", "0"},  // 0 = the gray spot under missiles, as in vanilla
    {"party.size", "6"},             // the game's six (does nothing with party.enabled=0)
};

int Num(const std::string& s, int fallback) {
  IniMap m{{"v", s}};
  return IniInt(m, "v", fallback);
}

bool Same(const IniEntry& e, const std::string& a, const std::string& b) {
  if (e.kind == IniKind::Text) return a == b;
  const int x = Num(a, -2147483647), y = Num(b, -2147483647);
  return x == y && x != -2147483647;
}

}  // namespace

PresetGroup GroupOf(std::string_view id) {
  if (kKept.count(id)) return PresetGroup::Kept;
  if (const auto it = kKeyGroup.find(id); it != kKeyGroup.end()) return it->second;
  const size_t dot = id.find('.');
  if (dot == std::string_view::npos) return PresetGroup::Unknown;
  if (const auto it = kSectionGroup.find(id.substr(0, dot)); it != kSectionGroup.end()) return it->second;
  return PresetGroup::Unknown;
}

const char* GroupName(PresetGroup g) {
  switch (g) {
    case PresetGroup::Graphics: return "graphics";
    case PresetGroup::Sound: return "sound";
    case PresetGroup::Interface: return "interface";
    case PresetGroup::Text: return "text";
    case PresetGroup::Gameplay: return "gameplay";
    case PresetGroup::Kept: return "kept";
    default: return "unknown";
  }
}

const std::vector<Preset>& Presets() {
  static const std::vector<Preset> k = {Preset::Vanilla, Preset::VanillaGraphics, Preset::Recommended};
  return k;
}

const char* PresetName(Preset p) {
  switch (p) {
    case Preset::Vanilla: return "vanilla";
    case Preset::VanillaGraphics: return "graphics";
    default: return "recommended";
  }
}

std::string PresetId(Preset p) { return std::string("preset:") + PresetName(p); }

bool PresetFromId(std::string_view id, Preset* out) {
  for (Preset p : Presets())
    if (id == PresetId(p)) {
      if (out) *out = p;
      return true;
    }
  return false;
}

bool PresetKeeps(Preset p, PresetGroup g) {
  if (g == PresetGroup::Kept || g == PresetGroup::Unknown) return false;  // not the preset's business
  switch (p) {
    case Preset::Recommended: return true;
    case Preset::VanillaGraphics: return g == PresetGroup::Graphics || g == PresetGroup::Sound;
    default: return false;
  }
}

const char* PresetTitle(Preset p) {
  switch (p) {
    case Preset::Vanilla: return Tx(T::preset_vanilla);
    case Preset::VanillaGraphics: return Tx(T::preset_graphics);
    default: return Tx(T::preset_recommended);
  }
}

const char* PresetBlurb(Preset p) {
  switch (p) {
    case Preset::Vanilla: return Tx(T::preset_vanilla_text);
    case Preset::VanillaGraphics: return Tx(T::preset_graphics_text);
    default: return Tx(T::preset_recommended_text);
  }
}

std::string PresetDetails(Preset p) {
  const std::pair<PresetGroup, T> groups[] = {
      {PresetGroup::Graphics, T::preset_g_graphics}, {PresetGroup::Sound, T::preset_g_sound},
      {PresetGroup::Interface, T::preset_g_interface}, {PresetGroup::Text, T::preset_g_text},
      {PresetGroup::Gameplay, T::preset_g_gameplay}};
  std::string on, off;
  for (const auto& [g, t] : groups) (PresetKeeps(p, g) ? on : off) += std::string("- ") + Tx(t) + "\n";
  std::string out;
  if (!on.empty()) out += std::string("# ") + Tx(T::preset_on) + "\n" + on + "\n";
  if (!off.empty()) out += std::string("# ") + Tx(T::preset_off) + "\n" + off + "\n";
  out += std::string("# ") + Tx(T::preset_kept) + "\n" + Tx(T::preset_kept_text) + "\n\n" + Tx(T::preset_after);
  return out;
}

std::string VanillaValue(const IniEntry& e) {
  if (e.kind == IniKind::Bool) return "0";
  if (const auto it = kVanillaNumbers.find(e.Id()); it != kVanillaNumbers.end()) return it->second;
  return e.value;
}

std::vector<std::pair<std::string, std::string>> PresetValues(Preset p, const std::vector<IniEntry>& entries) {
  std::vector<std::pair<std::string, std::string>> out;
  for (const IniEntry& e : entries) {
    if (e.kind == IniKind::Text) continue;
    const PresetGroup g = GroupOf(e.Id());
    if (g == PresetGroup::Kept || g == PresetGroup::Unknown) continue;
    out.emplace_back(e.Id(), PresetKeeps(p, g) ? e.value : VanillaValue(e));
  }
  return out;
}

std::vector<std::pair<std::string, std::string>> PresetChanges(Preset p, const std::vector<IniEntry>& entries,
                                                               const std::function<std::string(const std::string&)>& get) {
  std::map<std::string, const IniEntry*> by;
  for (const IniEntry& e : entries) by[e.Id()] = &e;
  std::vector<std::pair<std::string, std::string>> out;
  for (auto& [id, v] : PresetValues(p, entries)) {
    std::string now = get(id);
    if (now.empty()) now = by[id]->value;  // a key the player's file does not have yet runs with the default
    if (!Same(*by[id], now, v)) out.emplace_back(id, v);
  }
  return out;
}

bool PresetActive(Preset p, const std::vector<IniEntry>& entries,
                  const std::function<std::string(const std::string&)>& get) {
  return PresetChanges(p, entries, get).empty();
}

}  // namespace pstf
