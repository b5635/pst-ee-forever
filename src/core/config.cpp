// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/config.h"

#include <fstream>
#include <sstream>

#include "core/ini_doc.h"
#include "core/log.h"
#include "core/start_choice.h"
#include "platform/platform.h"

namespace pstf {
namespace {

bool ReadAll(const std::string& path, std::string* out) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return false;
  std::stringstream ss;
  ss << f.rdbuf();
  *out = ss.str();
  return true;
}

bool WriteAll(const std::string& path, const std::string& text) {
  const std::string tmp = path + ".tmp";
  {
    std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f << text;
    if (!f.flush()) return false;
  }
  return plat::MoveOver(tmp, path);
}

std::string IniPath() { return std::string(DataDir()) + plat::kSep + "pst_forever.ini"; }

}  // namespace

std::string EmbeddedIni() { return plat::EmbeddedIni(); }

IniMap ConfigOnDisk() {
  std::string text;
  if (!ReadAll(IniPath(), &text)) return Config();
  return ParseIni(text);
}

bool SaveConfigValue(const std::string& id, const std::string& value) {
  std::string text;
  ReadAll(IniPath(), &text);
  IniMap values = ParseIni(text);
  values[id] = value;
  const std::string tmpl = EmbeddedIni();
  if (tmpl.empty()) {
    Log("config: no embedded defaults; %s = %s not saved", id.c_str(), value.c_str());
    return false;
  }
  plat::MakeDir(DataDir());
  if (!WriteAll(IniPath(), MergeIni(tmpl, values))) {
    Log("config: could not write pst_forever.ini (%s = %s)", id.c_str(), value.c_str());
    return false;
  }
  return true;
}

// The ini this build wants on disk: written with the defaults when missing, an older one given this build's keys.
static IniMap LoadForBuild() {
  const std::string path = IniPath();
  std::string text;
  const bool found = ReadAll(path, &text);
  const std::string tmpl = EmbeddedIni();
  if (tmpl.empty()) {
    Log("config: no embedded defaults; reading pst_forever.ini as it is");
  } else {
    // The release zip has no ini: write the defaults on the first start, and give an older ini this
    // build's new keys (its values kept, the old file as pst_forever.ini.bak).
    const std::string want = IniForBuild(tmpl, found ? text : std::string());
    if (want != text) {
      plat::MakeDir(DataDir());
      if (found) plat::CopyOver(path, path + ".bak");
      if (WriteAll(path, want))
        Log(found ? "config: pst_forever.ini updated to this build's keys (values kept, old file .bak)"
                  : "config: pst_forever.ini not found, wrote the defaults");
      else
        Log("config: could not write pst_forever.ini, using %s", found ? "it as it is plus defaults" : "the defaults");
      text = want;
    }
  }
  if (text.empty()) Log("config: pst_forever.ini not found, all modules off");
  return ParseIni(text);
}

const IniMap& Config() {
  static const IniMap ini = LoadForBuild();
  return ini;
}

void AskStartChoice() {
  const IniMap ini = LoadForBuild();  // a fresh install gets its ini here, an older one this build's keys (answered)
  if (!StartChoiceWanted(ini, plat::EnvVar("PSTF_AUTOLOAD"), plat::EnvVar("PSTF_START_CHOICE"))) return;
  Log("start choice: asking how to play (pst_forever_config --start-choice)");
  const int code = plat::RunOptionsWindowAndWait("--start-choice");
  std::string text;
  ReadAll(IniPath(), &text);
  const IniMap after = ParseIni(text);
  Log("start choice: window closed (exit %d): tbc.enabled=%d hires.areas=%d party.enabled=%d", code,
      IniInt(after, "tbc.enabled", -1), IniInt(after, "hires.areas", -1), IniInt(after, "party.enabled", -1));
  if (IniInt(after, kStartChoiceId, 1) != 0) {  // the window is missing or failed: never ask at every start
    SaveConfigValue(kStartChoiceId, "0");
    Log("start choice: %s, the settings stay as they are and it is not asked again",
        code < 0 ? "pst_forever_config is not beside the game" : "no answer saved");
  }
}

}  // namespace pstf
