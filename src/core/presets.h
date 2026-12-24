// SPDX-License-Identifier: GPL-2.0-or-later
// Presets on the Start page of both options windows (pure): Vanilla, Vanilla with enhanced graphics, Recommended.
// Every ini key belongs to one group (graphics, sound, interface, text, gameplay) or is kept as it is (testing keys,
// key bindings, memory and loading settings, a crash fix, the button that opens the in-game panel). A preset sets
// each key of a group it keeps to the shipped default and each key of a group it drops to its vanilla value (0 for a
// switch; a number that does something on its own goes back to the game's own value, the others keep the default,
// they do nothing while their switch is off). Picking one only writes those values: every option can still be
// changed one by one afterwards.
#pragma once
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/ini_doc.h"

namespace pstf {

enum class PresetGroup : unsigned char { Graphics, Sound, Interface, Text, Gameplay, Kept, Unknown };

enum class Preset : unsigned char { Vanilla, VanillaGraphics, Recommended };

// The group of an ini id. Unknown = a section or key nobody has sorted yet (a test fails on one).
PresetGroup GroupOf(std::string_view id);
const char* GroupName(PresetGroup g);  // "graphics", "sound", ... (log lines, tests)

// The presets in display order, and the ids the windows use ("preset:vanilla", "preset:graphics", "preset:recommended").
const std::vector<Preset>& Presets();
std::string PresetId(Preset p);
bool PresetFromId(std::string_view id, Preset* out);
const char* PresetName(Preset p);  // log name: vanilla, graphics, recommended

// Does the preset keep this group on?
bool PresetKeeps(Preset p, PresetGroup g);

// In the active language: the card's title and one line, and the details (headings "# ", bullets "- ").
const char* PresetTitle(Preset p);
const char* PresetBlurb(Preset p);
std::string PresetDetails(Preset p);

// The value a switch or number gets when its group is dropped.
std::string VanillaValue(const IniEntry& e);

// Every key the preset sets, with its value, in the ini's order. Text keys and Kept keys are left out.
std::vector<std::pair<std::string, std::string>> PresetValues(Preset p, const std::vector<IniEntry>& entries);

// The keys whose value `get` (the value now) differs from the preset's: what picking it changes.
std::vector<std::pair<std::string, std::string>> PresetChanges(Preset p, const std::vector<IniEntry>& entries,
                                                               const std::function<std::string(const std::string&)>& get);
// True when every key already has the preset's value.
bool PresetActive(Preset p, const std::vector<IniEntry>& entries,
                  const std::function<std::string(const std::string&)>& get);

}  // namespace pstf
