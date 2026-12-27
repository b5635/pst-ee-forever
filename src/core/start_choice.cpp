// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/start_choice.h"

#include "core/presets.h"

namespace pstf {

const char* StartPickName(StartPick p) { return p == StartPick::Graphics ? "graphics" : "recommended"; }

bool StartPartyDefault(StartPick p) { return p == StartPick::Recommended; }

std::vector<std::pair<std::string, std::string>> StartChoiceValues(StartPick p, bool party,
                                                                   const std::vector<IniEntry>& entries) {
  const Preset preset = p == StartPick::Graphics ? Preset::VanillaGraphics : Preset::Recommended;
  std::vector<std::pair<std::string, std::string>> out;
  for (auto& kv : PresetValues(preset, entries))
    if (kv.first.compare(0, 6, "party.") != 0) out.push_back(std::move(kv));
  for (const IniEntry& e : entries) {
    if (e.section == "party") out.emplace_back(e.Id(), party ? e.value : VanillaValue(e));
    else if (e.Id() == kStartChoiceId) out.emplace_back(e.Id(), "0");
  }
  return out;
}

bool StartChoiceWanted(const IniMap& ini, std::string_view autoload, std::string_view env) {
  if (env == "0") return false;
  if (env == "1") return true;
  if (!autoload.empty() && autoload != "0") return false;
  if (IniInt(ini, "dev.autoload", 0) != 0) return false;
  return IniInt(ini, kStartChoiceId, 0) != 0;
}

}  // namespace pstf
