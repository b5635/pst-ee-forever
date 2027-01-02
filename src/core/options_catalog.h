// SPDX-License-Identifier: GPL-2.0-or-later
// What the options window shows (pure data + rules): categories, the featured options with their blurbs,
// details, preview media and requirements, the numeric "fine tuning" keys and the extra switches that belong
// under a feature, and a plain-language label and explanation for every other ini key. Keys no feature claims
// show up as rows in the Advanced part of their page (AdvancedCategory), so a new key is never hidden.
#pragma once
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "core/ini_doc.h"
#include "core/text.h"

namespace pstf {

enum class Preview : unsigned char { None, Video, Compare, Image };

// What a feature needs on disk to do anything. The window checks it and shows a note + link when missing.
enum class Need : unsigned char { None, Voice, HdAreas, HdSprites, HdEffects, HdAnims, HdPortraits, LightingData };

// The badge a feature carries. It says what we suggest, not what the switch is set to.
enum class Rec : unsigned char {
  Default,         // from the shipped default: 1 = Recommended, 0 = Optional; numbers = Recommended
  Recommended,     // a switch whose shipped value is off but we suggest on (Baldur.lua rows)
  Optional,
  NotRecommended,
};

struct TuneKey {
  const char* id;     // ini id "section.key" (an Int key)
  const char* label;
  int lo, hi, step;
  const char* unit;   // "", "%", "ms", "px", "MB", ...
};

// An extra switch shown inside a feature's card (a part of the feature that can be turned off on its own).
struct SubKey {
  const char* id;     // ini id of a 0/1 key
  const char* label;
};

struct Feature {
  const char* id;        // ini id of the switch ("lighting.enabled"), "lua:Section/Key", or "action:wasd"
  const char* category;  // Category::id
  const char* title;
  const char* blurb;     // plain text, 1-3 sentences
  Preview preview;
  const char* media;     // base name in config_media: <media>.mp4, <media>_before/_after.jpg, <media>.jpg
  Need need;
  const char* sample;    // sound file(s) in pst_forever\sounds the Sample buttons play ("a.wav|b.wav"), or ""
  Rec rec;
  std::vector<TuneKey> tune;
  std::vector<SubKey> subs = {};
  // The details view. Lines; "- " starts a bullet, "# " a small heading, an empty line a gap. "" = the ini comment.
  const char* details = "";
};

struct Category {
  const char* id;
  const char* title;
  const char* blurb;
};

// A plain-language face for an ini key that has no feature card (it shows as a row under Advanced).
struct RowInfo {
  const char* id;      // ini id
  const char* label;   // short name
  const char* simple;  // what it does and why it is set the way it is, or "" (the ini comment is the only text)
};

// In the active language (core/text.h): a field the language file has no text for stays English.
const std::vector<Category>& Categories();
const std::vector<Feature>& Features();
const std::vector<RowInfo>& RowInfos();
// Every text of the catalog with its key, in English: cat.<id>.title|blurb, opt.<id>.title|blurb|details,
// opt.<id>.tune.<key>, opt.<id>.sub.<key>, unit.<unit>, row.<id>.label|text, need.voice|lighting|hd.
void CatalogTexts(std::vector<TextDef>* out);

// Features of one category in display order.
std::vector<const Feature*> FeaturesOf(std::string_view category);
const Feature* FindFeature(std::string_view id);
const RowInfo* FindRowInfo(std::string_view id);

// Ini ids no feature (as switch, tune key or sub switch) claims: they get plain rows.
std::vector<std::string> UnclaimedIds(const std::vector<IniEntry>& entries);
// The word a number option shows for a value ("5.1" for sound.speakers 4), "" = it shows the number. Both windows ask it.
std::string OptionValueName(std::string_view id, int value);
// The page an unclaimed key's row goes to (its Advanced part); "advanced" = the Advanced page itself.
std::string AdvancedCategory(std::string_view id);

enum class Badge : unsigned char { Recommended, Optional, NotRecommended };
// `def` is the shipped default of the feature's key ("" for a feature without one).
Badge BadgeFor(Rec rec, std::string_view def);
const char* BadgeText(Badge b);

// What to tell the player when a feature's files are missing ("" for Need::None).
const char* NeedNote(Need n);
// A file of assets\hires\effects that comes with the mod itself (data/hires/effects: our own PF* effects), so it says nothing about
// the HD effects download being there.
template <class Name>
bool ShippedHdEffect(const Name& file) {
  return file.size() > 1 && (file[0] == 'P' || file[0] == 'p') && (file[1] == 'F' || file[1] == 'f');
}

// An option that does nothing while another one is off. Rows with the same id must all hold; `any` = one is enough.
struct Dependency {
  const char* id;
  std::vector<const char*> any;  // the parents (ini ids)
  int min = 1;                   // the parent's value has to be at least this
};
const std::vector<Dependency>& Dependencies();

struct Blocker {
  std::string id;    // the parent to turn on ("" = nothing is in the way)
  std::string text;  // "Requires Dynamic lighting"
};
// What keeps `id` from doing anything. `get` gives an ini key's value. A parent that is blocked itself is reported
// by its own blocker, so the answer is the switch to start with.
Blocker BlockedBy(std::string_view id, const std::function<int(const std::string&)>& get);
// The name the windows call an ini key by: its card, row or part label.
std::string OptionName(std::string_view id);

// Where the media of a feature lives relative to the game folder.
inline const char* MediaDir() { return "pst_forever\\config_media"; }

}  // namespace pstf
