// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/rec_changes.h"

#include "core/options_catalog.h"

namespace pstf {
namespace {

const IniEntry* Entry(const std::vector<IniEntry>& entries, std::string_view id) {
  for (const IniEntry& e : entries)
    if (e.Id() == id) return &e;
  return nullptr;
}

std::string Show(const IniEntry& e, const std::string& v, const char* unit) {
  if (e.kind == IniKind::Bool) return Tx(v == "1" ? T::change_on : T::change_off);
  return v + unit;
}

}  // namespace

const std::vector<RecChange>& RecChanges() {
  static const std::vector<RecChange> k = {
      {"lighting.highlight_keep", "60", "%", T::change_highlight_keep},
      {"sound.same_sound_copies", "1", "", T::change_same_sound_copies},
      {"lighting.fx_soften", "1", "", T::change_softer_spells},
      {"lighting.fx_boost", "15", "%", T::change_softer_spells},
      {"lighting.bloom_strength", "35", "%", T::change_softer_spells},
      {"lighting.key_shadow_strength", "75", "%", T::change_softer_shadows},
      {"lighting.sprite_shadow_strength", "100", "%", T::change_softer_shadows},
      {"tbc.dice_panel", "1", "", T::change_dice_panel},
  };
  return k;
}

bool HasAnswer(std::string_view list, std::string_view mark) {
  while (!list.empty()) {
    const size_t p = list.find('|');
    if (list.substr(0, p) == mark) return true;
    if (p == std::string_view::npos) break;
    list.remove_prefix(p + 1);
  }
  return false;
}

std::string AddAnswer(std::string_view list, std::string_view mark) {
  std::string out(list);
  if (mark.empty() || HasAnswer(list, mark)) return out;
  if (!out.empty()) out += '|';
  return out.append(mark);
}

std::string MarkFor(const std::vector<RecChange>& changes, const std::vector<IniEntry>& entries, std::string_view id) {
  for (const RecChange& c : changes)
    if (id == c.id)
      if (const IniEntry* e = Entry(entries, id)) return e->Id() + "=" + e->value;
  return "";
}

std::vector<RecOffer> RecOffers(const std::vector<RecChange>& changes, const std::vector<IniEntry>& entries,
                                const std::function<std::string(const std::string&)>& get, std::string_view answered) {
  std::vector<RecOffer> out;
  for (const RecChange& c : changes) {
    const IniEntry* e = Entry(entries, c.id);
    if (!e || e->value == c.old || get(c.id) != c.old) continue;
    RecOffer o;
    o.mark = MarkFor(changes, entries, c.id);
    if (HasAnswer(answered, o.mark)) continue;
    o.id = c.id, o.name = OptionName(c.id), o.value = e->value;
    o.head = Txf(T::change_head, {o.name, Show(*e, e->value, c.unit), Show(*e, c.old, c.unit)});
    o.why = Tx(c.why);
    out.push_back(std::move(o));
  }
  return out;
}

}  // namespace pstf
