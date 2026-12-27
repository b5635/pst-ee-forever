// SPDX-License-Identifier: GPL-2.0-or-later
// The ini as a document (pure): the shipped data/pst_forever.ini is the schema (sections, keys,
// defaults, the comment above each key as its help). Used by the options tool (pst_forever_config.exe)
// and by deploy (--upgrade): a user's ini is rewritten in the shipped layout with the user's values,
// so new keys of a newer build appear with their defaults.
#pragma once
#include <string>
#include <string_view>
#include <vector>

#include "core/ini.h"

namespace pstf {

enum class IniKind { Bool, Int, Text };

struct IniEntry {
  std::string section;  // lower-case, as ParseIni
  std::string key;      // lower-case
  std::string value;    // default (the template's value)
  std::string help;     // the comment block above the key (or the section's last one), lines joined
  IniKind kind = IniKind::Text;
  std::string Id() const { return section + "." + key; }
};

// Every key of the template in file order, with help and kind.
std::vector<IniEntry> ParseIniEntries(std::string_view text);

// Bool = default 0 or 1, except the keys that only look like it (lighting.debug, ...); Int = a number
// IniInt reads (decimal, 0x hex); else Text.
IniKind ClassifyEntry(std::string_view id, std::string_view default_value);

// A value the module would read as meant: Bool 0/1 (the tool writes these), Int a number IniInt reads.
bool IniValueValid(IniKind kind, std::string_view value);

// The template text with each key's value taken from `values` (ids "section.key") where present.
// Keys in `values` the template lacks are kept, appended in their sections at the end. Line endings,
// comments and the BOM are the template's.
std::string MergeIni(std::string_view tmpl, const IniMap& values);

// The ini this build wants on disk, given the file's text ("" = no file): the template itself when there
// is none, else the file's values in the template's layout (new keys with their defaults, unknown keys
// kept). Equal to `user` = nothing to write. The release zip has no ini: the DLL and the options window
// write this, so an update never resets anyone's settings.
std::string IniForBuild(std::string_view tmpl, std::string_view user);
// The values of an older file as this build reads them: keys a build retired are dropped, values still at a
// default a build changed are dropped too (the template's new default is used). A key that asks the player
// something once (menu.start_choice) comes in already answered when `tmpl` (the shipped ini) has it: only a fresh
// install, with no ini, gets asked. IniForBuild and the options window both go through it.
IniMap UpgradeValues(IniMap user, std::string_view tmpl);

// Display title of a section ("tbc" -> "Turn-based combat"); unknown -> the name capitalised.
std::string SectionTitle(std::string_view section);

// Baldur.lua (the engine's own options, Documents\Planescape Torment - Enhanced Edition): one
// SetPrivateProfileString('Section','Key','Value') line per key. Get -> the value, or `fallback` when
// the line is missing. Set -> the text with that line's value replaced, or the line appended.
std::string LuaProfileGet(std::string_view text, std::string_view section, std::string_view key,
                          std::string_view fallback);
std::string LuaProfileSet(std::string_view text, std::string_view section, std::string_view key,
                          std::string_view value);

// The engine's key bindings (UI: BGEE.LUA `keybindings`, UTIL.LUA loadBindings): one Baldur.lua line
// per changed action, section = its category ('Keymap Page', 'Keymap Miscellaneous', ...), key = the
// action's name, value = the SDL keycode (letters = lower-case ASCII; 0 = unbound). A missing line
// = the BGEE.LUA default. One key per action; two actions on one key = the first wins, so a key we
// give an action is taken off every other action.
struct KeyBinding {
  const char* section;
  const char* key;
  int code;          // ours
  int engine_default;
  const char* why;   // for the confirmation text
};
// WASD camera: Scroll Up/Left/Down/Right = W/A/S/D; the defaults that sat on those letters move
// (Mage Spells W -> B, Character Stats S -> R, Attack A -> F, Always Run R -> Z).
const std::vector<KeyBinding>& RecommendedKeymap();
// The Baldur.lua text with `keys` set and every other 'Keymap ...' line that used one of their codes
// set to 0. *cleared (optional) gets "Section/Key" of each line set to 0.
std::string ApplyKeymap(std::string_view lua, const std::vector<KeyBinding>& keys,
                        std::vector<std::string>* cleared = nullptr);
// True when each binding's effective code (its line, else the engine default) is ours.
bool KeymapApplied(std::string_view lua, const std::vector<KeyBinding>& keys);

}  // namespace pstf
